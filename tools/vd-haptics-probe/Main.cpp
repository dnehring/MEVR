// SPDX-License-Identifier: MIT
// vd-haptics-probe: does Virtual Desktop's LibOVR implementation (the DLL Virtual Desktop's OpenXR runtime, VDXR, loads)
// support buffered Touch haptics, and does its basic vibration honour a frequency? (research/105 "Virtual Desktop reduces
// every cue to frame-rounded amplitude"). A black-box test through LibOVR's public API only (the calls VDXR itself makes,
// plus the buffered-haptics calls LibOVR documents): no disassembly, no decompiling. Needs the headset connected through
// Virtual Desktop and no game running.
//
//   mevr-vd-haptics-probe.exe query   load, initialize (invisible), create a session, print what the haptics calls answer
//   mevr-vd-haptics-probe.exe feel    the same, focus-aware, then plays test vibrations on the LEFT controller (narrated)
//                                     and the buffered pattern if the runtime offers one
//
// The few LibOVR declarations below are the API's documented interface (types and signatures), written here by hand.

#include <Windows.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

namespace {

using ovrResult = std::int32_t;
using ovrBool = char;
struct ovrSessionOpaque;
using ovrSession = ovrSessionOpaque*;
using ovrLogCallback = void(__cdecl*)(std::uintptr_t, int, char const*);

struct alignas(8) ovrInitParams {
    std::uint32_t Flags;
    std::uint32_t RequestedMinorVersion;
    ovrLogCallback LogCallback;
    std::uintptr_t UserData;
    std::uint32_t ConnectionTimeoutMS;
    std::uint32_t pad0;
};
struct alignas(8) ovrGraphicsLuid {
    char Reserved[8];
};
struct ovrErrorInfo {
    ovrResult Result;
    char ErrorString[512];
};
struct ovrSessionStatus {
    ovrBool IsVisible, HmdPresent, HmdMounted, DisplayLost, ShouldQuit, ShouldRecenter, HasInputFocus, OverlayPresent, DepthRequested;
};
struct ovrTouchHapticsDesc {
    int SampleRateHz;
    int SampleSizeInBytes;
    int QueueMinSizeToAvoidStarvation;
    int SubmitMinSamples;
    int SubmitMaxSamples;
    int SubmitOptimalSamples;
};
struct ovrHapticsBuffer {
    void const* Samples;
    int SamplesCount;
    int SubmitMode;  // ovrHapticsBufferSubmit_Enqueue = 0
};
struct ovrHapticsPlaybackState {
    int RemainingQueueSpace;
    int SamplesQueued;
};
constexpr std::uint32_t kInitRequestVersion = 0x04, kInitInvisible = 0x10, kInitFocusAware = 0x40;
constexpr int kLTouch = 0x01, kRTouch = 0x02;

using Initialize_t = ovrResult(__cdecl*)(ovrInitParams const*);
using Shutdown_t = void(__cdecl*)();
using GetLastErrorInfo_t = void(__cdecl*)(ovrErrorInfo*);
using Create_t = ovrResult(__cdecl*)(ovrSession*, ovrGraphicsLuid*);
using Destroy_t = void(__cdecl*)(ovrSession);
using GetSessionStatus_t = ovrResult(__cdecl*)(ovrSession, ovrSessionStatus*);
using GetConnectedControllerTypes_t = unsigned int(__cdecl*)(ovrSession);
using GetTouchHapticsDesc_t = ovrTouchHapticsDesc(__cdecl*)(ovrSession, int);
using SetControllerVibration_t = ovrResult(__cdecl*)(ovrSession, int, float, float);
using SubmitControllerVibration_t = ovrResult(__cdecl*)(ovrSession, int, ovrHapticsBuffer const*);
using GetControllerVibrationState_t = ovrResult(__cdecl*)(ovrSession, int, ovrHapticsPlaybackState*);

HMODULE gDll = nullptr;
GetLastErrorInfo_t gLastError = nullptr;

template <typename T>
T Find(char const* name) {
    FARPROC const p = GetProcAddress(gDll, name);
    std::printf("  %-34s %s\n", name, p != nullptr ? "exported" : "NOT exported");
    return reinterpret_cast<T>(p);
}

std::string LastError() {
    if (gLastError == nullptr) return "(no ovr_GetLastErrorInfo)";
    ovrErrorInfo info{};
    gLastError(&info);
    return std::to_string(info.Result) + " " + info.ErrorString;
}

std::wstring StreamerPath() {
    wchar_t buffer[MAX_PATH]{};
    DWORD size = sizeof(buffer);
    if (RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Virtual Desktop, Inc.\\Virtual Desktop Streamer", L"Path", RRF_RT_REG_SZ, nullptr,
            buffer, &size) != ERROR_SUCCESS) {
        return {};
    }
    std::wstring path = buffer;
    if (!path.empty() && path.back() != L'\\') path += L'\\';
    return path;
}

void Narrate(char const* text) {
    std::printf("\n>>> %s\n", text);
    std::fflush(stdout);
}

}  // namespace

int main(int argc, char** argv) {
    bool const feel = argc > 1 && std::string(argv[1]) == "feel";
    std::wstring const dir = StreamerPath();
    if (dir.empty()) {
        std::printf("Virtual Desktop Streamer's install path isn't in the registry\n");
        return 1;
    }
    std::wstring const dll = dir + L"VirtualDesktop.LibOVRRT64_1.dll";
    std::printf("loading %ls\n", dll.c_str());
    gDll = LoadLibraryExW(dll.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
    if (gDll == nullptr) {
        std::printf("LoadLibrary failed: %lu\n", GetLastError());
        return 1;
    }
    std::printf("exports:\n");
    auto const initialize = Find<Initialize_t>("ovr_Initialize");
    auto const shutdown = Find<Shutdown_t>("ovr_Shutdown");
    gLastError = Find<GetLastErrorInfo_t>("ovr_GetLastErrorInfo");
    auto const create = Find<Create_t>("ovr_Create");
    auto const destroy = Find<Destroy_t>("ovr_Destroy");
    auto const sessionStatus = Find<GetSessionStatus_t>("ovr_GetSessionStatus");
    auto const controllers = Find<GetConnectedControllerTypes_t>("ovr_GetConnectedControllerTypes");
    auto const hapticsDesc = Find<GetTouchHapticsDesc_t>("ovr_GetTouchHapticsDesc");
    auto const setVibration = Find<SetControllerVibration_t>("ovr_SetControllerVibration");
    auto const submitVibration = Find<SubmitControllerVibration_t>("ovr_SubmitControllerVibration");
    auto const vibrationState = Find<GetControllerVibrationState_t>("ovr_GetControllerVibrationState");
    if (initialize == nullptr || create == nullptr) {
        return 1;
    }

    ovrResult r = -1;
    for (std::uint32_t minor : {0u, 55u, 64u, 43u, 25u}) {
        ovrInitParams params{};
        params.Flags = (feel ? kInitFocusAware : kInitInvisible) | (minor != 0 ? kInitRequestVersion : 0u);
        params.RequestedMinorVersion = minor;
        r = initialize(&params);
        std::printf("ovr_Initialize(flags 0x%X, minor %u) = %d%s\n", params.Flags, minor, r, r < 0 ? (" " + LastError()).c_str() : "");
        if (r >= 0) break;
    }
    if (r < 0) {
        return 1;
    }
    ovrSession session = nullptr;
    ovrGraphicsLuid luid{};
    r = create(&session, &luid);
    std::printf("ovr_Create = %d%s\n", r, r < 0 ? (" " + LastError()).c_str() : "");
    if (r < 0 || session == nullptr) {
        if (shutdown) shutdown();
        return 1;
    }
    if (sessionStatus != nullptr) {
        ovrSessionStatus s{};
        r = sessionStatus(session, &s);
        std::printf("session status = %d: visible %d, hmd present %d, mounted %d, input focus %d\n", r, s.IsVisible, s.HmdPresent,
            s.HmdMounted, s.HasInputFocus);
    }
    if (controllers != nullptr) {
        std::printf("connected controller types 0x%X (LTouch 0x1, RTouch 0x2)\n", controllers(session));
    }
    ovrTouchHapticsDesc desc{};
    if (hapticsDesc != nullptr) {
        for (int side : {kLTouch, kRTouch}) {
            ovrTouchHapticsDesc const d = hapticsDesc(session, side);
            std::printf("ovr_GetTouchHapticsDesc(%s): SampleRateHz %d, SampleSizeInBytes %d, QueueMinSizeToAvoidStarvation %d, "
                        "SubmitMinSamples %d, SubmitMaxSamples %d, SubmitOptimalSamples %d\n",
                side == kLTouch ? "LTouch" : "RTouch", d.SampleRateHz, d.SampleSizeInBytes, d.QueueMinSizeToAvoidStarvation,
                d.SubmitMinSamples, d.SubmitMaxSamples, d.SubmitOptimalSamples);
            if (side == kLTouch) desc = d;
        }
    }
    if (vibrationState != nullptr) {
        ovrHapticsPlaybackState st{};
        r = vibrationState(session, kLTouch, &st);
        std::printf("ovr_GetControllerVibrationState(LTouch) = %d: RemainingQueueSpace %d, SamplesQueued %d%s\n", r,
            st.RemainingQueueSpace, st.SamplesQueued, r < 0 ? (" " + LastError()).c_str() : "");
    }

    if (feel && setVibration != nullptr) {
        // Basic vibration, as VDXR sends it (frequency in Hz) and as LibOVR documents it (0.5 / 1.0): 0.8 s each, 1.2 s apart.
        struct Step {
            char const* what;
            float frequency;
            float amplitude;
        };
        Step const steps[] = {{"1: basic, frequency 1.0 (LibOVR's high), full strength", 1.0f, 1.0f},
            {"2: basic, frequency 0.5 (LibOVR's low), full strength", 0.5f, 1.0f},
            {"3: basic, 60 Hz as VDXR would send it, full strength", 60.0f, 1.0f},
            {"4: basic, 320 Hz as VDXR would send it, full strength", 320.0f, 1.0f},
            {"5: basic, 160 Hz, HALF strength", 160.0f, 0.5f}};
        Sleep(1500);
        for (Step const& step : steps) {
            Narrate(step.what);
            for (int i = 0; i < 16; ++i) {  // re-asserted every 50 ms, as VDXR does each frame
                r = setVibration(session, kLTouch, step.frequency, step.amplitude);
                if (i == 0) std::printf("    ovr_SetControllerVibration = %d%s\n", r, r < 0 ? (" " + LastError()).c_str() : "");
                Sleep(50);
            }
            setVibration(session, kLTouch, 0.0f, 0.0f);
            Sleep(1200);
        }
        if (submitVibration != nullptr && desc.SampleRateHz > 0 && desc.SampleSizeInBytes == 1) {
            // Buffered: three short taps then a 0.5 s swell, as amplitude bytes at the runtime's rate.
            Narrate("6: BUFFERED pattern: three short taps (40 ms, 80 ms apart), a pause, then a half-second swell");
            int const rate = desc.SampleRateHz;
            std::vector<std::uint8_t> samples;
            auto add = [&](double seconds, double from, double to) {
                int const n = static_cast<int>(seconds * rate);
                for (int i = 0; i < n; ++i) {
                    double const k = n > 1 ? static_cast<double>(i) / (n - 1) : 0.0;
                    samples.push_back(static_cast<std::uint8_t>(255.0 * (from + (to - from) * k)));
                }
            };
            for (int tap = 0; tap < 3; ++tap) {
                add(0.04, 1.0, 1.0);
                add(0.08, 0.0, 0.0);
            }
            add(0.3, 0.0, 0.0);
            add(0.5, 0.1, 1.0);
            add(0.05, 0.0, 0.0);
            std::size_t sent = 0;
            int const chunk = desc.SubmitOptimalSamples > 0 ? desc.SubmitOptimalSamples : 20;
            int const maxChunk = desc.SubmitMaxSamples > 0 ? desc.SubmitMaxSamples : 256;
            while (sent < samples.size()) {
                ovrHapticsPlaybackState st{};
                if (vibrationState != nullptr) vibrationState(session, kLTouch, &st);
                if (vibrationState == nullptr || st.SamplesQueued < desc.QueueMinSizeToAvoidStarvation + chunk) {
                    int const n = static_cast<int>(std::min<std::size_t>(samples.size() - sent, static_cast<std::size_t>(
                        std::max(1, std::min(st.RemainingQueueSpace > 0 ? st.RemainingQueueSpace : maxChunk, maxChunk)))));
                    ovrHapticsBuffer buffer{samples.data() + sent, n, 0};
                    r = submitVibration(session, kLTouch, &buffer);
                    if (sent == 0) {
                        std::printf("    ovr_SubmitControllerVibration(%d samples) = %d%s (queue: %d queued, %d free)\n", n, r,
                            r < 0 ? (" " + LastError()).c_str() : "", st.SamplesQueued, st.RemainingQueueSpace);
                    }
                    if (r < 0) break;
                    sent += static_cast<std::size_t>(n);
                }
                Sleep(5);
            }
            Sleep(1500);
        } else {
            Narrate("6: no buffered pattern (the runtime reports no buffered haptics)");
        }
        Narrate("done");
    }

    if (destroy) destroy(session);
    if (shutdown) shutdown();
    return 0;
}
