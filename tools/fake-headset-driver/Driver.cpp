// SPDX-License-Identifier: MIT
// Our SteamVR fake headset (research/125): one headset in driver direct mode whose vsync is a clock, so a session holds
// its rate (90 Hz) whatever the desktop and its monitor do, where SteamVR's null driver presents through a desktop window
// and falls to 31 fps with nobody at the machine (gotchas/fake-headset-thirty-fps-gpu-idle-clock). The game still goes
// through SteamVR's own OpenXR runtime and compositor; only the last step, the panel, is ours.
//
// Built by CMake (target mevr-fake-headset) into <build>/mevrfake/, a SteamVR driver folder that
// tools/fake-headset.ps1 -Driver mevrfake copies and registers. Settings (steamvr.vrsettings section driver_mevrfake):
// `profile` (a file in resources/profiles/ without .json, default psvr2), `profilePath` (an absolute path wins),
// `vsyncEvents` (bool, default false: SteamVR times its vsync from PostPresent's return, as ALVR's driver lets it).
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
    explicit Pacer(double hz) : clock_(Now(), 1.0 / hz) {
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

    // Blocks until the vsync after now; counts skipped vsyncs and the wake-up error.
    void WaitForVsync() {
        double const now = Now();
        std::int64_t const index = clock_.IndexAfter(now);
        if (lastIndex_ >= 0 && index > lastIndex_ + 1) {
            skipped_ += index - lastIndex_ - 1;
        }
        if (lastIndex_ >= 0 && index <= lastIndex_) {
            ++doubled_;  // two presents for one vsync: wait for the next one
        }
        std::int64_t const target = std::max(index, lastIndex_ + 1);
        lastIndex_ = target;
        double const at = clock_.TimeOf(target);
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
        Log("pace: %lld presents in %.1f s (%.1f a second), %lld vsyncs without a new frame, %lld presents doubled on one vsync, "
            "wake error median %.3f ms p99 %.3f ms",
            presents_, now - windowStart_, static_cast<double>(presents_) / (now - windowStart_), skipped_, doubled_, median, p99);
        presents_ = skipped_ = doubled_ = 0;
        errors_.clear();
        windowStart_ = now;
    }

    fh::VsyncClock clock_;
    HANDLE timer_ = nullptr;
    std::int64_t lastIndex_ = -1;
    long long presents_ = 0, skipped_ = 0, doubled_ = 0;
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

// ---- driver direct mode: the frames SteamVR's compositor hands us ------------------------------------------------------

class DirectMode : public vr::IVRDriverDirectModeComponent {
public:
    DirectMode(fh::Profile const& p, bool vsyncEvents) : p_(p), vsyncEvents_(vsyncEvents), pacer_(p.hz) {}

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
    }

    void PostPresent(Throttling_t const*) override {
        pacer_.WaitForVsync();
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
            "next-index calls %lld (handles not ours %lld)",
            ms.size(), now - stats_.windowStart, ms.empty() ? 0.0 : ms[ms.size() / 2], ms.empty() ? 0.0 : ms.back(),
            ms.empty() ? 0.0 : static_cast<double>(stats_.layers) / static_cast<double>(ms.size()), stats_.syncUnopened,
            stats_.syncTimeouts, stats_.nextIndexCalls, stats_.nextIndexMisses);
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
    Pacer pacer_;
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
                direct_ = std::make_unique<DirectMode>(p_, vsyncEvents_);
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

    void HeadLoop() {
        timeBeginPeriod(1);
        double nextRequest = 0;
        while (running_) {
            double const now = Now();
            if (now >= nextRequest) {
                nextRequest = now + 0.25;
                TakeHeadRequest();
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
