// SPDX-License-Identifier: MIT
// Our SteamVR fake headset (research/125): one headset in driver direct mode whose vsync is a clock, so a session holds
// its rate (90 Hz) whatever the desktop and its monitor do, where SteamVR's null driver presents through a desktop window
// and falls to 31 fps with nobody at the machine (gotchas/fake-headset-thirty-fps-gpu-idle-clock). The game still goes
// through SteamVR's own OpenXR runtime and compositor; only the last step, the panel, is ours.
//
// Built by CMake (target mevr-fake-headset) into <build>/mevrfake/, a SteamVR driver folder that
// tools/fake-headset.ps1 -Driver mevrfake copies and registers. Settings (steamvr.vrsettings section driver_mevrfake):
// `profile` (a file in resources/profiles/ without .json, default psvr2), `profilePath` (an absolute path wins),
// `vsyncEvents` (bool, default false: SteamVR times its vsync from PostPresent's return, as ALVR's driver lets it),
// `latePolicy` (hold, adaptive or free: what the panel does with a late frame, fake_headset::LatePolicy) and `gpuLoadMs`
// (extra GPU work at each present, standing in for a real compositor's last pass; 0 none), `reportAsync` and
// `appThrottling` (bools: GetFrameTiming claims async reprojection; Prop_Hmd_SupportsAppThrottling_Bool).
// The headset reports a still head at the tracking origin and no controllers, as the null driver does, unless it is told
// to play a recording's head (tools/fake-headset-head.ps1: SteamVR's own tracking then moves, as with a real head; the
// mod's replay with -NoHead keeps the hands and inputs). Log: %LOCALAPPDATA%\MEVR\fake-headset\driver.log.
//
// The OpenVR driver API (third_party/openvr/openvr_driver.h, BSD-3-Clause, Valve) and the pattern of Valve's
// samples/drivers/simplehmd and ALVR's OvrDirectModeComponent (MIT) were read; no code was copied from either.

#include <Windows.h>
#include <timeapi.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <wrl/client.h>

#pragma warning(push)
#pragma warning(disable : 4100)  // the header's default component bodies leave their parameters unused
#include "openvr_driver.h"
#pragma warning(pop)

#include "core/vr/FakeHeadset.hpp"

#include <algorithm>
#include <atomic>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <share.h>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <mutex>
#include <sstream>
#include <iterator>
#include <string>
#include <thread>
#include <vector>

#pragma comment(lib, "winmm.lib")  // timeBeginPeriod for the head thread's 2 ms steps

namespace {

using Microsoft::WRL::ComPtr;
namespace fh = mevr::vr::fake_headset;

char const kSection[] = "driver_mevrfake";

// ---- time and the log -------------------------------------------------------------------------------------------------

double Now() {
    static LARGE_INTEGER const frequency = [] {
        LARGE_INTEGER f{};
        QueryPerformanceFrequency(&f);
        return f;
    }();
    LARGE_INTEGER c{};
    QueryPerformanceCounter(&c);
    return static_cast<double>(c.QuadPart) / static_cast<double>(frequency.QuadPart);
}

std::mutex gLogMutex;
FILE* gLog = nullptr;

std::filesystem::path DataDir() {
    wchar_t buffer[MAX_PATH] = {};
    DWORD const n = GetEnvironmentVariableW(L"LOCALAPPDATA", buffer, MAX_PATH);
    std::filesystem::path dir = n ? std::filesystem::path(buffer) / L"MEVR" / L"fake-headset" : std::filesystem::temp_directory_path();
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    return dir;
}

void Log(char const* format, ...) {
    char text[1024];
    va_list args;
    va_start(args, format);
    std::vsnprintf(text, sizeof(text), format, args);
    va_end(args);
    std::lock_guard lock(gLogMutex);
    if (!gLog) {
        gLog = _wfsopen((DataDir() / L"driver.log").c_str(), L"a", _SH_DENYNO);  // readable while SteamVR runs
    }
    SYSTEMTIME st{};
    GetLocalTime(&st);
    if (gLog) {
        std::fprintf(gLog, "%02u:%02u:%02u.%03u [pid %lu] %s\n", st.wHour, st.wMinute, st.wSecond, st.wMilliseconds,
            GetCurrentProcessId(), text);
        std::fflush(gLog);
    }
    if (vr::VRDriverLog()) {
        vr::VRDriverLog()->Log(text);
    }
}

std::filesystem::path DriverRoot() {
    HMODULE module = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
        reinterpret_cast<LPCWSTR>(&DriverRoot), &module);
    wchar_t path[MAX_PATH] = {};
    GetModuleFileNameW(module, path, MAX_PATH);
    // <root>\bin\win64\driver_mevrfake.dll
    return std::filesystem::path(path).parent_path().parent_path().parent_path();
}

std::string SettingString(char const* key, char const* fallback) {
    char value[1024] = {};
    vr::EVRSettingsError error = vr::VRSettingsError_None;
    vr::VRSettings()->GetString(kSection, key, value, sizeof(value), &error);
    return error == vr::VRSettingsError_None && value[0] ? std::string(value) : std::string(fallback);
}

double SettingFloat(char const* key, float fallback) {
    vr::EVRSettingsError error = vr::VRSettingsError_None;
    float const value = vr::VRSettings()->GetFloat(kSection, key, &error);
    return error == vr::VRSettingsError_None ? value : fallback;
}

bool SettingBool(char const* key, bool fallback) {
    vr::EVRSettingsError error = vr::VRSettingsError_None;
    bool const value = vr::VRSettings()->GetBool(kSection, key, &error);
    return error == vr::VRSettingsError_None ? value : fallback;
}

fh::Profile LoadProfile() {
    std::filesystem::path path = SettingString("profilePath", "");
    std::string const name = SettingString("profile", "psvr2");
    if (path.empty()) {
        path = DriverRoot() / L"resources" / L"profiles" / (name + ".json");
    }
    std::ifstream in(path, std::ios::binary);
    std::stringstream text;
    text << in.rdbuf();
    std::string error;
    auto profile = fh::ParseProfile(text.str(), &error);
    if (!profile) {
        Log("profile %s: %s; the built-in defaults instead", path.string().c_str(), in ? error.c_str() : "not found");
        return fh::Profile{};
    }
    if (profile->name.empty()) {
        profile->name = name;
    }
    Log("profile %s (%s): eye %ux%u, panel %ux%u, %.1f Hz, IPD %.1f mm, fov out %.1f in %.1f up %.1f down %.1f, composite %s%s",
        profile->name.c_str(), path.string().c_str(), profile->eyeWidth, profile->eyeHeight, profile->panelWidth,
        profile->panelHeight, profile->hz, profile->ipdMeters * 1000.0, profile->fov.out, profile->fov.in, profile->fov.up,
        profile->fov.down, profile->compositeCopy ? "copy" : "none", profile->provisional ? ", provisional" : "");
    return *profile;
}

// ---- the panel's clock and its statistics -----------------------------------------------------------------------------

class Pacer {
public:
    Pacer(double hz, fh::LatePolicy policy) : panel_(Now(), 1.0 / hz, policy) {
        timer_ = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
        if (!timer_) {
            timer_ = CreateWaitableTimerW(nullptr, TRUE, nullptr);
        }
        windowStart_ = Now();
    }
    ~Pacer() {
        if (timer_) {
            CloseHandle(timer_);
        }
    }

    // Blocks until the panel's policy lets the present go (the next vsync, or at once for a late frame under adaptive and
    // free); counts skipped vsyncs, late frames, repeats let through, SteamVR's throttling and the wake-up error.
    void WaitForVsync(bool repeat, uint32_t throttle) {
        double const now = Now();
        fh::PanelPacer::Wake const w = panel_.Present(now, repeat);
        skipped_ += w.skipped;
        doubled_ += w.doubled ? 1 : 0;
        late_ += w.late ? 1 : 0;
        repeats_ += repeat ? 1 : 0;
        passed_ += w.scanned ? 0 : 1;
        throttleMax_ = std::max(throttleMax_, throttle);
        double const at = w.at;
        double const coarse = at - 0.0008;
        double const before = coarse - Now();
        if (before > 0.0 && timer_) {
            LARGE_INTEGER due{};
            due.QuadPart = -static_cast<LONGLONG>(before * 1.0e7);
            if (SetWaitableTimer(timer_, &due, 0, nullptr, nullptr, FALSE)) {
                WaitForSingleObject(timer_, 100);
            }
        }
        while (Now() < at) {
            YieldProcessor();
        }
        errors_.push_back((Now() - at) * 1000.0);
        ++presents_;
        Report();
    }

private:
    void Report() {
        double const now = Now();
        if (now - windowStart_ < 10.0) {
            return;
        }
        std::sort(errors_.begin(), errors_.end());
        double const median = errors_.empty() ? 0.0 : errors_[errors_.size() / 2];
        double const p99 = errors_.empty() ? 0.0 : errors_[std::min(errors_.size() - 1, errors_.size() * 99 / 100)];
        Log("pace (%s): %lld presents in %.1f s (%.1f a second), %lld vsyncs without a new frame, %lld presents doubled on one "
            "vsync, %lld late, %lld repeats (%lld let through at once), SteamVR's throttle up to %u frames, wake error median "
            "%.3f ms p99 %.3f ms",
            fh::LatePolicyName(panel_.Policy()), presents_, now - windowStart_, static_cast<double>(presents_) / (now - windowStart_),
            skipped_, doubled_, late_, repeats_, passed_, throttleMax_, median, p99);
        presents_ = skipped_ = doubled_ = late_ = repeats_ = passed_ = 0;
        throttleMax_ = 0;
        errors_.clear();
        windowStart_ = now;
    }

    fh::PanelPacer panel_;
    HANDLE timer_ = nullptr;
    long long presents_ = 0, skipped_ = 0, doubled_ = 0, late_ = 0, repeats_ = 0, passed_ = 0;
    uint32_t throttleMax_ = 0;
    std::vector<double> errors_;
    double windowStart_ = 0;
};

// ---- the display ------------------------------------------------------------------------------------------------------

class Display : public vr::IVRDisplayComponent {
public:
    explicit Display(fh::Profile const& p) : p_(p) {}
    void GetWindowBounds(int32_t* x, int32_t* y, uint32_t* w, uint32_t* h) override {
        *x = 0;
        *y = 0;
        *w = p_.panelWidth;
        *h = p_.panelHeight;
    }
    bool IsDisplayOnDesktop() override { return false; }
    bool IsDisplayRealDisplay() override { return false; }
    void GetRecommendedRenderTargetSize(uint32_t* w, uint32_t* h) override {
        *w = p_.eyeWidth;
        *h = p_.eyeHeight;
    }
    void GetEyeOutputViewport(vr::EVREye eye, uint32_t* x, uint32_t* y, uint32_t* w, uint32_t* h) override {
        *w = p_.panelWidth / 2;
        *h = p_.panelHeight;
        *x = eye == vr::Eye_Left ? 0 : *w;
        *y = 0;
    }
    void GetProjectionRaw(vr::EVREye eye, float* left, float* right, float* top, float* bottom) override {
        fh::Tangents const t = fh::ProjectionRaw(p_.fov, eye == vr::Eye_Right);
        *left = t.left;
        *right = t.right;
        *top = t.top;
        *bottom = t.bottom;
    }
    vr::DistortionCoordinates_t ComputeDistortion(vr::EVREye, float u, float v) override {
        vr::DistortionCoordinates_t d{};
        d.rfRed[0] = d.rfGreen[0] = d.rfBlue[0] = u;
        d.rfRed[1] = d.rfGreen[1] = d.rfBlue[1] = v;
        return d;
    }
    bool ComputeInverseDistortion(vr::HmdVector2_t* result, vr::EVREye, uint32_t, float u, float v) override {
        result->v[0] = u;
        result->v[1] = v;
        return true;
    }

private:
    fh::Profile p_;
};

// ---- extra GPU work at each present (`gpuLoadMs`) ---------------------------------------------------------------------
// It stands in for the work SteamVR's own last pass does on a real headset (the PS VR2's unexplained 5.34 ms of "copies and
// quads", research/124): copies between two panel-sized textures, as many as the target needs, measured by timestamp
// queries read without waiting.

class GpuLoad {
public:
    GpuLoad(ID3D11Device* device, ID3D11DeviceContext* context, UINT width, UINT height, double targetMs)
        : context_(context), targetMs_(targetMs) {
        D3D11_TEXTURE2D_DESC d{};
        d.Width = width;
        d.Height = height;
        d.MipLevels = d.ArraySize = 1;
        d.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
        d.SampleDesc.Count = 1;
        d.Usage = D3D11_USAGE_DEFAULT;
        d.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
        for (auto& t : textures_) {
            device->CreateTexture2D(&d, nullptr, t.GetAddressOf());
        }
        D3D11_QUERY_DESC disjoint{D3D11_QUERY_TIMESTAMP_DISJOINT, 0}, stamp{D3D11_QUERY_TIMESTAMP, 0};
        for (auto& s : slots_) {
            device->CreateQuery(&disjoint, s.disjoint.GetAddressOf());
            device->CreateQuery(&stamp, s.begin.GetAddressOf());
            device->CreateQuery(&stamp, s.end.GetAddressOf());
        }
        ok_ = textures_[0] && textures_[1] && slots_[0].end;
        Log("gpu load: %.2f ms a present wanted, %ux%u copies, %s", targetMs, width, height, ok_ ? "ready" : "FAILED to create");
    }

    // A new target (gpuload.request): the copies start from where they are.
    void SetTarget(double ms) {
        if (ms != targetMs_) {
            Log("gpu load: %.2f ms a present wanted (was %.2f)", ms, targetMs_);
            targetMs_ = ms;
        }
    }

    // With the context free (after the sync texture is released).
    void Run() {
        if (!ok_ || targetMs_ <= 0.0) {
            return;
        }
        for (auto& s : slots_) {  // read what the GPU has finished, never waiting
            if (!s.busy) {
                continue;
            }
            D3D11_QUERY_DATA_TIMESTAMP_DISJOINT dj{};
            UINT64 b = 0, e = 0;
            if (context_->GetData(s.disjoint.Get(), &dj, sizeof(dj), D3D11_ASYNC_GETDATA_DONOTFLUSH) != S_OK ||
                context_->GetData(s.begin.Get(), &b, sizeof(b), D3D11_ASYNC_GETDATA_DONOTFLUSH) != S_OK ||
                context_->GetData(s.end.Get(), &e, sizeof(e), D3D11_ASYNC_GETDATA_DONOTFLUSH) != S_OK) {
                continue;
            }
            s.busy = false;
            if (dj.Disjoint || dj.Frequency == 0 || e <= b) {
                continue;
            }
            double const ms = static_cast<double>(e - b) * 1000.0 / static_cast<double>(dj.Frequency);
            measured_.push_back(ms);
            double const ratio = std::clamp(targetMs_ / ms, 0.8, 1.25);  // small steps: readings lag a few presents
            copies_ = std::clamp(copies_ * ratio, 1.0, 4000.0);
        }
        Slot* slot = nullptr;
        for (auto& s : slots_) {
            if (!s.busy) {
                slot = &s;
                break;
            }
        }
        if (slot) {
            context_->Begin(slot->disjoint.Get());
            context_->End(slot->begin.Get());
        }
        int const n = static_cast<int>(copies_ + 0.5);
        for (int i = 0; i < n; ++i) {
            context_->CopyResource(textures_[i & 1].Get(), textures_[(i + 1) & 1].Get());
        }
        if (slot) {
            context_->End(slot->end.Get());
            context_->End(slot->disjoint.Get());
            slot->busy = true;
        }
        context_->Flush();
    }

    // The 10 s line's part: wanted, measured median, copies; clears the window.
    std::string Report() {
        std::sort(measured_.begin(), measured_.end());
        char text[160];
        std::snprintf(text, sizeof(text), ", gpu load %.2f ms wanted, %.2f ms measured (median of %zu), %.0f copies", targetMs_,
            measured_.empty() ? 0.0 : measured_[measured_.size() / 2], measured_.size(), copies_);
        measured_.clear();
        return text;
    }

private:
    struct Slot {
        ComPtr<ID3D11Query> disjoint, begin, end;
        bool busy = false;
    };
    ID3D11DeviceContext* context_;
    double targetMs_;
    double copies_ = 8.0;
    bool ok_ = false;
    ComPtr<ID3D11Texture2D> textures_[2];
    Slot slots_[6];
    std::vector<double> measured_;
};

// ---- driver direct mode: the frames SteamVR's compositor hands us ------------------------------------------------------

class DirectMode : public vr::IVRDriverDirectModeComponent {
public:
    DirectMode(fh::Profile const& p, bool vsyncEvents, fh::LatePolicy policy, std::atomic<double> const& gpuLoadMs, bool reportAsync)
        : p_(p), vsyncEvents_(vsyncEvents), gpuLoadMs_(gpuLoadMs), reportAsync_(reportAsync), pacer_(p.hz, policy) {}

    bool Init() {
        // vrcompositor opens our textures on the first adapter (ALVR's driver notes the same); ours is made there too.
        ComPtr<IDXGIFactory1> factory;
        CreateDXGIFactory1(IID_PPV_ARGS(factory.GetAddressOf()));
        ComPtr<IDXGIAdapter1> adapter;
        if (factory) {
            factory->EnumAdapters1(0, adapter.GetAddressOf());
        }
        DXGI_ADAPTER_DESC1 desc{};
        if (adapter) {
            adapter->GetDesc1(&desc);
        }
        D3D_FEATURE_LEVEL const levels[] = {D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0};
        HRESULT const hr = D3D11CreateDevice(adapter.Get(), adapter ? D3D_DRIVER_TYPE_UNKNOWN : D3D_DRIVER_TYPE_HARDWARE, nullptr, 0,
            levels, 2, D3D11_SDK_VERSION, device_.GetAddressOf(), nullptr, context_.GetAddressOf());
        Log("direct mode: D3D11 device on '%ls' (0x%08lx)", desc.Description, static_cast<unsigned long>(hr));
        return SUCCEEDED(hr);
    }

    void CreateSwapTextureSet(uint32_t pid, SwapTextureSetDesc_t const* d, SwapTextureSet_t* out) override {
        std::lock_guard lock(mutex_);
        auto set = std::make_shared<Set>();
        set->pid = pid;
        D3D11_TEXTURE2D_DESC td{};
        td.Width = d->nWidth;
        td.Height = d->nHeight;
        td.MipLevels = 1;
        td.ArraySize = 1;
        td.Format = static_cast<DXGI_FORMAT>(d->nFormat);
        td.SampleDesc.Count = d->nSampleCount ? d->nSampleCount : 1;
        td.Usage = D3D11_USAGE_DEFAULT;
        td.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
        if (td.Format == DXGI_FORMAT_R32G8X24_TYPELESS || td.Format == DXGI_FORMAT_R32_TYPELESS ||
            td.Format == DXGI_FORMAT_R24G8_TYPELESS || td.Format == DXGI_FORMAT_R16_TYPELESS) {
            td.BindFlags = D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE;
        }
        td.MiscFlags = D3D11_RESOURCE_MISC_SHARED;
        for (int i = 0; i < 3; ++i) {
            HRESULT hr = device_->CreateTexture2D(&td, nullptr, set->textures[i].GetAddressOf());
            ComPtr<IDXGIResource> resource;
            HANDLE handle = nullptr;
            if (SUCCEEDED(hr)) {
                hr = set->textures[i].As(&resource);
            }
            if (SUCCEEDED(hr)) {
                hr = resource->GetSharedHandle(&handle);
            }
            if (FAILED(hr)) {
                Log("CreateSwapTextureSet pid %u %ux%u format %u: texture %d failed (0x%08lx)", pid, d->nWidth, d->nHeight,
                    d->nFormat, i, static_cast<unsigned long>(hr));
                return;
            }
            set->handles[i] = handle;
            out->rSharedTextureHandles[i] = reinterpret_cast<vr::SharedTextureHandle_t>(handle);
            byHandle_[handle] = {set, i};
        }
        out->unTextureFlags = 0;
        Log("swap texture set: pid %u, %ux%u, format %u, %u samples", pid, d->nWidth, d->nHeight, d->nFormat, td.SampleDesc.Count);
    }

    void DestroySwapTextureSet(vr::SharedTextureHandle_t handle) override {
        std::lock_guard lock(mutex_);
        auto it = byHandle_.find(reinterpret_cast<HANDLE>(handle));
        if (it == byHandle_.end()) {
            return;
        }
        auto set = it->second.set;
        for (HANDLE h : set->handles) {
            byHandle_.erase(h);
        }
    }

    void DestroyAllSwapTextureSets(uint32_t pid) override {
        std::lock_guard lock(mutex_);
        for (auto it = byHandle_.begin(); it != byHandle_.end();) {
            it = it->second.set->pid == pid ? byHandle_.erase(it) : std::next(it);
        }
    }

    void GetNextSwapTextureSetIndex(vr::SharedTextureHandle_t handles[2], uint32_t (*indices)[2]) override {
        std::lock_guard lock(mutex_);
        ++stats_.nextIndexCalls;
        Set* advanced = nullptr;
        for (int eye = 0; eye < 2; ++eye) {
            auto it = byHandle_.find(reinterpret_cast<HANDLE>(handles[eye]));
            if (it == byHandle_.end()) {
                ++stats_.nextIndexMisses;
                continue;
            }
            auto& set = *it->second.set;
            if (&set != advanced) {  // both eyes in one set: advance it once
                set.next = (set.next + 1) % 3;
                advanced = &set;
            }
            if (indices) {
                (*indices)[eye] = set.next;
            }
        }
    }

    void SubmitLayer(SubmitLayerPerEye_t const (&perEye)[2]) override {
        std::lock_guard lock(mutex_);
        if (layers_ == 0) {
            first_[0] = perEye[0];
            first_[1] = perEye[1];
        }
        ++layers_;
    }

    void Present(vr::SharedTextureHandle_t syncHandle) override {
        std::lock_guard lock(mutex_);
        double const start = Now();
        stats_.layers += layers_;
        layers_ = 0;
        // The compositor presenting the frame it presented last (it timed out waiting for the app's): the same texture.
        repeat_ = first_[0].hTexture != 0 && first_[0].hTexture == lastTexture_;
        lastTexture_ = first_[0].hTexture;
        struct Timed {
            DirectMode& self;
            double start;
            ~Timed() { self.EndPresent(start); }
        } timed{*this, start};
        ComPtr<IDXGIKeyedMutex> keyed;
        if (syncHandle) {
            auto& sync = syncTextures_[syncHandle];
            if (!sync) {
                device_->OpenSharedResource(reinterpret_cast<HANDLE>(syncHandle), IID_PPV_ARGS(sync.GetAddressOf()));
            }
            if (sync) {
                sync.As(&keyed);
            }
        }
        if (!keyed && syncHandle) {
            ++stats_.syncUnopened;
        }
        if (keyed && keyed->AcquireSync(0, 10) != S_OK) {
            ++stats_.syncTimeouts;
            return;
        }
        if (p_.compositeCopy) {
            Composite();
        }
        if (keyed) {
            keyed->ReleaseSync(0);
        }
        double const wanted = gpuLoadMs_.load();
        if (wanted > 0.0 && !gpuLoad_) {
            gpuLoad_ = std::make_unique<GpuLoad>(device_.Get(), context_.Get(), p_.panelWidth, p_.panelHeight, wanted);
        }
        if (gpuLoad_) {
            gpuLoad_->SetTarget(wanted);
            gpuLoad_->Run();
        }
    }

    // SteamVR asks for the frame's timing after each present. The default answer clears the flags it passes in (its motion
    // smoothing bits overlap VRCompositor_ThrottleMask). With `reportAsync` the driver claims to reproject asynchronously
    // itself, as a headset that shows a late frame's predecessor reprojected would (research/125 "Late frames").
    void GetFrameTiming(vr::DriverDirectMode_FrameTiming* timing) override {
        uint32_t const in = timing->m_nReprojectionFlags;
        timing->m_nReprojectionFlags = reportAsync_ ? vr::VRCompositor_ReprojectionAsync : 0;
        std::lock_guard lock(mutex_);
        timingFlagsIn_ |= in;
        ++timingCalls_;
    }

    void PostPresent(Throttling_t const* throttling) override {
        bool repeat = false;
        {
            std::lock_guard lock(mutex_);
            repeat = repeat_;
        }
        pacer_.WaitForVsync(repeat, throttling ? throttling->nFramesToThrottle : 0);
        if (vsyncEvents_) {
            vr::VRServerDriverHost()->VsyncEvent(0.0);
        }
    }

private:
    // Called with mutex_ held, at the end of each Present: its time, and every 10 s a line of the window's counts.
    void EndPresent(double start) {
        double const now = Now();
        stats_.presentMs.push_back((now - start) * 1000.0);
        if (now - stats_.windowStart < 10.0) {
            return;
        }
        auto& ms = stats_.presentMs;
        std::sort(ms.begin(), ms.end());
        Log("present: %zu in %.1f s, time median %.3f ms max %.3f ms, layers %.2f a present, sync unopened %lld, sync timeouts %lld, "
            "next-index calls %lld (handles not ours %lld), frame timing asked %lld (flags in 0x%x)%s",
            ms.size(), now - stats_.windowStart, ms.empty() ? 0.0 : ms[ms.size() / 2], ms.empty() ? 0.0 : ms.back(),
            ms.empty() ? 0.0 : static_cast<double>(stats_.layers) / static_cast<double>(ms.size()), stats_.syncUnopened,
            stats_.syncTimeouts, stats_.nextIndexCalls, stats_.nextIndexMisses, timingCalls_, timingFlagsIn_,
            gpuLoad_ ? gpuLoad_->Report().c_str() : "");
        timingCalls_ = 0;
        timingFlagsIn_ = 0;
        stats_ = Stats{};
        stats_.windowStart = now;
    }

    struct Stats {
        double windowStart = Now();
        std::vector<double> presentMs;
        long long layers = 0, syncUnopened = 0, syncTimeouts = 0, nextIndexCalls = 0, nextIndexMisses = 0;
    };

    struct Set {
        uint32_t pid = 0;
        ComPtr<ID3D11Texture2D> textures[3];
        HANDLE handles[3] = {};
        uint32_t next = 0;
    };
    struct Entry {
        std::shared_ptr<Set> set;
        int index = 0;
    };

    // The compositor's last pass, as GPU work: both eyes of the first layer copied into a panel-sized texture.
    void Composite() {
        for (int eye = 0; eye < 2; ++eye) {
            auto it = byHandle_.find(reinterpret_cast<HANDLE>(first_[eye].hTexture));
            if (it == byHandle_.end()) {
                continue;
            }
            ID3D11Texture2D* source = it->second.set->textures[it->second.index].Get();
            D3D11_TEXTURE2D_DESC sd{};
            source->GetDesc(&sd);
            if (sd.SampleDesc.Count != 1) {
                continue;
            }
            if (!panel_ || panelFormat_ != sd.Format) {
                D3D11_TEXTURE2D_DESC pd{};
                pd.Width = p_.panelWidth;
                pd.Height = p_.panelHeight;
                pd.MipLevels = pd.ArraySize = 1;
                pd.Format = sd.Format;
                pd.SampleDesc.Count = 1;
                pd.Usage = D3D11_USAGE_DEFAULT;
                pd.BindFlags = D3D11_BIND_RENDER_TARGET;
                panel_.Reset();
                device_->CreateTexture2D(&pd, nullptr, panel_.GetAddressOf());
                panelFormat_ = sd.Format;
            }
            if (!panel_) {
                return;
            }
            UINT const half = p_.panelWidth / 2;
            D3D11_BOX box{0, 0, 0, std::min(sd.Width, half), std::min(sd.Height, p_.panelHeight), 1};
            context_->CopySubresourceRegion(panel_.Get(), 0, eye == 0 ? 0 : half, 0, 0, source, 0, &box);
        }
        context_->Flush();
    }

    fh::Profile p_;
    bool vsyncEvents_;
    std::atomic<double> const& gpuLoadMs_;  // the headset's, changed live by gpuload.request
    bool reportAsync_;
    Pacer pacer_;
    long long timingCalls_ = 0;
    uint32_t timingFlagsIn_ = 0;
    std::unique_ptr<GpuLoad> gpuLoad_;
    bool repeat_ = false;
    vr::SharedTextureHandle_t lastTexture_ = 0;
    std::mutex mutex_;
    ComPtr<ID3D11Device> device_;
    ComPtr<ID3D11DeviceContext> context_;
    std::map<HANDLE, Entry> byHandle_;
    std::map<vr::SharedTextureHandle_t, ComPtr<ID3D11Texture2D>> syncTextures_;
    SubmitLayerPerEye_t first_[2] = {};
    uint32_t layers_ = 0;
    ComPtr<ID3D11Texture2D> panel_;
    DXGI_FORMAT panelFormat_ = DXGI_FORMAT_UNKNOWN;
    Stats stats_;
};

// ---- the headset ------------------------------------------------------------------------------------------------------

class Headset : public vr::ITrackedDeviceServerDriver {
public:
    explicit Headset(fh::Profile p) : p_(std::move(p)), display_(p_) {}

    vr::EVRInitError Activate(uint32_t id) override {
        id_ = id;
        vr::PropertyContainerHandle_t const c = vr::VRProperties()->TrackedDeviceToPropertyContainer(id);
        auto* props = vr::VRProperties();
        vr::VRProperties()->SetStringProperty(c, vr::Prop_ModelNumber_String, p_.model.c_str());
        props->SetStringProperty(c, vr::Prop_ManufacturerName_String, p_.manufacturer.c_str());
        props->SetStringProperty(c, vr::Prop_TrackingSystemName_String, p_.trackingSystem.c_str());
        props->SetStringProperty(c, vr::Prop_SerialNumber_String, p_.serial.c_str());
        props->SetStringProperty(c, vr::Prop_RenderModelName_String, "generic_hmd");
        props->SetFloatProperty(c, vr::Prop_DisplayFrequency_Float, static_cast<float>(p_.hz));
        props->SetFloatProperty(c, vr::Prop_UserIpdMeters_Float, static_cast<float>(p_.ipdMeters));
        props->SetFloatProperty(c, vr::Prop_UserHeadToEyeDepthMeters_Float, 0.0f);
        props->SetFloatProperty(c, vr::Prop_SecondsFromVsyncToPhotons_Float, static_cast<float>(p_.secondsFromVsyncToPhotons));
        props->SetUint64Property(c, vr::Prop_CurrentUniverseId_Uint64, 2);  // the null driver's, so fake-headset.ps1's chaperone fits
        props->SetBoolProperty(c, vr::Prop_IsOnDesktop_Bool, false);
        props->SetBoolProperty(c, vr::Prop_DisplayDebugMode_Bool, false);
        props->SetBoolProperty(c, vr::Prop_DriverDirectModeSendsVsyncEvents_Bool, vsyncEvents_);
        props->SetBoolProperty(c, vr::Prop_Hmd_SupportsAppThrottling_Bool, appThrottling_);
        props->SetBoolProperty(c, vr::Prop_DeviceProvidesBatteryStatus_Bool, false);
        props->SetBoolProperty(c, vr::Prop_ContainsProximitySensor_Bool, false);
        vr::HmdMatrix34_t left{}, right{};
        for (int i = 0; i < 3; ++i) {
            left.m[i][i] = right.m[i][i] = 1.0f;
        }
        left.m[0][3] = -static_cast<float>(p_.ipdMeters / 2.0);
        right.m[0][3] = static_cast<float>(p_.ipdMeters / 2.0);
        vr::VRServerDriverHost()->SetDisplayEyeToHead(id, left, right);
        Log("headset activated: id %u, model '%s', system '%s', vsync events %s", id, p_.model.c_str(), p_.trackingSystem.c_str(),
            vsyncEvents_ ? "sent by the driver" : "from PostPresent");
        StartHeadThread();
        return vr::VRInitError_None;
    }

    void Deactivate() override {
        StopHeadThread();
        id_ = vr::k_unTrackedDeviceIndexInvalid;
    }
    void EnterStandby() override {}
    void* GetComponent(char const* name) override {
        if (std::strcmp(name, vr::IVRDisplayComponent_Version) == 0) {
            return &display_;
        }
        if (std::strcmp(name, vr::IVRDriverDirectModeComponent_Version) == 0) {
            if (!direct_) {
                direct_ = std::make_unique<DirectMode>(p_, vsyncEvents_, latePolicy_, gpuLoadMs_, reportAsync_);
                if (!direct_->Init()) {
                    direct_.reset();
                    return nullptr;
                }
            }
            return direct_.get();
        }
        return nullptr;
    }
    void DebugRequest(char const*, char* response, uint32_t size) override {
        if (size) {
            response[0] = 0;
        }
    }
    vr::DriverPose_t GetPose() override {
        std::lock_guard lock(headMutex_);
        return pose_;
    }

    // The still head (none played): vrserver's RunFrame pushes it. A played head is pushed by the head thread instead.
    void RunFrame() {
        if (id_ != vr::k_unTrackedDeviceIndexInvalid && !playing_.load()) {
            vr::DriverPose_t const pose = GetPose();
            vr::VRServerDriverHost()->TrackedDevicePoseUpdated(id_, pose, sizeof(pose));
        }
    }
    void SetVsyncEvents(bool on) { vsyncEvents_ = on; }
    void SetLateFrames(fh::LatePolicy policy, double gpuLoadMs, bool reportAsync, bool appThrottling) {
        latePolicy_ = policy;
        gpuLoadMs_ = std::clamp(gpuLoadMs, 0.0, 20.0);
        reportAsync_ = reportAsync;
        appThrottling_ = appThrottling;
    }

    // The head thread (research/125 "The head through SteamVR"): every 250 ms it takes %LOCALAPPDATA%\MEVR\fake-headset\
    // head.request (tools/fake-headset-head.ps1): "stop", or a recording's path (UTF-8) and optionally "once" on the next
    // line (else it loops). While a recording plays, the head's pose (and its velocities, so SteamVR's prediction works as
    // with a real head) goes to SteamVR at 500 Hz, the recording's LOCAL space laid on the tracking origin.
    void StartHeadThread() {
        running_ = true;
        headThread_ = std::thread([this] { HeadLoop(); });
    }
    void StopHeadThread() {
        running_ = false;
        if (headThread_.joinable()) {
            headThread_.join();
        }
    }
    ~Headset() { StopHeadThread(); }

private:
    static vr::DriverPose_t StillPose() {
        vr::DriverPose_t pose{};
        pose.poseIsValid = true;
        pose.result = vr::TrackingResult_Running_OK;
        pose.deviceIsConnected = true;
        pose.qWorldFromDriverRotation.w = 1.0;
        pose.qDriverFromHeadRotation.w = 1.0;
        pose.qRotation.w = 1.0;
        return pose;
    }

    void TakeHeadRequest() {
        std::filesystem::path const request = DataDir() / L"head.request";
        std::error_code ec;
        if (!std::filesystem::exists(request, ec)) {
            return;
        }
        std::string first, second;
        {
            std::ifstream in(request);
            std::getline(in, first);
            std::getline(in, second);
        }
        std::filesystem::remove(request, ec);
        auto trim = [](std::string& s) {
            while (!s.empty() && (s.back() == '\r' || s.back() == '\n' || s.back() == ' ')) {
                s.pop_back();
            }
        };
        trim(first);
        trim(second);
        if (first.empty() || first == "stop") {
            if (playing_.exchange(false)) {
                std::lock_guard lock(headMutex_);
                pose_ = StillPose();
                Log("head: stopped after %.1f s; the head is still again", Now() - headStart_);
            }
            return;
        }
        int const n = MultiByteToWideChar(CP_UTF8, 0, first.c_str(), -1, nullptr, 0);
        std::wstring wide(n > 0 ? static_cast<std::size_t>(n - 1) : 0, L'\0');
        if (n > 1) {
            MultiByteToWideChar(CP_UTF8, 0, first.c_str(), -1, wide.data(), n);
        }
        std::ifstream file(std::filesystem::path(wide), std::ios::binary);
        std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
        std::string error;
        auto track = fh::ReadHeadTrack(bytes.data(), bytes.size(), &error);
        if (!track) {
            Log("head: %s: %s; the head stays as it was", first.c_str(), error.c_str());
            return;
        }
        track_ = std::make_shared<fh::HeadTrack const>(std::move(*track));
        loop_ = second != "once";
        headStart_ = Now();
        lastHeadLog_ = headStart_;
        headUpdates_ = 0;
        playing_ = true;
        Log("head: playing %s (%zu poses, %.1f s%s) through SteamVR's tracking", first.c_str(), track_->keys.size(),
            static_cast<double>(track_->DurationNs()) * 1e-9, loop_ ? ", looping" : ", once");
    }

    // gpuload.request (tools/fake-headset.ps1 -SetGpuLoadMs): a number of milliseconds, the extra GPU work at each present
    // from now on, so a run can alternate loads within one launch (research/125 "Late frames").
    void TakeGpuLoadRequest() {
        std::filesystem::path const request = DataDir() / L"gpuload.request";
        std::error_code ec;
        if (!std::filesystem::exists(request, ec)) {
            return;
        }
        double ms = -1.0;
        {
            std::ifstream in(request);
            in >> ms;
        }
        std::filesystem::remove(request, ec);
        if (ms < 0.0 || ms > 20.0) {
            Log("gpuload.request: not a number of milliseconds from 0 to 20; the load stays at %.2f ms", gpuLoadMs_.load());
            return;
        }
        gpuLoadMs_ = ms;
        Log("gpuload.request: %.2f ms a present", ms);
    }

    void HeadLoop() {
        timeBeginPeriod(1);
        double nextRequest = 0;
        while (running_) {
            double const now = Now();
            if (now >= nextRequest) {
                nextRequest = now + 0.25;
                TakeHeadRequest();
                TakeGpuLoadRequest();
            }
            if (playing_ && track_ && id_ != vr::k_unTrackedDeviceIndexInvalid) {
                auto const t = static_cast<std::int64_t>((now - headStart_) * 1e9);
                if (!loop_ && t > track_->DurationNs()) {
                    playing_ = false;
                    Log("head: the recording ended after %.1f s; the head holds its last pose", now - headStart_);
                }
                fh::HeadPose const h = fh::SampleHead(*track_, t, loop_);
                vr::DriverPose_t pose = StillPose();
                pose.qRotation = {h.q[3], h.q[0], h.q[1], h.q[2]};
                for (int i = 0; i < 3; ++i) {
                    pose.vecPosition[i] = h.p[i];
                    pose.vecVelocity[i] = playing_ ? h.velocity[i] : 0.0;
                    pose.vecAngularVelocity[i] = playing_ ? h.angularVelocity[i] : 0.0;
                }
                {
                    std::lock_guard lock(headMutex_);
                    pose_ = pose;
                }
                vr::VRServerDriverHost()->TrackedDevicePoseUpdated(id_, pose, sizeof(pose));
                ++headUpdates_;
                if (now - lastHeadLog_ >= 10.0) {
                    Log("head: %llu poses in %.1f s, at %.1f s of the recording (yaw quaternion y %.3f)",
                        static_cast<unsigned long long>(headUpdates_), now - lastHeadLog_,
                        static_cast<double>(t % std::max<std::int64_t>(track_->DurationNs(), 1)) * 1e-9, h.q[1]);
                    headUpdates_ = 0;
                    lastHeadLog_ = now;
                }
            }
            Sleep(2);
        }
        timeEndPeriod(1);
    }

    fh::Profile p_;
    Display display_;
    std::unique_ptr<DirectMode> direct_;
    std::atomic<uint32_t> id_ = vr::k_unTrackedDeviceIndexInvalid;
    bool vsyncEvents_ = false;
    fh::LatePolicy latePolicy_ = fh::LatePolicy::Hold;
    std::atomic<double> gpuLoadMs_ = 0.0;
    bool reportAsync_ = false;
    bool appThrottling_ = false;
    std::mutex headMutex_;
    vr::DriverPose_t pose_ = StillPose();
    std::thread headThread_;
    std::atomic<bool> running_ = false;
    std::atomic<bool> playing_ = false;
    std::shared_ptr<fh::HeadTrack const> track_;  // the head thread's only
    bool loop_ = true;
    double headStart_ = 0, lastHeadLog_ = 0;
    std::uint64_t headUpdates_ = 0;
};

class Provider : public vr::IServerTrackedDeviceProvider {
public:
    vr::EVRInitError Init(vr::IVRDriverContext* context) override {
        VR_INIT_SERVER_DRIVER_CONTEXT(context);
        // Windows' power throttling must not stretch our timer (vrcompositor turns the same off for itself).
        PROCESS_POWER_THROTTLING_STATE state{};
        state.Version = PROCESS_POWER_THROTTLING_CURRENT_VERSION;
        state.ControlMask = PROCESS_POWER_THROTTLING_EXECUTION_SPEED | PROCESS_POWER_THROTTLING_IGNORE_TIMER_RESOLUTION;
        state.StateMask = 0;
        BOOL const unthrottled = SetProcessInformation(GetCurrentProcess(), ProcessPowerThrottling, &state, sizeof(state));
        wchar_t exe[MAX_PATH] = {};
        GetModuleFileNameW(nullptr, exe, MAX_PATH);
        Log("driver mevrfake loaded in %ls (power throttling off: %s)", std::filesystem::path(exe).filename().c_str(),
            unthrottled ? "yes" : "no");
        headset_ = std::make_unique<Headset>(LoadProfile());
        headset_->SetVsyncEvents(SettingBool("vsyncEvents", false));
        std::string const late = SettingString("latePolicy", "hold");
        auto const policy = fh::ParseLatePolicy(late);
        double const gpuLoadMs = std::clamp(SettingFloat("gpuLoadMs", 0.0f), 0.0, 20.0);
        bool const reportAsync = SettingBool("reportAsync", false);
        bool const appThrottling = SettingBool("appThrottling", false);
        Log("late frames: %s%s; gpu load %.2f ms a present; async reprojection reported %s; app throttling %s",
            fh::LatePolicyName(policy.value_or(fh::LatePolicy::Hold)), policy ? "" : " (the setting is not hold, adaptive or free)",
            gpuLoadMs, reportAsync ? "yes" : "no", appThrottling ? "supported" : "not supported");
        headset_->SetLateFrames(policy.value_or(fh::LatePolicy::Hold), gpuLoadMs, reportAsync, appThrottling);
        if (!vr::VRServerDriverHost()->TrackedDeviceAdded("MEVRFAKE-0001", vr::TrackedDeviceClass_HMD, headset_.get())) {
            Log("TrackedDeviceAdded refused the headset");
            return vr::VRInitError_Driver_Unknown;
        }
        return vr::VRInitError_None;
    }
    void Cleanup() override {
        Log("driver mevrfake cleanup");
        headset_.reset();
        VR_CLEANUP_SERVER_DRIVER_CONTEXT();
    }
    char const* const* GetInterfaceVersions() override { return vr::k_InterfaceVersions; }
    void RunFrame() override {
        if (headset_) {
            headset_->RunFrame();
        }
        vr::VREvent_t event{};
        while (vr::VRServerDriverHost()->PollNextEvent(&event, sizeof(event))) {
        }
    }
    bool ShouldBlockStandbyMode() override { return true; }
    void EnterStandby() override { Log("standby entered"); }
    void LeaveStandby() override { Log("standby left"); }

private:
    std::unique_ptr<Headset> headset_;
};

Provider gProvider;

} // namespace

extern "C" __declspec(dllexport) void* HmdDriverFactory(char const* name, int* code) {
    if (std::strcmp(vr::IServerTrackedDeviceProvider_Version, name) == 0) {
        return &gProvider;
    }
    if (code) {
        *code = vr::VRInitError_Init_InterfaceNotFound;
    }
    return nullptr;
}
