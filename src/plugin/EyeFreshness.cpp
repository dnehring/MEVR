// SPDX-License-Identifier: MIT
#include "plugin/EyeFreshness.hpp"

#include "core/Log.hpp"
#include "core/vr/SettingsFile.hpp"
#include "plugin/Renderer.hpp"

#include <wrl/client.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace mevr::host::eye_freshness {
namespace {

using Microsoft::WRL::ComPtr;

constexpr int kSlots = 4;          // a slot is read 3 frames after its copy: the GPU has done it by then, no wait
constexpr UINT kBox = 128;         // pixels a side, from the eye's middle
constexpr double kTurnDeg = 0.2;   // head rotation in one frame that counts as turning (18 deg/s at 90 Hz)
constexpr std::uint64_t kWindowMs = 10000;

struct EyeTarget {
    XrSwapchain swapchain = XR_NULL_HANDLE;
    XrRect2Di rect{};
    std::uint32_t arrayIndex = 0;
};

struct Slot {
    ComPtr<ID3D11Texture2D> staging[2];
    DXGI_FORMAT format[2] = {DXGI_FORMAT_UNKNOWN, DXGI_FORMAT_UNKNOWN};
    UINT width[2] = {0, 0};
    UINT height[2] = {0, 0};
    bool copied[2] = {false, false};
    bool used = false;
    bool turning = false;
};

enum class State { New, Same, NotReleased, Unknown };

struct Counts {
    unsigned frames = 0, bothNew = 0, leftSame = 0, rightSame = 0, bothSame = 0, leftMissing = 0, rightMissing = 0, unknown = 0;
    void Add(State l, State r) {
        ++frames;
        if (l == State::Unknown || r == State::Unknown) { ++unknown; return; }
        if (l == State::NotReleased) ++leftMissing;
        if (r == State::NotReleased) ++rightMissing;
        bool const lNew = l == State::New, rNew = r == State::New;
        if (lNew && rNew) ++bothNew;
        else if (!lNew && rNew) ++leftSame;
        else if (lNew && !rNew) ++rightSame;
        else ++bothSame;
    }
};

// How far each eye's picture moved since its previous frame: the mean absolute change of a 32x32 grid of the box's green
// channel. With the head turning both eyes move about alike; an eye that is new in bytes but drawn from an older view (a
// lag the hash can't see) moves much less than the other. Counted only on turning frames where both eyes are new.
constexpr int kGrid = 32;
constexpr double kLagRatio = 0.35;
struct Motion {
    unsigned frames = 0, leftLags = 0, rightLags = 0;
    double sumLeft = 0, sumRight = 0;
};
// A stutter, judged in each eye against itself (so the eyes' different content doesn't matter): a turning frame whose
// motion is under kLagRatio of the mean of the frames either side (a held or late picture, then a double step).
struct Stutter {
    double m[2] = {-1, -1};       // the two frames before the newest: [0] older, [1] the one judged next
    bool turning[2] = {false, false};
    unsigned checked = 0, stutters = 0;
};
Stutter gStutter[2];

void NoteMotion(int eye, double motion, bool turning) {
    Stutter& s = gStutter[eye];
    if (s.m[0] >= 0 && s.m[1] >= 0 && motion >= 0 && s.turning[1]) {
        double const around = 0.5 * (s.m[0] + motion);
        if (around > 1e-3) {
            ++s.checked;
            if (s.m[1] < kLagRatio * around) ++s.stutters;
        }
    }
    s.m[0] = s.m[1];
    s.turning[0] = s.turning[1];
    s.m[1] = motion;
    s.turning[1] = turning;
}

float gPrevGrid[2][kGrid * kGrid];
bool gPrevGridValid[2] = {false, false};
Motion gMotion;

int gEnabled = -1;  // -1: not read yet
EyeTarget gEyes[2];
Slot gSlots[kSlots];
std::uint64_t gFrame = 0;
std::uint64_t gPrevHash[2] = {0, 0};
bool gPrevValid[2] = {false, false};
XrQuaternionf gPrevHead{0, 0, 0, 1};
bool gPrevHeadValid = false;
Counts gAll, gTurning;
std::uint64_t gWindowStart = 0;
bool gLoggedFormat = false;

} // namespace

bool Enabled() {
    if (gEnabled < 0) {
        gEnabled = vr::settings_file::Int(L"Debug", L"eyeFreshness", 0, SettingsPath().c_str()) != 0 ? 1 : 0;
        if (gEnabled) {
            log::Info("eye freshness: on ([Debug] eyeFreshness = 1): a {}x{} box of each eye hashed every frame", kBox, kBox);
        }
    }
    return gEnabled == 1;
}

namespace {

UINT BytesPerPixel(DXGI_FORMAT f) {
    switch (f) {
    case DXGI_FORMAT_R16G16B16A16_TYPELESS:
    case DXGI_FORMAT_R16G16B16A16_FLOAT:
    case DXGI_FORMAT_R16G16B16A16_UNORM:
        return 8;
    case DXGI_FORMAT_R8G8B8A8_TYPELESS:
    case DXGI_FORMAT_R8G8B8A8_UNORM:
    case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB:
    case DXGI_FORMAT_B8G8R8A8_TYPELESS:
    case DXGI_FORMAT_B8G8R8A8_UNORM:
    case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB:
    case DXGI_FORMAT_R10G10B10A2_TYPELESS:
    case DXGI_FORMAT_R10G10B10A2_UNORM:
    case DXGI_FORMAT_R11G11B10_FLOAT:
        return 4;
    default:
        return 0;
    }
}

void CopyBox(int eye, ID3D11Texture2D* image) {
    D3D11_TEXTURE2D_DESC desc{};
    image->GetDesc(&desc);
    if (desc.SampleDesc.Count != 1 || BytesPerPixel(desc.Format) == 0) {
        if (!gLoggedFormat) {
            gLoggedFormat = true;
            log::Info("eye freshness: eye {} image format {} ({} samples) not read", eye, static_cast<int>(desc.Format),
                desc.SampleDesc.Count);
        }
        return;
    }
    EyeTarget const& t = gEyes[eye];
    UINT const w = std::min<UINT>(kBox, static_cast<UINT>(std::max(t.rect.extent.width, 1)));
    UINT const h = std::min<UINT>(kBox, static_cast<UINT>(std::max(t.rect.extent.height, 1)));
    UINT const left = static_cast<UINT>(std::max(0, t.rect.offset.x + t.rect.extent.width / 2 - static_cast<int>(w / 2)));
    UINT const top = static_cast<UINT>(std::max(0, t.rect.offset.y + t.rect.extent.height / 2 - static_cast<int>(h / 2)));
    if (left + w > desc.Width || top + h > desc.Height || t.arrayIndex >= desc.ArraySize) {
        return;
    }
    Slot& s = gSlots[gFrame % kSlots];
    ComPtr<ID3D11Device> device;
    image->GetDevice(device.GetAddressOf());
    if (!device) return;
    if (!s.staging[eye] || s.format[eye] != desc.Format || s.width[eye] != w || s.height[eye] != h) {
        D3D11_TEXTURE2D_DESC sd{};
        sd.Width = w;
        sd.Height = h;
        sd.MipLevels = 1;
        sd.ArraySize = 1;
        sd.Format = desc.Format;
        sd.SampleDesc.Count = 1;
        sd.Usage = D3D11_USAGE_STAGING;
        sd.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        s.staging[eye].Reset();
        if (FAILED(device->CreateTexture2D(&sd, nullptr, s.staging[eye].GetAddressOf()))) {
            return;
        }
        s.format[eye] = desc.Format;
        s.width[eye] = w;
        s.height[eye] = h;
    }
    ComPtr<ID3D11DeviceContext> context;
    device->GetImmediateContext(context.GetAddressOf());
    D3D11_BOX box{left, top, 0, left + w, top + h, 1};
    context->CopySubresourceRegion(s.staging[eye].Get(), 0, 0, 0, 0, image,
        D3D11CalcSubresource(0, t.arrayIndex, desc.MipLevels), &box);
    s.copied[eye] = true;
}

float HalfToFloat(std::uint16_t h) {
    std::uint32_t const sign = (h & 0x8000u) << 16;
    std::uint32_t exp = (h >> 10) & 0x1Fu;
    std::uint32_t mant = h & 0x3FFu;
    std::uint32_t bits;
    if (exp == 0) {
        if (mant == 0) {
            bits = sign;
        } else {
            exp = 127 - 15 + 1;
            while ((mant & 0x400u) == 0) { mant <<= 1; --exp; }
            bits = sign | (exp << 23) | ((mant & 0x3FFu) << 13);
        }
    } else if (exp == 31) {
        bits = sign | 0x7F800000u | (mant << 13);
    } else {
        bits = sign | ((exp + 127 - 15) << 23) | (mant << 13);
    }
    float f;
    std::memcpy(&f, &bits, sizeof f);
    return f;
}

// The green channel of one pixel, about 0..1 (8-bit formats as 0..1, half floats as they are).
float Green(unsigned char const* px, DXGI_FORMAT f) {
    switch (BytesPerPixel(f)) {
    case 8: {
        std::uint16_t g;
        std::memcpy(&g, px + 2, sizeof g);
        float const v = HalfToFloat(g);
        return std::isfinite(v) ? v : 0.0f;
    }
    case 4:
        if (f == DXGI_FORMAT_R10G10B10A2_TYPELESS || f == DXGI_FORMAT_R10G10B10A2_UNORM || f == DXGI_FORMAT_R11G11B10_FLOAT) {
            std::uint32_t v;
            std::memcpy(&v, px, sizeof v);
            return static_cast<float>((v >> 10) & 0x3FFu) / 1023.0f;  // close enough for R11G11B10 too: a measure of change
        }
        return px[1] / 255.0f;
    default:
        return 0.0f;
    }
}

// The hash of a slot's box and its grid, or false when the GPU has not finished it (the frame counts as unknown).
bool ReadBox(Slot& s, int eye, ID3D11DeviceContext* context, std::uint64_t& hash, float (&grid)[kGrid * kGrid]) {
    D3D11_MAPPED_SUBRESOURCE m{};
    if (context->Map(s.staging[eye].Get(), 0, D3D11_MAP_READ, D3D11_MAP_FLAG_DO_NOT_WAIT, &m) != S_OK) {
        return false;
    }
    UINT const bpp = BytesPerPixel(s.format[eye]);
    UINT const rowBytes = s.width[eye] * bpp;
    std::uint64_t h = 1469598103934665603ull;
    std::fill(std::begin(grid), std::end(grid), 0.0f);
    int counts[kGrid * kGrid] = {};
    for (UINT y = 0; y < s.height[eye]; ++y) {
        auto const* row = static_cast<unsigned char const*>(m.pData) + static_cast<size_t>(y) * m.RowPitch;
        for (UINT x = 0; x < rowBytes; ++x) {
            h = (h ^ row[x]) * 1099511628211ull;
        }
        int const gy = static_cast<int>(y * kGrid / s.height[eye]);
        for (UINT x = 0; x < s.width[eye]; ++x) {
            int const cell = gy * kGrid + static_cast<int>(x * kGrid / s.width[eye]);
            grid[cell] += Green(row + static_cast<size_t>(x) * bpp, s.format[eye]);
            ++counts[cell];
        }
    }
    context->Unmap(s.staging[eye].Get(), 0);
    for (int i = 0; i < kGrid * kGrid; ++i) {
        if (counts[i] > 0) grid[i] /= static_cast<float>(counts[i]);
    }
    hash = h;
    return true;
}

// motion: the grid's mean change against the eye's previous frame, or -1 when there is none to compare.
State Judge(Slot& s, int eye, ID3D11DeviceContext* context, double& motion) {
    motion = -1.0;
    if (!s.copied[eye]) return State::NotReleased;
    std::uint64_t h = 0;
    float grid[kGrid * kGrid];
    if (context == nullptr || !ReadBox(s, eye, context, h, grid)) {
        gPrevValid[eye] = false;
        gPrevGridValid[eye] = false;
        return State::Unknown;
    }
    State const st = gPrevValid[eye] ? (h == gPrevHash[eye] ? State::Same : State::New) : State::Unknown;
    if (gPrevGridValid[eye]) {
        double sum = 0;
        for (int i = 0; i < kGrid * kGrid; ++i) sum += std::fabs(grid[i] - gPrevGrid[eye][i]);
        motion = sum / (kGrid * kGrid);
    }
    std::memcpy(gPrevGrid[eye], grid, sizeof grid);
    gPrevGridValid[eye] = true;
    gPrevHash[eye] = h;
    gPrevValid[eye] = true;
    return st;
}

void LogWindow(std::uint64_t now) {
    auto const line = [](Counts const& c) {
        return std::format("{} frames: both new {}, left repeated {}, right repeated {}, both repeated {}, not released L {} R {}, "
                           "unread {}",
            c.frames, c.bothNew, c.leftSame, c.rightSame, c.bothSame, c.leftMissing, c.rightMissing, c.unknown);
    };
    log::Info("eye freshness: {:.1f} s, all {}; head turning {}; motion on {} turning frames: left {:.5f}, right {:.5f} a frame "
              "(mean), left lagging (under {:.2f} of the right's) {}, right lagging {}; stutters (a frame under {:.2f} of its "
              "neighbours') left {} of {}, right {} of {}",
        (now - gWindowStart) / 1000.0, line(gAll), line(gTurning), gMotion.frames,
        gMotion.frames ? gMotion.sumLeft / gMotion.frames : 0.0, gMotion.frames ? gMotion.sumRight / gMotion.frames : 0.0,
        kLagRatio, gMotion.leftLags, gMotion.rightLags, kLagRatio, gStutter[0].stutters, gStutter[0].checked,
        gStutter[1].stutters, gStutter[1].checked);
    gAll = {};
    gTurning = {};
    gMotion = {};
    for (Stutter& s : gStutter) s.checked = s.stutters = 0;
    gWindowStart = now;
}

} // namespace

void OnRelease(XrSwapchain swapchain, ID3D11Texture2D* image) {
    if (image == nullptr || swapchain == XR_NULL_HANDLE || !Enabled()) return;
    for (int e = 0; e < 2; ++e) {
        if (gEyes[e].swapchain == swapchain) {
            CopyBox(e, image);
        }
    }
}

void OnEndFrame(XrFrameEndInfo const& info, XrPosef const& head, bool headValid) {
    if (!Enabled()) return;
    for (std::uint32_t i = 0; i < info.layerCount && info.layers != nullptr; ++i) {
        XrCompositionLayerBaseHeader const* base = info.layers[i];
        if (base != nullptr && base->type == XR_TYPE_COMPOSITION_LAYER_PROJECTION) {
            auto const* p = reinterpret_cast<XrCompositionLayerProjection const*>(base);
            for (std::uint32_t v = 0; v < p->viewCount && v < 2 && p->views != nullptr; ++v) {
                gEyes[v].swapchain = p->views[v].subImage.swapchain;
                gEyes[v].rect = p->views[v].subImage.imageRect;
                gEyes[v].arrayIndex = p->views[v].subImage.imageArrayIndex;
            }
            break;
        }
    }
    Slot& cur = gSlots[gFrame % kSlots];
    cur.used = true;
    cur.turning = false;
    if (headValid) {
        XrQuaternionf const q = head.orientation;
        if (gPrevHeadValid) {
            double const dot = std::fabs(q.x * gPrevHead.x + q.y * gPrevHead.y + q.z * gPrevHead.z + q.w * gPrevHead.w);
            double const deg = 2.0 * std::acos(std::min(1.0, dot)) * 57.29577951308232;
            cur.turning = deg > kTurnDeg;
        }
        gPrevHead = q;
        gPrevHeadValid = true;
    }
    // The slot written kSlots - 1 frames ago: read and judged now; it is written again next frame.
    if (gFrame >= kSlots - 1) {
        Slot& old = gSlots[(gFrame + 1) % kSlots];
        if (old.used) {
            ComPtr<ID3D11DeviceContext> context;
            for (int e = 0; e < 2 && !context; ++e) {
                if (old.staging[e]) {
                    ComPtr<ID3D11Device> device;
                    old.staging[e]->GetDevice(device.GetAddressOf());
                    if (device) device->GetImmediateContext(context.GetAddressOf());
                }
            }
            double ml = -1, mr = -1;
            State const l = Judge(old, 0, context.Get(), ml);
            State const r = Judge(old, 1, context.Get(), mr);
            gAll.Add(l, r);
            NoteMotion(0, l == State::Same ? 0.0 : ml, old.turning);
            NoteMotion(1, r == State::Same ? 0.0 : mr, old.turning);
            if (old.turning) {
                gTurning.Add(l, r);
                if (l == State::New && r == State::New && ml >= 0 && mr >= 0 && (ml + mr) > 1e-4) {
                    ++gMotion.frames;
                    gMotion.sumLeft += ml;
                    gMotion.sumRight += mr;
                    if (ml < kLagRatio * mr) ++gMotion.leftLags;
                    if (mr < kLagRatio * ml) ++gMotion.rightLags;
                }
            }
        }
        old.copied[0] = old.copied[1] = false;
        old.used = false;
    }
    ++gFrame;
    std::uint64_t const now = GetTickCount64();
    if (gWindowStart == 0) gWindowStart = now;
    if (now - gWindowStart >= kWindowMs) LogWindow(now);
}

} // namespace mevr::host::eye_freshness
