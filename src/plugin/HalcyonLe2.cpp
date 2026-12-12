// SPDX-License-Identifier: MIT
#include "plugin/HalcyonLe2.hpp"

#include "core/Ini.hpp"
#include "core/Log.hpp"
#include "core/Window.hpp"
#include "engine/SettingsFile.hpp"
#include "engine/SkycabInstalled.hpp"
#include "halcyon/le2/calcview_hook.h"
#include "halcyon/le2/d3d_capture.h"
#include "halcyon/le2/dxgi_proxy.h"
#include "halcyon/le2/engine_probe.h"
#include "halcyon/le2/logger.h"
#include "halcyon/le2/mevr_bridge.h"
#include "plugin/CrashBreadcrumbs.hpp"
#include "plugin/FloorLock.hpp"
#include "plugin/TestLoop.hpp"
#include "plugin/Voice.hpp"
#include "plugin/VoiceModel.hpp"

#include <MinHook.h>

#include <Windows.h>

#include <algorithm>
#include <cwctype>
#include <filesystem>
#include <string>

// [Hands] constantEye (plugin/HalcyonSequelBridge.cpp; its header brings the OpenXR SDK's names, which Halcyon's
// mevr_bridge.h defines too).
namespace mevr::host::sequel_bridge {
void RefreshConstantEye() noexcept;
}

namespace mevr::host::halcyon_le2 {
namespace {

bool gDesktopCameraOnly = false;

// ---- [Debug] openxrRuntime ------------------------------------------------------------------------------------------


// [Debug] openxrRuntime = <runtime manifest .json>: the statically linked loader takes XR_RUNTIME_JSON over the machine's
// active runtime (HKLM, admin to change), as the LE1 host does (plugin/HalcyonBridge). The fake headset's SteamVR null
// driver needs SteamVR's manifest while the active runtime may be another's; tools/fake-headset.ps1 sets the key.
void PinRuntime() {
    std::filesystem::path const settings = engine::SettingsFile();
    wchar_t manifest[1024] = {};
    if (!settings.empty() &&
        mevr::vr::settings_file::String(L"Debug", L"openxrRuntime", L"", manifest, 1024, settings.c_str()) > 0 && manifest[0] != 0) {
        if (GetFileAttributesW(manifest) != INVALID_FILE_ATTRIBUTES) {
            SetEnvironmentVariableW(L"XR_RUNTIME_JSON", manifest);
            log::Info("openxr runtime: this process uses the manifest [Debug] openxrRuntime names: {}",
                ini::Utf8(std::filesystem::path(manifest)));
        } else {
            log::Warn("openxr runtime: [Debug] openxrRuntime names a file that isn't there, the active runtime stays: {}",
                ini::Utf8(std::filesystem::path(manifest)));
        }
    }
}

} // namespace

void Attach() {
    HMODULE self = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
        reinterpret_cast<LPCWSTR>(&Attach), &self);
    PinRuntime();  // before its device hook asks which runtime this is (the SteamVR device-flag fix)
    const auto settings = engine::SettingsFile();
    const bool skycarFirstPerson = !settings.empty() &&
        mevr::vr::settings_file::Int(L"Experimental", L"SkycarFirstPerson", engine::SkycabInstalled() ? 1 : 0, settings.c_str()) == 1;
    ME2VR::EngineProbe::SetSkycarFirstPersonEnabled(skycarFirstPerson);
    if (skycarFirstPerson) log::Info("LE2 Skycar: experimental driver-seat camera enabled");

    ME2VR::Log::Line("=====================================================");
    ME2VR::Log::Line("ME2VR (Halcyon) inside ME VR Attempt's LE2MEVR.asi");
    ME2VR::Log::Line(std::string("[BUILDSTAMP] compiled ") + __DATE__ + " " + __TIME__);
    ME2VR::Log::Line("=====================================================");

    MH_STATUS const status = MH_Initialize();
    if (status != MH_OK && status != MH_ERROR_ALREADY_INITIALIZED) {
        log::Error("halcyon le2: MinHook failed to initialise ({}); VR renderer off", static_cast<int>(status));
        return;
    }
    gDesktopCameraOnly = !settings.empty() &&
        mevr::vr::settings_file::Int(L"Debug", L"desktopPortraitOnly", 0, settings.c_str()) == 1;
    if (gDesktopCameraOnly) {
        ME2VR::CalcViewHook::SetVrEnabled(false);
        ME2VR::D3DCapture::InstallDisplayQueryHooks(true);
        log::Info("halcyon le2: desktop portrait camera only, leaving DXGI to the game");
        return;
    }
    // Upstream runs this in DllMain, before the engine reads GamerSettings.ini; our attach is later, so its render
    // resolution and depth of field may only apply from the next launch (as for LE1: plugin/Halcyon).
    ME2VR::D3DCapture::ArmResolutionSpoof();
    ME2VR::D3DCapture::InstallDisplayQueryHooks();
    // Not upstream's InstallBreakpointProbes (diagnostic, disabled at this pin anyway) nor its finders' probes.
    if (!ME2VR::Dxgi::EnsureLoaded()) {
        log::Error("halcyon le2: the system dxgi.dll didn't load; VR renderer off");
        return;
    }
    voice::Init();
    voice_model::Init();
    ME2VR::Dxgi::InstallRealFactoryHooks();
    log::Info("halcyon le2: renderer attached (its log: MELE2VR_Log.txt; its settings: MELE2VR.ini next to MassEffect2.exe)");
}

void AfterTick(float deltaSeconds) {
    if (gDesktopCameraOnly) {
        ME2VR::CalcViewHook::Tick();
        testloop::Tick(deltaSeconds);
        return;
    }
    testloop::Tick(deltaSeconds);  // snapshot / recording keys and request files, as LE1's halcyon::Tick
    // [Body] floorLock, once a second (as LE1's halcyon::RefreshCameraSettings).
    static bool hammerhead = false;
    static int opticMode = 1;
    static ULONGLONG nextReadMs = 0;
    if (ULONGLONG const now = GetTickCount64(); now >= nextReadMs) {
        nextReadMs = now + 1000;
        const auto settings = engine::SettingsFile();
        if (!settings.empty()) {
            // The game's chase camera unless the player picks the cockpit (the owner, 2026-11-28: vehicles but the Mako default
            // to third-person driving; plugin/MainMenuSettings' hh_cockpit row).
            hammerhead = mevr::vr::settings_file::Int(L"Experimental", L"HammerheadFirstPerson", 0, settings.c_str()) == 1;
            opticMode = std::clamp(static_cast<int>(mevr::vr::settings_file::Int(L"Experimental", L"HammerheadOpticMode", 1, settings.c_str())), 0, 2);
            auto const file = mevr::vr::settings_file::Load(settings).file;
            ME2VR::EngineProbe::SetHammerheadEyeTrim(static_cast<float>(std::clamp(
                ini::GetNumber(file, "Hammerhead", "eyeTrimM").value_or(0.0), -.50, .50)));
        }
        floor_lock::RefreshSettings();
        sequel_bridge::RefreshConstantEye();  // [Hands] constantEye and crouchDrop, as LE1's RefreshCameraSettings
    }
    ME2VR::EngineProbe::UpdateHammerheadCockpit(hammerhead, opticMode);
}

} // namespace mevr::host::halcyon_le2
