// SPDX-License-Identifier: MIT
// Renders the power wheel's look (src/plugin/PowerWheelDraw, research/55) to PNGs offline, so it can be checked against
// the user's concept (concept/power-wheel.png) without the game or a headset: the host's own ImGui drawing, icons and
// glow (plugin/Glow) on a D3D11 device of its own (hardware, else WARP), each canvas composited over a dark backdrop
// the way the runtime blends a premultiplied quad.
//
//   mevr-power-wheel-preview [output folder] [fonts folder]   (default: .\power-wheel-preview; fonts: third_party\fonts)
//
//   <scene>.png         the wheel with its glow: biotic-six (the concept's arrangement, Lift chosen), each tile chosen in
//                       turn, none chosen, tech, cooling (the cooldowns filling from each tile's bottom), sentinel (one
//                       cooling down, one disabled), eight entries, half open, the hand moved toward a tile; source-*: the
//                       light from the omni-tool on the hand, moving; squad-*: the squad's power wheel at the right hand
//                       (two sides, the cooldowns filling, a refusal's red flash, one squadmate)
//   <scene>-raw.png     the same without the glow (biotic-six only)
//   hint.png            the first-time hint card
//   icons.png           every icon on a tile's glass, in Icon order

#include "core/PngFile.hpp"
#include "core/vr/ImageConvert.hpp"
#include "core/vr/PowerWheel.hpp"
#include "core/vr/SquadPowerWheel.hpp"
#include "plugin/Glow.hpp"
#include "plugin/PowerIcons.hpp"
#include "plugin/PowerWheelDraw.hpp"

#include "imgui.h"
#include "imgui_impl_dx11.h"

#include <array>
#include <Windows.h>
#include <d3d11.h>
#include <objbase.h>
#include <wrl/client.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <functional>
#include <map>
#include <string>
#include <tuple>
#include <vector>

namespace {

using Microsoft::WRL::ComPtr;
namespace draw = mevr::host::power_wheel_draw;
namespace icons = mevr::host::power_icons;
namespace image = mevr::vr::image;
namespace fs = std::filesystem;

struct Gpu {
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    draw::Fonts fonts;
    mevr::host::glow::Glow glow;
    std::map<icons::Icon, ComPtr<ID3D11ShaderResourceView>> icons;
};

struct Picture {
    unsigned width = 0;
    unsigned height = 0;
    std::vector<std::uint8_t> rgba;  // premultiplied, sRGB-encoded (the canvas as the quad gets it)
};

bool MakeTarget(Gpu& gpu, unsigned w, unsigned h, ComPtr<ID3D11Texture2D>& texture, ComPtr<ID3D11RenderTargetView>& rtv,
    ComPtr<ID3D11ShaderResourceView>& srv) {
    D3D11_TEXTURE2D_DESC td{};
    td.Width = w;
    td.Height = h;
    td.MipLevels = 1;
    td.ArraySize = 1;
    td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_DEFAULT;
    td.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    return SUCCEEDED(gpu.device->CreateTexture2D(&td, nullptr, texture.GetAddressOf())) &&
        SUCCEEDED(gpu.device->CreateRenderTargetView(texture.Get(), nullptr, rtv.GetAddressOf())) &&
        SUCCEEDED(gpu.device->CreateShaderResourceView(texture.Get(), nullptr, srv.GetAddressOf()));
}

// One ImGui frame drawn by `paint` into a w x h canvas, with or without the glow, read back.
Picture Render(Gpu& gpu, unsigned w, unsigned h, std::function<void(ImDrawList*)> const& paint, bool withGlow,
    mevr::host::glow::Settings const& glowSettings = {}) {
    Picture out;
    ComPtr<ID3D11Texture2D> canvas, result;
    ComPtr<ID3D11RenderTargetView> canvasRtv, resultRtv;
    ComPtr<ID3D11ShaderResourceView> canvasSrv, resultSrv;
    if (!MakeTarget(gpu, w, h, canvas, canvasRtv, canvasSrv) || !MakeTarget(gpu, w, h, result, resultRtv, resultSrv)) {
        return out;
    }
    D3D11_TEXTURE2D_DESC sd{};
    canvas->GetDesc(&sd);
    sd.Usage = D3D11_USAGE_STAGING;
    sd.BindFlags = 0;
    sd.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Texture2D> staging;
    if (FAILED(gpu.device->CreateTexture2D(&sd, nullptr, staging.GetAddressOf()))) {
        return out;
    }
    ImGuiIO& io = ImGui::GetIO();
    io.DisplaySize = ImVec2(static_cast<float>(w), static_cast<float>(h));
    for (int frame = 0; frame < 2; ++frame) {  // the first frame bakes the glyphs
        io.DeltaTime = 1.0f / 72.0f;
        ImGui_ImplDX11_NewFrame();
        ImGui::NewFrame();
        paint(ImGui::GetBackgroundDrawList());
        ImGui::Render();
        ID3D11RenderTargetView* target = canvasRtv.Get();
        gpu.context->OMSetRenderTargets(1, &target, nullptr);
        float const clear[4] = {0.0f, 0.0f, 0.0f, 0.0f};
        gpu.context->ClearRenderTargetView(target, clear);
        D3D11_VIEWPORT const viewport{0.0f, 0.0f, static_cast<float>(w), static_cast<float>(h), 0.0f, 1.0f};
        gpu.context->RSSetViewports(1, &viewport);
        ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
    }
    ID3D11RenderTargetView* none = nullptr;
    gpu.context->OMSetRenderTargets(1, &none, nullptr);
    if (withGlow && gpu.glow.Apply(gpu.context.Get(), canvasSrv.Get(), w, h, resultRtv.Get(), glowSettings)) {
        gpu.context->CopyResource(staging.Get(), result.Get());
    } else {
        gpu.context->CopyResource(staging.Get(), canvas.Get());
    }
    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (FAILED(gpu.context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) {
        return out;
    }
    out.width = w;
    out.height = h;
    out.rgba.resize(static_cast<std::size_t>(w) * h * 4);
    for (unsigned y = 0; y < h; ++y) {
        std::memcpy(out.rgba.data() + static_cast<std::size_t>(y) * w * 4, static_cast<std::uint8_t const*>(mapped.pData) + static_cast<std::size_t>(y) * mapped.RowPitch,
            static_cast<std::size_t>(w) * 4);
    }
    gpu.context->Unmap(staging.Get(), 0);
    return out;
}

// The backdrop: the concept's mood, a dark blue-grey, lighter at the top.
std::uint32_t Backdrop(unsigned y, unsigned h) {
    float const t = static_cast<float>(y) / static_cast<float>(std::max(h, 1u));
    auto channel = [&](float top, float bottom) { return static_cast<std::uint8_t>(std::lround(top + (bottom - top) * t)); };
    return image::Pack(channel(34, 11), channel(40, 13), channel(58, 22), 255);
}

// A premultiplied quad over the backdrop as the runtime blends it: each channel decoded, src + (1 - a) * dst, encoded.
std::vector<std::uint32_t> OverBackdrop(Picture const& picture) {
    std::vector<std::uint32_t> out(static_cast<std::size_t>(picture.width) * picture.height);
    for (unsigned y = 0; y < picture.height; ++y) {
        std::uint32_t const back = Backdrop(y, picture.height);
        float const br = image::SrgbToLinear(static_cast<float>(back & 0xFF) / 255.0f);
        float const bg = image::SrgbToLinear(static_cast<float>((back >> 8) & 0xFF) / 255.0f);
        float const bb = image::SrgbToLinear(static_cast<float>((back >> 16) & 0xFF) / 255.0f);
        for (unsigned x = 0; x < picture.width; ++x) {
            std::uint8_t const* p = picture.rgba.data() + (static_cast<std::size_t>(y) * picture.width + x) * 4;
            float const a = static_cast<float>(p[3]) / 255.0f;
            float const r = image::SrgbToLinear(static_cast<float>(p[0]) / 255.0f) + (1.0f - a) * br;
            float const g = image::SrgbToLinear(static_cast<float>(p[1]) / 255.0f) + (1.0f - a) * bg;
            float const b = image::SrgbToLinear(static_cast<float>(p[2]) / 255.0f) + (1.0f - a) * bb;
            out[static_cast<std::size_t>(y) * picture.width + x] =
                image::Pack(image::LinearToSrgb8(std::min(r, 1.0f)), image::LinearToSrgb8(std::min(g, 1.0f)), image::LinearToSrgb8(std::min(b, 1.0f)), 255);
        }
    }
    return out;
}

bool Save(fs::path const& path, unsigned w, unsigned h, std::vector<std::uint32_t> const& pixels) {
    std::string error;
    bool const ok = mevr::png::Write(path, static_cast<int>(w), static_cast<int>(h), pixels.data(), &error);
    std::printf("%s: %s\n", path.filename().string().c_str(), ok ? "written" : error.c_str());
    return ok;
}

ComPtr<ID3D11ShaderResourceView> Texture(Gpu& gpu, std::vector<std::uint32_t> const& pixels, unsigned n) {
    D3D11_TEXTURE2D_DESC td{};
    td.Width = n;
    td.Height = n;
    td.MipLevels = 1;
    td.ArraySize = 1;
    td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_IMMUTABLE;
    td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    D3D11_SUBRESOURCE_DATA data{pixels.data(), n * 4, 0};
    ComPtr<ID3D11Texture2D> texture;
    ComPtr<ID3D11ShaderResourceView> srv;
    if (FAILED(gpu.device->CreateTexture2D(&td, &data, texture.GetAddressOf())) ||
        FAILED(gpu.device->CreateShaderResourceView(texture.Get(), nullptr, srv.GetAddressOf()))) {
        return nullptr;
    }
    return srv;
}

ImTextureID IconId(Gpu& gpu, icons::Icon icon) {
    auto it = gpu.icons.find(icon);
    if (it == gpu.icons.end()) {
        it = gpu.icons.emplace(icon, Texture(gpu, icons::Hologram(icons::Picture(icon)), icons::kPixels)).first;
    }
    return static_cast<ImTextureID>(reinterpret_cast<std::uintptr_t>(it->second.Get()));
}

draw::Entry Make(Gpu& gpu, char const* label, icons::Icon icon, draw::Discipline discipline) {
    draw::Entry e;
    e.label = label;
    e.icon = IconId(gpu, icon);
    e.discipline = discipline;
    return e;
}

}  // namespace

int main(int argc, char** argv) {
    fs::path const out = argc > 1 ? fs::path(argv[1]) : fs::path("power-wheel-preview");
    std::error_code ec;
    fs::create_directories(out, ec);
    (void)CoInitializeEx(nullptr, COINIT_MULTITHREADED);

    Gpu gpu;
    D3D_FEATURE_LEVEL level{};
    HRESULT hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, gpu.device.GetAddressOf(),
        &level, gpu.context.GetAddressOf());
    if (FAILED(hr)) {
        hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, gpu.device.GetAddressOf(), &level,
            gpu.context.GetAddressOf());
    }
    if (FAILED(hr)) {
        std::printf("no D3D11 device (0x%08lX)\n", static_cast<unsigned long>(hr));
        return 1;
    }
    std::string error;
    if (!gpu.glow.Initialize(gpu.device.Get(), &error)) {
        std::printf("%s\n", error.c_str());
        return 1;
    }
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    std::string chosen;
    std::vector<fs::path> folders{argc > 2 ? fs::path(argv[2]) : fs::path("third_party") / "fonts"};
    gpu.fonts = draw::LoadFonts(io, folders, chosen);
    if (!ImGui_ImplDX11_Init(gpu.device.Get(), gpu.context.Get())) {
        std::printf("ImGui's D3D11 backend didn't start\n");
        return 1;
    }
    std::printf("fonts: %s\n", chosen.c_str());

    using D = draw::Discipline;
    using I = icons::Icon;
    unsigned const n = draw::kCanvas;
    auto wheel = [&](draw::WheelView const& view, std::string const& name, bool raw = false) {
        Picture const picture = Render(gpu, n, n, [&](ImDrawList* dl) { draw::DrawWheel(dl, gpu.fonts, view); }, true);
        Save(out / (name + ".png"), n, n, OverBackdrop(picture));
        if (raw) {
            Picture const plain = Render(gpu, n, n, [&](ImDrawList* dl) { draw::DrawWheel(dl, gpu.fonts, view); }, false);
            Save(out / (name + "-raw.png"), n, n, OverBackdrop(plain));
        }
    };

    // The concept's arrangement with LE1's six biotics: Barrier, Stasis, Lift (chosen, at the top), Throw, Warp, Singularity.
    draw::WheelView six;
    six.entries = {Make(gpu, "Barrier", I::Barrier, D::Biotic), Make(gpu, "Stasis", I::Stasis, D::Biotic), Make(gpu, "Lift", I::Lift, D::Biotic),
        Make(gpu, "Throw", I::Throw, D::Biotic), Make(gpu, "Warp", I::Warp, D::Biotic), Make(gpu, "Singularity", I::Singularity, D::Biotic)};
    six.selected = 2;
    six.time = 0.3f;
    wheel(six, "biotic-six", true);
    for (int i = 0; i < 6; ++i) {
        draw::WheelView v = six;
        v.selected = i;
        wheel(v, "biotic-six-sel" + std::to_string(i));
    }
    {
        draw::WheelView v = six;
        v.selected = -1;
        wheel(v, "biotic-six-none");
        v = six;
        v.emblem = draw::Emblem::None;
        wheel(v, "biotic-six-no-emblem");
        v = six;
        v.open = 0.5f;
        wheel(v, "biotic-six-opening");
        v = six;
        v.selected = 3;
        v.hand = {70.0f, 45.0f};
        wheel(v, "biotic-six-hand");
        // The light from the omni-tool's display on the hand (plugin/PowerWheel's source): at the centre, then moved toward
        // Throw with the hand, and frames 0.1 s apart to see it move (the pulses, the shimmer, the turning rings).
        v = six;
        v.source = mevr::vr::power_wheel::Vec2{0.0f, -20.0f};
        wheel(v, "source-centre");
        v.selected = 3;
        v.source = mevr::vr::power_wheel::Vec2{60.0f, 30.0f};
        wheel(v, "source-toward-throw");
        v.selectedFor = 0.1f;
        wheel(v, "source-new-pick");
        v.selectedFor = 1.0f;
        for (int f = 0; f < 4; ++f) {
            v.time = 0.3f + 0.1f * static_cast<float>(f);
            wheel(v, "source-frame" + std::to_string(f));
        }
    }
    {
        draw::WheelView v;
        v.entries = {Make(gpu, "Overload", I::Overload, D::Tech), Make(gpu, "Damping", I::Damping, D::Tech),
            Make(gpu, "Sabotage", I::Sabotage, D::Tech), Make(gpu, "AI Hacking", I::Hacking, D::Tech),
            Make(gpu, "Neural Shock", I::NeuralShock, D::Tech), Make(gpu, "Shield Boost", I::ShieldBoost, D::Tech)};
        v.selected = 0;
        wheel(v, "tech");
        // The cooldowns filling from each tile's bottom (an arch at the top, a bowl at the bottom).
        v.entries[1].cooldown = 0.85f;
        v.entries[2].cooldown = 0.6f;
        v.entries[3].cooldown = 0.35f;
        v.entries[4].cooldown = 0.1f;
        v.entries[5].cooldown = 0.5f;
        wheel(v, "cooling");
    }
    {
        draw::WheelView v;
        v.entries = {Make(gpu, "Throw", I::Throw, D::Biotic), Make(gpu, "Lift", I::Lift, D::Biotic), Make(gpu, "Overload", I::Overload, D::Tech),
            Make(gpu, "Damping", I::Damping, D::Tech), Make(gpu, "Barrier", I::Barrier, D::Biotic)};
        v.entries[1].cooldown = 0.6f;
        v.entries[3].enabled = false;
        v.selected = 0;
        wheel(v, "sentinel");
    }
    {
        draw::WheelView v;
        v.entries = {Make(gpu, "Adrenaline Burst", I::Adrenaline, D::Combat), Make(gpu, "Immunity", I::Immunity, D::Combat),
            Make(gpu, "Unity", I::Unity, D::Combat), Make(gpu, "Marksman", I::Marksman, D::Combat), Make(gpu, "Overkill", I::Overkill, D::Combat),
            Make(gpu, "Carnage", I::Carnage, D::Combat), Make(gpu, "Assassination", I::Assassination, D::Combat),
            Make(gpu, "Shield Boost", I::ShieldBoost, D::Tech), Make(gpu, "No power", I::NoPower, D::Combat)};
        v.selected = 4;
        wheel(v, "eight");
        v.selected = 8;  // the last tile: back to neutral
        wheel(v, "eight-no-power");
    }
    {
        // The most a class has (a Sentinel's ten with a bonus power) and No power: eleven tiles, a full ring.
        draw::WheelView v;
        v.entries = {Make(gpu, "Throw", I::Throw, D::Biotic), Make(gpu, "Lift", I::Lift, D::Biotic), Make(gpu, "Stasis", I::Stasis, D::Biotic),
            Make(gpu, "Barrier", I::Barrier, D::Biotic), Make(gpu, "Overload", I::Overload, D::Tech), Make(gpu, "Damping", I::Damping, D::Tech),
            Make(gpu, "Sabotage", I::Sabotage, D::Tech), Make(gpu, "Neural Shock", I::NeuralShock, D::Tech),
            Make(gpu, "Shield Boost", I::ShieldBoost, D::Tech), Make(gpu, "Unity", I::Unity, D::Combat), Make(gpu, "No power", I::NoPower, D::Combat)};
        v.selected = 10;
        wheel(v, "eleven-no-power");
    }
    {
        // The squad's power wheel at the right hand (core/vr/SquadPowerWheel, 2026-12-01): the first squadmate's powers down the
        // left side, the second's down the right, each named at its top corner, the light from the bottom gap, as
        // plugin/PowerWheel's SquadPowersLayer sets it up.
        namespace spw = mevr::vr::squad_power_wheel;
        auto squad = [&](std::vector<draw::Entry> const& left, std::vector<draw::Entry> const& right, char const* leftName,
                         char const* rightName, int selected) {
            spw::Layout const layout = spw::MakeLayout(static_cast<int>(left.size()), static_cast<int>(right.size()));
            draw::WheelView v;
            v.entries = left;
            v.entries.insert(v.entries.end(), right.begin(), right.end());
            v.angles = layout.angles;
            v.halfWidthDeg = layout.halfWidthDeg;
            v.halfWidths = layout.halfWidths;
            v.innerRadii = layout.innerRadii;
            v.outerRadii = layout.outerRadii;
            v.sideNames = {leftName, rightName};
            v.layout.gapCentreDeg = -90.0f;
            v.selected = selected;
            return v;
        };
        std::vector<draw::Entry> const liara{Make(gpu, "Lift", I::Lift, D::Biotic), Make(gpu, "Throw", I::Throw, D::Biotic),
            Make(gpu, "Singularity", I::Singularity, D::Biotic), Make(gpu, "Warp", I::Warp, D::Biotic)};
        std::vector<draw::Entry> kaidan{Make(gpu, "Throw", I::Throw, D::Biotic), Make(gpu, "Lift", I::Lift, D::Biotic),
            Make(gpu, "Overload", I::Overload, D::Tech)};
        kaidan[2].cooldown = 0.6f;
        wheel(squad(liara, kaidan, "Liara", "Kaidan", 2), "squad-four-three");
        {
            // The cooldowns filling from each tile's bottom, from just cast to nearly ready.
            std::vector<draw::Entry> cooling = liara;
            std::vector<draw::Entry> cooling2 = kaidan;
            cooling[0].cooldown = 0.9f;
            cooling[1].cooldown = 0.65f;
            cooling[2].cooldown = 0.4f;
            cooling2[0].cooldown = 0.75f;
            cooling2[1].cooldown = 0.15f;
            cooling2[2].cooldown = 0.5f;
            wheel(squad(cooling, cooling2, "Liara", "Kaidan", 3), "squad-cooling");
        }
        draw::WheelView refused = squad(liara, kaidan, "Liara", "Kaidan", 6);
        refused.refusedFor = 0.1f;
        wheel(refused, "squad-refused");
        std::vector<draw::Entry> const wrex{Make(gpu, "Throw", I::Throw, D::Biotic), Make(gpu, "Lift", I::Lift, D::Biotic),
            Make(gpu, "Warp", I::Warp, D::Biotic), Make(gpu, "Stasis", I::Stasis, D::Biotic), Make(gpu, "Barrier", I::Barrier, D::Biotic),
            Make(gpu, "Immunity", I::Immunity, D::Combat), Make(gpu, "Carnage", I::Carnage, D::Combat)};
        std::vector<draw::Entry> const tali{Make(gpu, "Overload", I::Overload, D::Tech), Make(gpu, "Sabotage", I::Sabotage, D::Tech),
            Make(gpu, "Damping", I::Damping, D::Tech), Make(gpu, "AI Hacking", I::Hacking, D::Tech),
            Make(gpu, "Shield Boost", I::ShieldBoost, D::Tech)};
        wheel(squad(wrex, tali, "Wrex", "Tali", 3), "squad-seven-five");
        // Two full sides: eight a side, both in two rows; an inner tile lit.
        std::vector<draw::Entry> wrexEight = wrex;
        wrexEight.push_back(Make(gpu, "Shield Boost", I::ShieldBoost, D::Tech));
        std::vector<draw::Entry> kaidanEight{Make(gpu, "Throw", I::Throw, D::Biotic), Make(gpu, "Lift", I::Lift, D::Biotic),
            Make(gpu, "Stasis", I::Stasis, D::Biotic), Make(gpu, "Barrier", I::Barrier, D::Biotic), Make(gpu, "Overload", I::Overload, D::Tech),
            Make(gpu, "Damping", I::Damping, D::Tech), Make(gpu, "Sabotage", I::Sabotage, D::Tech), Make(gpu, "Neural Shock", I::NeuralShock, D::Tech)};
        wheel(squad(wrexEight, kaidanEight, "Wrex", "Kaidan", 11), "squad-eight-eight");
        wheel(squad(liara, kaidanEight, "Liara", "Kaidan", 5), "squad-four-eight");
        wheel(squad(liara, {}, "Liara", "", 1), "squad-one");

        // The weapons' band (2026-12-03): each side's carried weapons beyond its powers, the powers' rings scaled into the wider
        // quad, the one in hand edged orange; the light from the omni-tool watch on the right wrist (below and right of the centre,
        // where the eyes see it on the wheel), as plugin/PowerWheel's SquadPowersLayer sets it up.
        auto armed = [&](std::vector<draw::Entry> const& left, std::vector<draw::Entry> const& right, std::vector<int> const& leftWeapons,
                         int leftHeld, std::vector<int> const& rightWeapons, int rightHeld, char const* leftName, char const* rightName,
                         int selected) {
            spw::Layout const layout =
                spw::MakeLayout(static_cast<int>(left.size()), static_cast<int>(right.size()), leftWeapons, rightWeapons);
            draw::WheelView v;
            v.entries = left;
            v.entries.insert(v.entries.end(), right.begin(), right.end());
            auto weapon = [&](int type, bool held) {
                draw::Entry e = Make(gpu, spw::WeaponShortLabel(type), static_cast<icons::Icon>(mevr::vr::power_wheel::WeaponIcon(type)), D::Combat);
                e.weapon = true;
                e.inHand = held;
                return e;
            };
            for (int type : leftWeapons) v.entries.push_back(weapon(type, type == leftHeld));
            for (int type : rightWeapons) v.entries.push_back(weapon(type, type == rightHeld));
            v.angles = layout.angles;
            v.halfWidthDeg = layout.halfWidthDeg;
            v.halfWidths = layout.halfWidths;
            v.innerRadii = layout.innerRadii;
            v.outerRadii = layout.outerRadii;
            v.scale = layout.scale;
            v.sideNames = {leftName, rightName};
            v.layout.gapCentreDeg = -90.0f;
            v.selected = selected;
            v.source = mevr::vr::power_wheel::Vec2{70.0f, -330.0f};
            return v;
        };
        wheel(armed(liara, kaidan, {0, 1, 2, 3}, 0, {0, 2, 3}, 2, "Liara", "Kaidan", 2), "squad-weapons");
        wheel(armed(liara, kaidan, {0, 1, 2, 3}, 0, {0, 2, 3}, 2, "Liara", "Kaidan", 8), "squad-weapons-lit");
        wheel(armed(wrex, tali, {0, 1}, 1, {0, 1, 4}, 0, "Garrus", "Tali", 12), "squad-weapons-seven-five");
        wheel(armed(wrexEight, kaidanEight, {0, 1, 2, 3}, 2, {0, 1, 2, 3}, 3, "Wrex", "Kaidan", 1), "squad-weapons-eight-eight");
        wheel(armed(liara, {}, {0, 4}, 4, {}, -1, "Miranda", "", 5), "squad-weapons-one");

        // The omni-tool watch on the right wrist (draw::DrawWatch): powering up, steady, a tile just lit.
        for (auto const& [name, open, sincePick, lit] : {std::tuple{"watch-opening", 0.5f, 10.0f, false},
                 std::tuple{"watch", 1.0f, 10.0f, false}, std::tuple{"watch-pick", 1.0f, 0.08f, true}}) {
            draw::WatchView w;
            w.open = open;
            w.time = 1.3f;
            w.sincePick = sincePick;
            w.chosen = lit;
            Picture const picture =
                Render(gpu, draw::kWatchCanvas, draw::kWatchCanvas, [&](ImDrawList* dl) { draw::DrawWatch(dl, w); }, true);
            Save(out / (std::string(name) + ".png"), draw::kWatchCanvas, draw::kWatchCanvas, OverBackdrop(picture));
        }
    }

    // The hint card.
    {
        draw::HintView hint;
        Picture const picture = Render(gpu, draw::kHintWidth, draw::kHintHeight, [&](ImDrawList* dl) { draw::DrawHint(dl, gpu.fonts, hint); }, true);
        Save(out / "hint.png", draw::kHintWidth, draw::kHintHeight, OverBackdrop(picture));
    }

    // The how-to-cast card after an equip (coach-<kind>-<frame>.png): each gesture at three points of its loop.
    {
        namespace pwc = mevr::vr::power_wheel;
        struct Case {
            pwc::Coach coach;
            char const* power;
        };
        for (Case const c : {Case{pwc::Coach::Target, "Throw"}, Case{pwc::Coach::Place, "Singularity"}, Case{pwc::Coach::Forward, "Barrier"},
                 Case{pwc::Coach::Chest, "Barrier"}, Case{pwc::Coach::Gun, "Marksman"}, Case{pwc::Coach::Raise, "Unity"},
                 Case{pwc::Coach::Biotics, "Biotics"}, Case{pwc::Coach::ChestPress, "First Aid"}}) {
            for (int f = 0; f < 3; ++f) {
                draw::CoachView v;
                v.coach = c.coach;
                v.name = c.power;
                v.time = 1.8f * (0.2f + 0.3f * static_cast<float>(f)) + 1.8f;  // the loop at 0.2, 0.5, 0.8 (its second time round)
                Picture const picture =
                    Render(gpu, draw::kHintWidth, draw::kHintHeight, [&](ImDrawList* dl) { draw::DrawCoach(dl, gpu.fonts, v); }, true);
                Save(out / ("coach-" + std::string(pwc::Name(c.coach)) + "-" + std::to_string(f) + ".png"), draw::kHintWidth,
                    draw::kHintHeight, OverBackdrop(picture));
            }
        }
        // The Biotics card (research/88) with ME1's and the sequels' assignments: each assigned gesture mid-motion
        // (coach-biotics-<game>-<n>.png).
        struct Set {
            char const* game;
            std::array<char const*, pwc::kCoachGestures> powers;
            bool tech = false;
        };
        // ME1's Adept (Warp and Stasis on the fist layer), ME3's Vanguard (Charge, Nova, Shockwave), a sequel save without fists;
        // the Tech card (research/88 section 15): ME3's Engineer, ME1's Engineer (coach-tech-<game>-<n>.png).
        for (Set const set : {Set{"le1", {"Lift", "Throw", "Singularity", "Barrier", "", "Stasis", "Warp", "", ""}},
                 Set{"le3", {"", "", "Pull", "", "", "Shockwave", "Biotic Charge", "", "Nova"}},
                 Set{"le2", {"Singularity", "Throw", "Pull", "Barrier", "Slam", "", "", "", ""}},
                 Set{"le3", {"Combat Drone", "Overload", "", "", "Sentry Turret", "Cryo Blast", "Incinerate", "Sabotage", ""}, true},
                 Set{"le1", {"", "Overload", "AI Hacking", "Shield Boost", "Damping", "", "Sabotage", "Neural Shock", ""}, true}}) {
            int shown = 0;
            for (char const* p : set.powers) shown += *p != 0 ? 1 : 0;
            for (int k = 0; k < shown; ++k) {
                draw::CoachView v;
                v.coach = pwc::Coach::Biotics;
                v.name = set.tech ? "Tech" : "Biotics";
                v.tech = set.tech;
                for (int g = 0; g < pwc::kCoachGestures; ++g) v.biotics[static_cast<std::size_t>(g)] = set.powers[static_cast<std::size_t>(g)];
                v.time = 2.2f * (static_cast<float>(k) + 0.5f);
                Picture const picture =
                    Render(gpu, draw::kHintWidth, draw::kHintHeight, [&](ImDrawList* dl) { draw::DrawCoach(dl, gpu.fonts, v); }, true);
                Save(out / (std::string(set.tech ? "coach-tech-" : "coach-biotics-") + set.game + "-" + std::to_string(k) + ".png"),
                    draw::kHintWidth, draw::kHintHeight, OverBackdrop(picture));
            }
        }
    }

    // The arm's cooldown overlay (research/88 section 16): the badges as the host places them over a left forearm held across the
    // body below the eyes (the watch check), projected onto the canvas facing the eyes (arm-<set>.png).
    {
        namespace ao = mevr::vr::arm_overlay;
        struct ArmSet {
            char const* name;
            bool tech;
            std::vector<std::tuple<int, char const*, icons::Icon, float, float>> powers;  // gesture, label, icon, cooldown, seconds
        };
        using I = icons::Icon;
        std::vector<ArmSet> const sets{
            {"biotics-me1", false, {{1, "Throw", I::Throw, 0.32f, 3.8f}, {2, "Singularity", I::Singularity, 0.62f, 7.4f},
                                       {0, "Lift", I::Lift, 0.16f, 1.9f}, {3, "Barrier", I::Barrier, 0.47f, 5.6f},
                                       {6, "Warp", I::Warp, 1.0f, 12.0f}, {5, "Stasis", I::Stasis, 0.05f, 0.6f}}},
            {"biotics-ready", false, {{1, "Throw", I::Throw, 0.0f, 0.0f}, {2, "Pull", I::Lift, 0.0f, 0.0f}, {0, "Singularity", I::Singularity, 0.0f, 0.0f},
                                         {4, "Slam", I::Lift, 0.0f, 0.0f}}},
            {"tech-me3", true, {{1, "Overload", I::Overload, 0.45f, 4.1f}, {0, "Combat Drone", I::Hacking, 0.45f, 4.1f},
                                   {4, "Sentry Turret", I::Damping, 0.45f, 4.1f}, {6, "Incinerate", I::Overload, 0.45f, 4.1f},
                                   {5, "Cryo Blast", I::NeuralShock, 0.45f, 4.1f}, {7, "Sabotage", I::Sabotage, 0.45f, 4.1f}}},
        };
        for (ArmSet const& set : sets) {
            ao::View arm;
            arm.elbow = {-0.25f, 1.25f, -0.33f};
            arm.wrist = {0.0f, 1.26f, -0.40f};
            arm.fingers = {0.96f, 0.0f, -0.28f};
            XrVector3f const eye{0.0f, 1.62f, 0.0f};
            std::array<bool, ao::kBadges> present{};
            for (auto const& p : set.powers) present[static_cast<std::size_t>(std::get<0>(p))] = true;
            auto const slots = ao::Slots(present);
            std::vector<XrVector3f> anchors;
            XrVector3f centre{};
            for (auto const& p : set.powers) {
                anchors.push_back(ao::Anchor(arm, slots[static_cast<std::size_t>(std::get<0>(p))], eye));
                centre = {centre.x + anchors.back().x, centre.y + anchors.back().y, centre.z + anchors.back().z};
            }
            float const count = static_cast<float>(anchors.size());
            centre = {centre.x / count, centre.y / count, centre.z / count};
            XrPosef const pose = mevr::vr::power_wheel::Place(centre, eye, 0.0f);
            float const heightM = draw::kArmWidthM * static_cast<float>(draw::kArmHeight) / static_cast<float>(draw::kArmWidth);
            draw::ArmView v;
            v.tech = set.tech;
            v.time = 0.3f;
            for (std::size_t i = 0; i < set.powers.size(); ++i) {
                auto const at = ao::Project(anchors[i], eye, pose);
                if (!at) continue;
                draw::ArmBadge b;
                b.at = {(at->x / draw::kArmWidthM + 0.5f) * static_cast<float>(draw::kArmWidth), (0.5f - at->y / heightM) * static_cast<float>(draw::kArmHeight)};
                b.icon = Make(gpu, std::get<1>(set.powers[i]), std::get<2>(set.powers[i]), set.tech ? draw::Discipline::Tech : draw::Discipline::Biotic).icon;
                b.cooldown = std::get<3>(set.powers[i]);
                b.timer = ao::SecondsText(std::get<4>(set.powers[i]), b.cooldown);
                v.badges.push_back(b);
            }
            std::vector<ao::Point2> centres;
            for (draw::ArmBadge const& b : v.badges) centres.push_back({b.at.x, b.at.y});
            ao::Separate(centres, draw::kArmBadgeWM * v.pxPerM * 1.04f, draw::kArmBadgeHM * v.pxPerM * 1.12f);
            for (std::size_t i = 0; i < centres.size(); ++i) v.badges[i].at = {centres[i].x, centres[i].y};
            Picture const picture = Render(gpu, draw::kArmWidth, draw::kArmHeight, [&](ImDrawList* dl) { draw::DrawArm(dl, gpu.fonts, v); }, true);
            Save(out / (std::string("arm-") + set.name + ".png"), draw::kArmWidth, draw::kArmHeight, OverBackdrop(picture));
        }
    }

    // The lock's marker (research/55 section 4): locked and ready, closing in, cooling down, a place, a cast's flash. Shown
    // over the backdrop at 2x for a closer look.
    {
        unsigned const m = draw::kLockCanvas;
        auto lock = [&](draw::LockDrawView const& v, std::string const& name) {
            Picture const picture = Render(gpu, m, m, [&](ImDrawList* dl) { draw::DrawLock(dl, v); }, true);
            Save(out / (name + ".png"), m, m, OverBackdrop(picture));
        };
        draw::LockDrawView v;
        v.icon = IconId(gpu, I::Throw);
        lock(v, "lock-ready");
        draw::LockDrawView closing = v;
        closing.lockedFor = 0.06f;
        lock(closing, "lock-closing");
        draw::LockDrawView cooling = v;
        cooling.ready = false;
        cooling.cooldown = 0.35f;
        lock(cooling, "lock-cooling");
        draw::LockDrawView hidden = v;  // the push would seek it behind cover (research/86 section 10.11)
        hidden.hidden = true;
        lock(hidden, "lock-hidden");
        draw::LockDrawView hiddenCooling = cooling;
        hiddenCooling.hidden = true;
        lock(hiddenCooling, "lock-hidden-cooling");
        draw::LockDrawView place = v;
        place.onActor = false;
        place.icon = IconId(gpu, I::Singularity);
        place.time = 0.4f;
        lock(place, "lock-place");
        draw::LockDrawView cast = v;
        cast.sinceCast = 0.10f;
        cast.ready = false;
        cast.cooldown = 0.98f;
        lock(cast, "lock-cast");
    }

    // Self-cast targets and the confirmation card, using the host's drawing on its existing canvases.
    {
        namespace pwc = mevr::vr::power_wheel;
        for (int i = 0; i < 6; ++i) {
            char const* const names[] = {"self-target-faint", "self-target-near", "self-target-in-range", "self-ring-half", "self-success", "self-refusal"};
            pwc::SelfView v;
            v.look = i == 0 ? pwc::SelfLook::Faint : i == 1 ? pwc::SelfLook::Near : pwc::SelfLook::InRange;
            v.progress = i == 3 ? 0.5f : i == 4 ? 1.0f : 0.0f;
            v.confirmation = i == 4 ? pwc::Confirmation::Success : i == 5 ? pwc::Confirmation::Refused : pwc::Confirmation::None;
            v.confirmationFor = 0.08f;
            std::snprintf(v.name, sizeof(v.name), "%s", "Overkill");
            std::snprintf(v.reason, sizeof(v.reason), "%s", "Cooling down 40%");
            Picture const picture = Render(gpu, draw::kLockCanvas, draw::kLockCanvas,
                [&](ImDrawList* dl) { draw::DrawSelfTarget(dl, v); }, true);
            Save(out / (std::string(names[i]) + ".png"), draw::kLockCanvas, draw::kLockCanvas, OverBackdrop(picture));
            if (i >= 4) {
                Picture const card = Render(gpu, draw::kHintWidth, draw::kHintHeight,
                    [&](ImDrawList* dl) { draw::DrawConfirmation(dl, gpu.fonts, v); }, true);
                Save(out / (std::string(names[i]) + "-message.png"), draw::kHintWidth, draw::kHintHeight, OverBackdrop(card));
            }
        }
    }

    // Every icon on a tile's glass.
    {
        int const count = static_cast<int>(I::Count);
        int const columns = 5;
        int const rows = (count + columns - 1) / columns;
        unsigned const cell = 200;
        unsigned const w = cell * columns;
        unsigned const h = cell * static_cast<unsigned>(rows);
        Picture const picture = Render(gpu, w, h,
            [&](ImDrawList* dl) {
                for (int i = 0; i < count; ++i) {
                    float const x = static_cast<float>((i % columns) * static_cast<int>(cell));
                    float const y = static_cast<float>((i / columns) * static_cast<int>(cell));
                    dl->AddRectFilled({x + 6.0f, y + 6.0f}, {x + cell - 6.0f, y + cell - 6.0f}, IM_COL32(10, 24, 56, 220), 6.0f);
                    dl->AddRect({x + 6.0f, y + 6.0f}, {x + cell - 6.0f, y + cell - 6.0f}, IM_COL32(92, 158, 255, 255), 6.0f, 0, 2.0f);
                    dl->AddImage(ImTextureRef(IconId(gpu, static_cast<I>(i))), {x + 22.0f, y + 14.0f}, {x + cell - 22.0f, y + cell - 30.0f});
                    dl->AddText(gpu.fonts.label, 22.0f, {x + 14.0f, y + cell - 32.0f}, IM_COL32(230, 238, 255, 255), icons::Name(static_cast<I>(i)));
                }
            },
            true);
        Save(out / "icons.png", w, h, OverBackdrop(picture));
    }

    // The game's own icons (the owner, 2026-12-01), from the player's game-art cache when there is one: every frame of the game's
    // icon sprite on a tile's glass (an empty tile: the frame draws nothing), and a wheel with them. LE1 (IconFiller): the six
    // biotics (EPowerIcons - 1: Barrier 21, Stasis 23, Lift 22, Throw 24, Warp 25, Singularity 26). LE2 (ME2_PowerWheel's icon
    // sprite, SFXPower.Icon - 1): an Adept's six (Throw 24, Pull 42, Warp 25, Singularity 26, Shockwave 49, Slam 45) and an
    // Engineer's (Overload 51, Incinerate 58, Cryo Blast 59, Combat Drone 41, AI Hacking 5, Barrier 21).
    struct GameWheel {
        char const* name;
        std::array<char const*, 6> labels;
        std::array<int, 6> frames;
        std::array<D, 6> disciplines;
    };
    struct GameSet {
        icons::GameIcons game;
        char const* file;
        char const* prefix;
        std::vector<GameWheel> wheels;
    };
    std::vector<GameSet> const sets = {
        {icons::GameIcons::Le1, "GUI_SF_InGameGui.PC_MainWheel.gfx", "",
            {{"biotic-six-game", {"Barrier", "Stasis", "Lift", "Throw", "Warp", "Singularity"}, {21, 23, 22, 24, 25, 26},
                {D::Biotic, D::Biotic, D::Biotic, D::Biotic, D::Biotic, D::Biotic}}}},
        {icons::GameIcons::Le2, "GUI_SF_ME2_PowerWheel.ME2_PowerWheel.gfx", "me2-",
            {{"me2-adept-game", {"Throw", "Pull", "Warp", "Singularity", "Shockwave", "Slam"}, {24, 42, 25, 26, 49, 45},
                 {D::Biotic, D::Biotic, D::Biotic, D::Biotic, D::Biotic, D::Biotic}},
                {"me2-engineer-game", {"Overload", "Incinerate", "Cryo Blast", "Combat Drone", "AI Hacking", "Barrier"},
                    {51, 58, 59, 41, 5, 21}, {D::Tech, D::Tech, D::Tech, D::Tech, D::Tech, D::Biotic}}}},
    };
    for (GameSet const& set : sets) {
        std::map<int, ComPtr<ID3D11ShaderResourceView>> game;
        auto gameIcon = [&](int frame) -> ImTextureID {
            auto it = game.find(frame);
            if (it == game.end()) {
                std::vector<std::uint32_t> const picture = icons::GamePicture(frame, set.game);
                it = game.emplace(frame, picture.empty() ? nullptr : Texture(gpu, icons::Hologram(picture), icons::kPixels)).first;
            }
            return static_cast<ImTextureID>(reinterpret_cast<std::uintptr_t>(it->second.Get()));
        };
        int const count = icons::GameIconFrames(set.game);
        if (count == 0) {
            std::printf("no game-art cache (%s): the game's icons not drawn\n", set.file);
            continue;
        }
        int const columns = 10, rows = (count + columns - 1) / columns;
        unsigned const cell = 160, w = cell * columns, h = cell * static_cast<unsigned>(rows);
        Picture const sheet = Render(gpu, w, h,
            [&](ImDrawList* dl) {
                for (int i = 0; i < count; ++i) {
                    float const x = static_cast<float>((i % columns) * static_cast<int>(cell));
                    float const y = static_cast<float>((i / columns) * static_cast<int>(cell));
                    dl->AddRectFilled({x + 6.0f, y + 6.0f}, {x + cell - 6.0f, y + cell - 6.0f}, IM_COL32(10, 24, 56, 220), 6.0f);
                    dl->AddRect({x + 6.0f, y + 6.0f}, {x + cell - 6.0f, y + cell - 6.0f}, IM_COL32(92, 158, 255, 255), 6.0f, 0, 2.0f);
                    if (ImTextureID const t = gameIcon(i)) dl->AddImage(ImTextureRef(t), {x + 18.0f, y + 12.0f}, {x + cell - 18.0f, y + cell - 24.0f});
                    dl->AddText(gpu.fonts.label, 18.0f, {x + 12.0f, y + cell - 26.0f}, IM_COL32(230, 238, 255, 255), std::to_string(i).c_str());
                }
            },
            true);
        Save(out / (std::string(set.prefix) + "game-icons.png"), w, h, OverBackdrop(sheet));
        int empty = 0;
        for (int i = 0; i < count; ++i) empty += gameIcon(i) == ImTextureID{} ? 1 : 0;
        std::printf("%s: %d frames, %d draw nothing\n", set.file, count, empty);
        for (GameWheel const& g : set.wheels) {
            draw::WheelView v = six;
            for (std::size_t i = 0; i < 6; ++i) {
                v.entries[i].label = g.labels[i];
                v.entries[i].discipline = g.disciplines[i];
                v.entries[i].icon = gameIcon(g.frames[i]);
            }
            wheel(v, g.name, true);
        }
        game.clear();
    }

    gpu.icons.clear();
    gpu.glow.Shutdown();
    ImGui_ImplDX11_Shutdown();
    ImGui::DestroyContext();
    return 0;
}
