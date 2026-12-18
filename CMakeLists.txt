# SPDX-License-Identifier: MIT
cmake_minimum_required(VERSION 3.27)
# The one version number (docs/release-checklist.md section 5). Change it here only: the generated header below carries
# it into the C++ and .rc files, tools/package-release.ps1 reads it from this line and refuses binaries that disagree,
# and the release is tagged v<version>.
project(MEVR VERSION 0.5.6 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if (NOT MSVC)
    message(FATAL_ERROR "MEVR builds with MSVC only (LExSDKv2 requires it).")
endif ()

# Generated headers (#include "mevr/..."): Version.hpp here, at configure time; BuildInfo.hpp (the commit) at build
# time by the mevr-build-info target below.
set(MEVR_GENERATED_DIR ${CMAKE_BINARY_DIR}/generated)
if (NOT PROJECT_VERSION MATCHES "^[0-9]+\\.[0-9]+\\.[0-9]+$")
    message(FATAL_ERROR "project(MEVR VERSION ${PROJECT_VERSION}): use three numbers, major.minor.patch")
endif ()
configure_file(tools/cmake/Version.hpp.in ${MEVR_GENERATED_DIR}/mevr/Version.hpp @ONLY)
# The binaries players get name their PDB without the build folder (their debug directory reads "LE1MEVR.pdb", not
# the absolute path); tools/package-release.ps1 keeps the PDBs in a symbols zip of their own, next to the release.
# The PDB's file name by generator expression: the linker's own %_PDB% token doesn't survive CMake's escaping for
# MSBuild (it arrived as %%%%_PDB%%%%, and the binaries named "%%%LE1MEVR.pdb%%%").
function(mevr_pdb_name_only target)
    target_link_options(${target} PRIVATE "/PDBALTPATH:$<TARGET_PDB_FILE_NAME:${target}>")
endfunction()

# Every source compiles in parallel, inside each project too (lane BLD, 2026-11-17). Without this, MSBuild hands all of a
# project's sources to one cl.exe, which compiles them one after the other: a cold build-trilogy spent 10 minutes with 3-6
# of 24 cores busy while the three mods' 190 files went through one at a time. MSBuild's multi-tool task gives every
# source its own cl.exe, at most one per logical processor in each project it compiles (CL_MPCount lowers that). The
# compiler gets the same options for each file (the task adds /FS, so the processes share a project's PDB, and drops /MP),
# so the objects are the same. Set before any target is defined, so the external projects (LExSDKv2, RmlUi...) get it too.
# EnforceProcessCountAcrossBuilds is left off (2026-11-19): it made every cl.exe on the machine take a slot from one named
# semaphore, and a build killed mid-compile never gave its slots back, so every later build hung with no cl.exe running
# (docs/knowledge/gotchas/msbuild-cross-build-semaphore.md: six builds hung for 14 hours).
if (CMAKE_GENERATOR MATCHES "^Visual Studio")
    list(APPEND CMAKE_VS_GLOBALS "UseMultiToolTask=true")
endif ()

# One source tree, one ASI per game (docs/trilogy-design.md). LE1 first.
option(MEVR_BUILD_LE1 "Build LE1MEVR.asi" ON)
option(MEVR_BUILD_LE2 "Build LE2MEVR.asi" OFF)
option(MEVR_BUILD_LE3 "Build LE3MEVR.asi" OFF)
add_executable(mevr-nr-transport EXCLUDE_FROM_ALL tools/nr-probe/Transport.cpp)
target_compile_definitions(mevr-nr-transport PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
target_link_libraries(mevr-nr-transport PRIVATE d3d11 d3d12 dxgi)
set(MEVR_NGX_SDK "" CACHE PATH "Local NVIDIA DLSS SDK checkout for the experimental D3D11 SR path")
set(MEVR_CHEEKY_SOURCE "" CACHE PATH "Optional CheekyFoveatedDLSS v0.7.0 checkout for fixed foveation")
set(MEVR_NR_SDK "" CACHE PATH "Optional local NVIDIA Remix DLSS-NR headers for offline D3D12 eye replay")
if (MEVR_NGX_SDK)
    if (MEVR_NR_SDK)
        add_executable(mevr-nr-eye EXCLUDE_FROM_ALL tools/nr-probe/Replay.cpp)
        target_compile_definitions(mevr-nr-eye PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
        target_include_directories(mevr-nr-eye PRIVATE "${MEVR_NGX_SDK}/include" "${MEVR_NR_SDK}/include")
        target_link_libraries(mevr-nr-eye PRIVATE dxgi d3d12
            "${MEVR_NGX_SDK}/lib/Windows_x86_64/x64/nvsdk_ngx_d$<$<CONFIG:Debug>:_dbg>.lib")
    endif ()
    add_executable(mevr-nr-requirements EXCLUDE_FROM_ALL tools/nr-probe/Requirements.cpp)
    target_include_directories(mevr-nr-requirements PRIVATE "${MEVR_NGX_SDK}/include")
    target_link_libraries(mevr-nr-requirements PRIVATE dxgi
        "${MEVR_NGX_SDK}/lib/Windows_x86_64/x64/nvsdk_ngx_d$<$<CONFIG:Debug>:_dbg>.lib")
    add_library(mevr-ngx STATIC src/core/d3d11/StereoDlss.cpp)
    target_include_directories(mevr-ngx PUBLIC src PRIVATE "${MEVR_NGX_SDK}/include")
    target_compile_definitions(mevr-ngx PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
    target_link_libraries(mevr-ngx PRIVATE d3d11 d3dcompiler
        "${MEVR_NGX_SDK}/lib/Windows_x86_64/x64/nvsdk_ngx_d$<$<CONFIG:Debug>:_dbg>.lib")
    if (MEVR_CHEEKY_SOURCE)
        target_sources(mevr-ngx PRIVATE "${MEVR_CHEEKY_SOURCE}/src/foveation.cpp")
        target_include_directories(mevr-ngx PRIVATE "${MEVR_CHEEKY_SOURCE}/src")
        target_compile_definitions(mevr-ngx PRIVATE MEVR_WITH_CHEEKY)
    endif ()
    add_executable(mevr-ngx-probe tools/ngx-probe/Main.cpp)
    target_link_libraries(mevr-ngx-probe PRIVATE mevr-ngx d3d11)
    # The DLSS plugin (since 0.5.5): MEVR-DLSS.dll, its own release dlss-<N> (tools/package-dlss.ps1, .github/workflows/dlss.yml).
    # Every game's host loads it from ASI\ngx\ (plugin/DlssLoader.cpp) through core/d3d11/DlssPluginApi.h; the hosts themselves
    # never link NVIDIA's SDK. With CheekyFoveatedDLSS in (GPL-3.0) the plugin is GPL-3.0 as a whole (NOTICE.md).
    set(MEVR_DLSS_RELEASE "dlss (local build)" CACHE STRING "The DLSS plugin's release tag, shown in the mod's log")
    add_library(MEVR-DLSS SHARED src/core/d3d11/DlssPlugin.cpp src/core/d3d11/DlssPluginApi.h)
    target_include_directories(MEVR-DLSS PRIVATE src)
    target_compile_definitions(MEVR-DLSS PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN
        "MEVR_DLSS_PLUGIN_VERSION=\"${MEVR_DLSS_RELEASE} (${PROJECT_VERSION})\"")
    target_link_libraries(MEVR-DLSS PRIVATE mevr-ngx d3d11)
    target_compile_options(MEVR-DLSS PRIVATE /W4 /WX /permissive- /utf-8 /Zi)
    target_link_options(MEVR-DLSS PRIVATE /DEBUG)  # its PDB goes in the DLSS release's symbols (tools/package-dlss.ps1)
    mevr_pdb_name_only(MEVR-DLSS)
endif ()
# Development: a small stable host ASI plus <GAME>MEVR_mod.dll, which the host reloads whenever
# it changes, so the game can keep running between builds. Release: one self-contained ASI.
option(MEVR_HOT_RELOAD "Build the mod as a separate hot-reloadable DLL" ON)
option(MEVR_LE2_DIAGNOSTIC "LE2 only: diagnostic host without renderer, bounded input requires explicit owned request" OFF)
if (MEVR_LE2_DIAGNOSTIC AND (NOT MEVR_BUILD_LE2 OR MEVR_BUILD_LE1 OR MEVR_BUILD_LE3))
    message(FATAL_ERROR "MEVR_LE2_DIAGNOSTIC requires LE2 ON and LE1/LE3 OFF in an isolated build")
endif ()
if (MEVR_LE2_DIAGNOSTIC AND MEVR_HOT_RELOAD)
    message(FATAL_ERROR "LE2 control producer requires a monolithic diagnostic host (MEVR_HOT_RELOAD=OFF)")
endif ()
# LExSDKv2 has no licence, so a players' build has none of it, on any game (research/34 stage 6 for LE1; T04,
# docs/trilogy-plan.md, for LE2 and LE3): the mod runs on our own reflection layer, and only development builds keep
# LExSDKv2 for the cross-check (engine/ReflectCheck). Off by default in a release (monolithic) build.
option(MEVR_LE1_LESDK "LE1: link LExSDKv2 for the reflection cross-check (development builds)" ${MEVR_HOT_RELOAD})
option(MEVR_LE2_LESDK "LE2: link LExSDKv2 for the reflection cross-check (development builds)" ${MEVR_HOT_RELOAD})
option(MEVR_LE3_LESDK "LE3: link LExSDKv2 for the reflection cross-check (development builds)" ${MEVR_HOT_RELOAD})
# The LE2 diagnostic host's observers read the engine through LExSDKv2's own headers (engine/Le2DiagnosticObservation,
# engine/Legacy): a monolithic development build that is never packaged, so it links the SDK whatever the option says.
set(MEVR_LE2_LINKS_LESDK ${MEVR_LE2_LESDK})
if (MEVR_LE2_DIAGNOSTIC AND NOT MEVR_LE2_LESDK)
    message(STATUS "MEVR_LE2_DIAGNOSTIC: the diagnostic host links LExSDKv2 (MEVR_LE2_LESDK is taken as ON; not a players' build)")
    set(MEVR_LE2_LINKS_LESDK ON)
endif ()
set(MEVR_LE1_LINKS_LESDK ${MEVR_LE1_LESDK})
set(MEVR_LE3_LINKS_LESDK ${MEVR_LE3_LESDK})

# The third-party libraries (tools/cmake/ThirdParty.cmake: their settings, and the prebuilt cache a fresh worktree takes
# them from, MEVR_THIRDPARTY_CACHE): LExSDKv2 for the games that link it, only when something does (a release build of
# any game configures and builds without the unlicensed submodule checked out: docs/release-checklist.md section 1;
# research/34 stage 6; T04); the OpenXR loader; with the main menu, FreeType and RmlUi.
option(MEVR_MAIN_MENU "Build our VR main menu (RmlUi) into the LE1 and LE2 hosts" ON)
set(MEVR_LESDK_GAMES "")
foreach (game LE1 LE2 LE3)
    if (MEVR_BUILD_${game} AND MEVR_${game}_LINKS_LESDK)
        list(APPEND MEVR_LESDK_GAMES ${game})
    endif ()
endforeach ()
include(tools/cmake/ThirdParty.cmake)
mevr_third_party("${MEVR_LESDK_GAMES}" ${MEVR_MAIN_MENU})
# The loader's test ASI is built against LExSDKv2's own SPI header (an outside plugin's view), when the submodule is there.
set(MEVR_HAVE_LESDK_SPI OFF)
if (EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/external/LExSDKv2/External")
    set(MEVR_HAVE_LESDK_SPI ON)
endif ()

if (MEVR_MAIN_MENU)
    # RmlUi's own Direct3D 11 renderer (Backends, MIT), wrapped by src/plugin/menu/MenuRenderer for the game's device.
    add_library(rmlui-d3d11 STATIC external/RmlUi/Backends/RmlUi_Renderer_DX11.cpp)
    target_include_directories(rmlui-d3d11 PUBLIC external/RmlUi/Backends)
    target_compile_definitions(rmlui-d3d11 PUBLIC NUM_MSAA_SAMPLES=4 PRIVATE NOMINMAX)
    target_link_libraries(rmlui-d3d11 PUBLIC rmlui_core d3d11 d3dcompiler)
    target_compile_options(rmlui-d3d11 PRIVATE /W3 /utf-8)

    # Our side of the menu, game-independent (no Halcyon, no OpenXR): the renderer wrapper, RmlUi setup and
    # decorators, the data model, the frosted backdrop's passes, the colour preview strip. Linked by the LE1 host
    # and tools/menu-preview.
    add_library(mevr-menu STATIC
        src/core/Ini.cpp
        src/core/vr/Colour.cpp
        src/core/vr/ColourStrip.cpp
        src/core/vr/MenuSettings.cpp
        src/core/vr/PerformanceModes.cpp
        src/plugin/menu/MenuBackdrop.cpp
        src/plugin/menu/MenuBackdrop.hpp
        src/plugin/menu/MenuDecorators.cpp
        src/plugin/menu/MenuDecorators.hpp
        src/plugin/menu/MenuModel.cpp
        src/plugin/menu/MenuModel.hpp
        src/plugin/menu/MenuRenderer.cpp
        src/plugin/menu/MenuRenderer.hpp
        src/plugin/menu/MenuStrip.cpp
        src/plugin/menu/MenuStrip.hpp
        src/plugin/menu/MenuUi.cpp
        src/plugin/menu/MenuUi.hpp
        src/plugin/menu/StateGuard.hpp
    )
    target_include_directories(mevr-menu PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_link_libraries(mevr-menu PUBLIC rmlui-d3d11 rmlui_core d3d11 d3dcompiler)
    target_compile_definitions(mevr-menu PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
    target_compile_options(mevr-menu PRIVATE /W4 /WX /permissive- /utf-8 /Zc:__cplusplus /Zi)
endif ()

# The build's commit (tools/cmake/BuildInfo.cmake): ${CMAKE_BINARY_DIR}/generated/mevr/BuildInfo.hpp, checked on every
# build and rewritten only when the commit changes. The host's attach line, the menu's About, the problem report
# (install/Report) and the binaries' ProductVersion (<version>+<commit>) show it.
find_package(Git QUIET)
add_custom_target(mevr-build-info
    COMMAND ${CMAKE_COMMAND} -DSOURCE=${CMAKE_CURRENT_SOURCE_DIR} -DOUTPUT=${MEVR_GENERATED_DIR}/mevr/BuildInfo.hpp
            -DGIT_EXECUTABLE=${GIT_EXECUTABLE}
            -P ${CMAKE_CURRENT_SOURCE_DIR}/tools/cmake/BuildInfo.cmake
    BYPRODUCTS ${MEVR_GENERATED_DIR}/mevr/BuildInfo.hpp
    COMMENT "Checking the build's commit"
    VERBATIM)

# MEVR-Setup.exe (tools/setup, research/33): the end user's installer, without ME3Tweaks Mod Manager. A Win32 window in
# the in-game menu's glass style (the same RmlUi setup, renderer, decorators and stylesheet: mevr-menu, assets/menu),
# over src/install. Also renders its pages to PNGs offline (--preview) and has a command line for scripted tests.
if (MEVR_MAIN_MENU)
    add_executable(MEVR-Setup WIN32
        tools/setup/Main.cpp
        tools/setup/SetupApp.cpp
        tools/setup/SetupApp.hpp
        tools/setup/XrProbe.cpp
        tools/setup/XrProbe.hpp
        tools/setup/Setup.rc
        src/core/PngFile.cpp
    )
    # The .rc's icon (assets/icon/mevr.ico, tools/make-icon.py) is found on the include path.
    target_include_directories(MEVR-Setup PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src ${MEVR_GENERATED_DIR}
        ${CMAKE_CURRENT_SOURCE_DIR}/assets/icon)
    add_dependencies(MEVR-Setup mevr-build-info)
    target_link_libraries(MEVR-Setup PRIVATE mevr-menu mevr-install OpenXR::openxr_loader windowscodecs ole32 d3d11 dxgi dwmapi shell32)
    target_compile_definitions(MEVR-Setup PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE _CRT_SECURE_NO_WARNINGS)
    target_compile_options(MEVR-Setup PRIVATE /W4 /WX /permissive- /utf-8 /Zc:__cplusplus /Zi)
    # /DEPENDENTLOADFLAG:0x800 (LOAD_LIBRARY_SEARCH_SYSTEM32): its imports come from System32 only, never from the
    # folder it was downloaded to (DLL planting); Main.cpp's SetDefaultDllDirectories covers what it loads later.
    target_link_options(MEVR-Setup PRIVATE /ENTRY:wWinMainCRTStartup /DEBUG /DEPENDENTLOADFLAG:0x800)
    mevr_pdb_name_only(MEVR-Setup)
endif ()

# An experimental, separately launched SteamVR picker. Not shipped by the release packager.
option(MEVR_VR_LAUNCHER "Build the experimental SteamVR launcher overlay" OFF)
if (MEVR_VR_LAUNCHER AND MEVR_MAIN_MENU)
    add_executable(MEVR-VRLauncher tools/vr-launcher/Main.cpp src/core/PngFile.cpp)
    target_include_directories(MEVR-VRLauncher PRIVATE src third_party/openvr)
    target_link_libraries(MEVR-VRLauncher PRIVATE mevr-menu mevr-install windowscodecs ole32 d3d11 dxgi)
    target_compile_definitions(MEVR-VRLauncher PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
    target_compile_options(MEVR-VRLauncher PRIVATE /W4 /WX /permissive- /utf-8 /Zc:__cplusplus /Zi)
    target_link_options(MEVR-VRLauncher PRIVATE /DEBUG /DEPENDENTLOADFLAG:0x800)
    mevr_pdb_name_only(MEVR-VRLauncher)
    add_custom_command(TARGET MEVR-VRLauncher POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_SOURCE_DIR}/assets/menu" "$<TARGET_FILE_DIR:MEVR-VRLauncher>/vr-launcher/menu"
        COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_SOURCE_DIR}/third_party/fonts" "$<TARGET_FILE_DIR:MEVR-VRLauncher>/vr-launcher/fonts")
    add_executable(mevr-launcher-tests tools/vr-launcher/HandoffTests.cpp)
    target_compile_options(mevr-launcher-tests PRIVATE /W4 /WX /permissive- /utf-8)
    enable_testing()
    add_test(NAME mevr-launcher-tests COMMAND mevr-launcher-tests)
endif ()

# MinHook (BSD-2, third_party/minhook): one static library for our loader, Halcyon's renderers and the host's own direct
# MH_ calls (plugin/Halcyon*, OpenAlSoft); core/Hook has its own copy below (mevr-minhook-private).
add_library(mevr-minhook STATIC
    third_party/minhook/src/buffer.c
    third_party/minhook/src/hde/hde64.c
    third_party/minhook/src/hook.c
    third_party/minhook/src/trampoline.c
)
target_include_directories(mevr-minhook PUBLIC third_party/minhook/include)
target_compile_options(mevr-minhook PRIVATE /W3)
# core/Hook's own MinHook: the same sources with every external name renamed (src/core/MinHookPrivate.h), so the host
# has an instance apart from Halcyon's and no hook of ours goes through a loader's MinHook (LEBinkProxy's stalls).
add_library(mevr-minhook-private STATIC
    third_party/minhook/src/buffer.c
    third_party/minhook/src/hde/hde64.c
    third_party/minhook/src/hook.c
    third_party/minhook/src/trampoline.c
)
target_include_directories(mevr-minhook-private PUBLIC third_party/minhook/include PRIVATE src/core)
target_compile_options(mevr-minhook-private PRIVATE /W3 /FIMinHookPrivate.h)

# Halcyon's LE1 VR renderer (GPL-3.0, src/halcyon/le1) with its vendored MinHook (mevr-minhook) and Dear ImGui.
# It runs inside the LE1 host: OpenXR session, Present path, stereo, first person, HUD, menu.
option(MEVR_HALCYON "Use Halcyon's renderer for LE1" ON)
# A sequel's first run and A/Bs of ME1's render levers before a lever's flag is set in plugin/RenderLeversTable.hpp
# (research/sequel-render-levers.md "Enabling a lever on a sequel"). Never ON in a build that is deployed for anything else.
option(MEVR_RENDER_LEVERS_TRY "LE2/LE3 development: hook the render levers whose layouts were read, for their A/Bs" OFF)
if (MEVR_RENDER_LEVERS_TRY)
    # On the one file that reads it, so switching it rebuilds one file per host. LE1's build of the file ignores it.
    set_source_files_properties(src/plugin/RenderLevers.cpp PROPERTIES COMPILE_DEFINITIONS MEVR_RENDER_LEVERS_TRY)
endif ()
set(HALCYON_LE1_DIR ${CMAKE_CURRENT_SOURCE_DIR}/src/halcyon/le1)
add_library(halcyon-le1 STATIC
    ${HALCYON_LE1_DIR}/d3d_capture.cpp
    ${HALCYON_LE1_DIR}/dxgi_proxy.cpp
    ${HALCYON_LE1_DIR}/head_aim.cpp
    ${HALCYON_LE1_DIR}/logger.cpp
    ${HALCYON_LE1_DIR}/pchud.cpp
    ${HALCYON_LE1_DIR}/render_hook.cpp
    ${HALCYON_LE1_DIR}/vr_config.cpp
    ${HALCYON_LE1_DIR}/vr_menu.cpp
    ${HALCYON_LE1_DIR}/xr_session.cpp
    third_party/imgui/imgui.cpp
    third_party/imgui/imgui_draw.cpp
    third_party/imgui/imgui_tables.cpp
    third_party/imgui/imgui_widgets.cpp
    third_party/imgui/backends/imgui_impl_dx11.cpp
)
target_include_directories(halcyon-le1 PUBLIC
    ${HALCYON_LE1_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/src # [MEVR] game-independent cached frame ownership
    third_party/imgui
    third_party/imgui/backends
)
# Upstream's settings (MELEVRClean.vcxproj): C++17, Unicode. MEVR_ASI selects our changes.
set_target_properties(halcyon-le1 PROPERTIES CXX_STANDARD 17)
target_compile_definitions(halcyon-le1 PRIVATE WIN32 _WINDOWS UNICODE _UNICODE _CRT_SECURE_NO_WARNINGS
    MELEVR_EXPORTS MEVR_ASI)
target_compile_options(halcyon-le1 PRIVATE /W3 /utf-8 /Zi)
target_link_libraries(halcyon-le1 PUBLIC mevr-minhook d3d11 dxgi Shell32 Ole32)

# Halcyon's LE2 VR renderer (GPL-3.0, src/halcyon/le2, upstream jrush64/MassEffect2-VR 4784e90): the LE2 host's
# renderer when MEVR_HALCYON is on (not in the diagnostic host). Upstream's dllmain.cpp stays out (our ASI entry starts
# it, plugin/HalcyonLe2); dxgi_proxy.cpp is built with its proxy exports compiled out (MEVR_ASI). The same vendored
# MinHook and Dear ImGui as LE1 (byte-identical to upstream's; research/le2-renderer-integration.md). Only where an LE2
# host links it (the host's with_halcyon_le2 below): LE1-only builds don't compile it.
# The hybrid stereo's two compute shaders (research/78), baked before a sequel host builds so the renderer never compiles
# them in gameplay (about 110 ms on first use): its controller, plugin/AlternateEyeController, is in the ME2 and ME3 hosts.
if ((MEVR_BUILD_LE2 OR MEVR_BUILD_LE3) AND MEVR_HALCYON)
    add_executable(mevr-bake-afw-shaders tools/bake-afw-shaders.cpp)
    target_compile_features(mevr-bake-afw-shaders PRIVATE cxx_std_20)
    target_include_directories(mevr-bake-afw-shaders PRIVATE src)
    target_compile_definitions(mevr-bake-afw-shaders PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
    target_link_libraries(mevr-bake-afw-shaders PRIVATE d3dcompiler)
    set(afw_shader_dir "${CMAKE_CURRENT_BINARY_DIR}/generated/afw/$<CONFIG>")
    add_custom_command(
        OUTPUT "${afw_shader_dir}/AfwShaderBytes.hpp"
        COMMAND mevr-bake-afw-shaders "${afw_shader_dir}/AfwShaderBytes.hpp"
        DEPENDS mevr-bake-afw-shaders "${CMAKE_CURRENT_SOURCE_DIR}/src/core/d3d11/AlternateEyeWarp.hpp"
        VERBATIM)
    add_custom_target(mevr-afw-shaders DEPENDS "${afw_shader_dir}/AfwShaderBytes.hpp")
endif ()

if (MEVR_BUILD_LE2 AND MEVR_HALCYON AND NOT MEVR_LE2_DIAGNOSTIC)
set(HALCYON_LE2_DIR ${CMAKE_CURRENT_SOURCE_DIR}/src/halcyon/le2)
add_library(halcyon-le2 STATIC
    ${HALCYON_LE2_DIR}/allocviewstate_finder.cpp
    ${HALCYON_LE2_DIR}/calcview_finder.cpp
    ${HALCYON_LE2_DIR}/calcview_hook.cpp
    ${HALCYON_LE2_DIR}/convo_fp.cpp
    ${HALCYON_LE2_DIR}/d3d_capture.cpp
    ${HALCYON_LE2_DIR}/dxgi_proxy.cpp
    ${HALCYON_LE2_DIR}/engine_probe.cpp
    ${HALCYON_LE2_DIR}/logger.cpp
    ${HALCYON_LE2_DIR}/me2_menu.cpp
    ${HALCYON_LE2_DIR}/me2_xr.cpp
    ${HALCYON_LE2_DIR}/pchud.cpp
    third_party/imgui/imgui.cpp
    third_party/imgui/imgui_draw.cpp
    third_party/imgui/imgui_tables.cpp
    third_party/imgui/imgui_widgets.cpp
    third_party/imgui/backends/imgui_impl_dx11.cpp
)
target_include_directories(halcyon-le2 PUBLIC
    ${HALCYON_LE2_DIR}
    third_party/imgui
    third_party/imgui/backends
)
target_include_directories(halcyon-le2 PRIVATE src third_party/minhook/src/hde)  # MEVR seams and the finders' disassembler
set_property(SOURCE ${HALCYON_LE2_DIR}/me2_xr.cpp APPEND PROPERTY COMPILE_OPTIONS /std:c++20)  # shared depth capture types
# Upstream's settings (MELE2VR.vcxproj): C++17, Unicode, its defines. MEVR_ASI selects our changes.
set_target_properties(halcyon-le2 PROPERTIES CXX_STANDARD 17)
target_compile_definitions(halcyon-le2 PRIVATE WIN32 _WINDOWS UNICODE _UNICODE _CRT_SECURE_NO_WARNINGS
    ME2VR_M0_PASSIVE_DXGI_PROBE MEVR_ASI)
target_compile_options(halcyon-le2 PRIVATE /W3 /utf-8 /Zi)
target_link_libraries(halcyon-le2 PUBLIC mevr-minhook d3d11 dxgi dxguid Shell32 Ole32)
endif ()

if (MEVR_BUILD_LE3 AND MEVR_HALCYON)
    # Pinned original ME3 renderer. Its historical filenames/namespace still say ME2; no LE2 engine hooks are linked.
    set(HALCYON_LE3_DIR ${CMAKE_CURRENT_SOURCE_DIR}/src/halcyon/le3)
    add_library(halcyon-le3 STATIC
        ${HALCYON_LE3_DIR}/allocviewstate_finder.cpp
        ${HALCYON_LE3_DIR}/calcview_finder.cpp
        ${HALCYON_LE3_DIR}/calcview_hook.cpp
        ${HALCYON_LE3_DIR}/convo_fp.cpp
        ${HALCYON_LE3_DIR}/d3d_capture.cpp
        ${HALCYON_LE3_DIR}/dxgi_proxy.cpp
        ${HALCYON_LE3_DIR}/engine_probe.cpp
        ${HALCYON_LE3_DIR}/hud_probe.cpp
        ${HALCYON_LE3_DIR}/logger.cpp
        ${HALCYON_LE3_DIR}/me2_menu.cpp
        ${HALCYON_LE3_DIR}/me2_xr.cpp
        third_party/imgui/imgui.cpp third_party/imgui/imgui_draw.cpp
        third_party/imgui/imgui_tables.cpp third_party/imgui/imgui_widgets.cpp
        third_party/imgui/backends/imgui_impl_dx11.cpp)
    target_include_directories(halcyon-le3 PUBLIC ${HALCYON_LE3_DIR} third_party/imgui third_party/imgui/backends)
    target_include_directories(halcyon-le3 PRIVATE src third_party/minhook/src/hde)  # MEVR seams (plugin/AlternateEyeExperiment)
    set_target_properties(halcyon-le3 PROPERTIES CXX_STANDARD 17)
    target_compile_definitions(halcyon-le3 PRIVATE WIN32 _WINDOWS UNICODE _UNICODE _CRT_SECURE_NO_WARNINGS
        NOMINMAX WIN32_LEAN_AND_MEAN MEVR_DISABLE_PDATA_PROBE MEVR_ASI)
    target_compile_options(halcyon-le3 PRIVATE /W3 /utf-8 /Zi)
    target_link_libraries(halcyon-le3 PUBLIC mevr-minhook d3d11 dxgi dxguid Shell32 Ole32)
endif ()

set(MEVR_CORE_SOURCES
    src/core/Exe.cpp
    src/core/Ini.cpp
    src/core/Ini.hpp
    src/core/Exe.hpp
    src/core/ExeCheck.cpp
    src/core/ExeCheck.hpp
    src/core/Hook.cpp
    src/core/Hook.hpp
    src/engine/Addresses.hpp
    src/loader/SpiAbi.hpp
    src/ue3/Pattern.cpp
    src/ue3/Pattern.hpp
    src/core/Log.cpp
    src/core/Log.hpp
    src/core/Window.cpp
    src/core/Window.hpp
    src/core/Version.cpp
    src/core/Version.hpp
)

set(MEVR_HOST_SOURCES
    src/core/Breadcrumbs.hpp
    src/core/FixedText.hpp
    src/engine/CodeDump.cpp
    src/engine/CodeDump.hpp
    src/mod/ModApi.hpp
    src/plugin/CrashBreadcrumbs.cpp
    src/plugin/CrashBreadcrumbs.hpp
    src/plugin/Entry.cpp
    src/plugin/ModLoader.cpp
    src/plugin/ModLoader.hpp
    src/plugin/PresentHook.cpp
    src/plugin/PresentHook.hpp
    src/plugin/ProcessEventHook.cpp
    src/plugin/ProcessEventHook.hpp
    src/ue3/SafeNames.cpp
    src/ue3/SafeNames.hpp
)

set(MEVR_MOD_SOURCES
    src/core/Breadcrumbs.hpp
    src/core/WriteJournal.hpp
    src/core/Hotkey.cpp
    src/core/Hotkey.hpp
    src/core/d3d11/Blit.cpp
    src/core/d3d11/Blit.hpp
    src/core/d3d11/VideoMemory.cpp   # the `video memory:` lines (research/78), as everywhere Blit.cpp is
    src/core/d3d11/VideoMemory.hpp
    src/core/ik/ArmLength.cpp
    src/core/ik/BodyScale.cpp
    src/core/ik/ArmLength.hpp
    src/core/ik/ArmPose.cpp
    src/core/ik/ArmPose.hpp
    src/core/ik/ForearmTwist.cpp
    src/core/ik/ForearmTwist.hpp
    src/core/ik/HandFrame.cpp
    src/core/ik/HandFrame.hpp
    src/core/ik/HandleHold.cpp
    src/core/ik/HandleHold.hpp
    src/core/ik/BodySlots.cpp
    src/core/ik/BodySlots.hpp
    src/core/ik/HeavyLoot.cpp
    src/core/ik/HeavyLoot.hpp
    src/core/ik/BoneNames.cpp
    src/core/ik/BoneNames.hpp
    src/core/ik/CameraHook.cpp
    src/core/ik/CameraHook.hpp
    src/core/ik/Fingers.cpp
    src/core/ik/Fingers.hpp
    src/core/ik/GoalStep.cpp
    src/core/ik/GoalStep.hpp
    src/core/ik/HandContact.cpp
    src/core/ik/HandContact.hpp
    src/core/ik/ContactShapes.cpp
    src/core/ik/ContactShapes.hpp
    src/core/ik/HandMirror.cpp
    src/core/ik/HandMirror.hpp
    src/core/ik/Clip.cpp
    src/core/ik/Locomotion.cpp
    src/core/ik/Stance.cpp
    src/core/ik/BodySpheres.cpp
    src/core/ik/BodyStandIn.cpp
    src/core/ik/BodyStandIn.hpp
    src/core/ik/ClubBoost.cpp
    src/core/ik/ClubBoost.hpp
    src/core/ik/Clip.hpp
    src/core/ik/Locomotion.hpp
    src/core/ik/Stance.hpp
    src/core/ik/HairChain.cpp
    src/core/ik/HairChain.hpp
    src/core/ik/Jiggle.cpp
    src/core/ik/Jiggle.hpp
    src/core/ik/Melee.cpp
    src/core/ik/GunKick.cpp
    src/core/ik/GunKick.hpp
    src/core/ik/Ik.cpp
    src/core/ik/Ik.hpp
    src/core/ik/Posture.cpp
    src/core/ik/Posture.hpp
    src/core/ik/BasePose.cpp
    src/core/ik/BasePose.hpp
    src/core/ik/Stepping.cpp
    src/core/ik/Stepping.hpp
    src/core/ik/PoseGraft.cpp
    src/core/ik/PoseGraft.hpp
    src/core/ik/Rigid.cpp
    src/core/ik/Rigid.hpp
    src/core/ik/SceneHands.cpp
    src/core/ik/SceneHands.hpp
    src/core/ik/SeatedBody.cpp
    src/core/ik/SeatedBody.hpp
    src/core/ik/BodyFollow.cpp
    src/core/ik/BodyFollow.hpp
    src/core/ik/TorsoPose.cpp
    src/core/ik/TorsoPose.hpp
    src/core/ik/TouchReference.cpp
    src/core/ik/TouchReference.hpp
    src/core/ik/Throwing.cpp
    src/core/ik/Throwing.hpp
    src/core/ik/TwoHand.cpp
    src/core/ik/TwoHand.hpp
    src/core/vr/Ads.cpp
    src/core/vr/Ads.hpp
    src/core/ik/Vent.cpp
    src/core/ik/Vent.hpp
    src/core/vr/ReloadGesture.cpp
    src/core/vr/ReloadGesture.hpp
    src/core/vr/AimRay.cpp
    src/core/vr/AimRay.hpp
    src/core/vr/Calibration.cpp
    src/core/vr/Calibration.hpp
    src/core/vr/Comfort.cpp
    src/core/vr/Comfort.hpp
    src/core/vr/CombatStance.cpp
    src/core/vr/FloorLock.cpp
    src/core/vr/Sprint.cpp
    src/core/vr/CombatStance.hpp
    src/core/vr/GameMenuRequest.cpp
    src/core/vr/GameMenuRequest.hpp
    src/core/vr/Controllers.cpp
    src/core/vr/Handedness.cpp
    src/core/vr/Handedness.hpp
    src/core/vr/GunHand.cpp
    src/core/vr/GunHand.hpp
    src/core/vr/Controllers.hpp
    src/core/vr/Floor.hpp
    src/core/vr/HostView.cpp
    src/core/vr/HudPieces.cpp
    src/core/vr/HudPieces.hpp
    src/core/vr/PowerWheel.cpp
    src/core/vr/BioticGestures.cpp
    src/core/vr/BioticGestures.hpp
    src/core/vr/BioticHaptics.cpp
    src/core/vr/BioticHaptics.hpp
    src/core/vr/PowerWheel.hpp
    src/core/vr/MakoControls.cpp
    src/core/vr/MakoControls.hpp
    src/core/vr/CockpitHazard.cpp
    src/core/vr/CockpitHazard.hpp
    src/core/vr/CockpitPanel.cpp
    src/core/vr/CockpitPanel.hpp
    src/core/vr/MakoGunner.cpp
    src/core/vr/MakoGunner.hpp
    src/core/vr/InteractLabel.cpp
    src/core/vr/InteractLabel.hpp
    src/core/vr/HostView.hpp
    src/core/vr/Output.cpp
    src/core/vr/Output.hpp
    src/core/vr/OverlayPlacement.cpp
    src/core/vr/OverlayPlacement.hpp
    src/core/vr/SceneCaptureScope.hpp
    src/core/vr/ScopeCapture.cpp
    src/core/vr/ScopeArt.cpp
    src/core/vr/CineScreen.cpp
    src/core/vr/GalaxyHologram.cpp
    src/core/vr/GalaxyHologram.hpp
    src/core/vr/GalaxyMap.cpp
    src/core/vr/GalaxyMap.hpp
    src/core/vr/WorldUi.cpp
    src/core/vr/WorldUi.hpp
    src/core/vr/ConversationWorld.cpp
    src/core/vr/ConversationWorld.hpp
    src/core/vr/ActedOnTable.inc
    src/core/vr/Knockdown.cpp
    src/core/vr/Knockdown.hpp
    src/core/vr/HitReaction.cpp
    src/core/vr/HitReaction.hpp
    src/core/vr/ConversationExit.cpp
    src/core/vr/ConversationExit.hpp
    src/core/vr/SceneContinuity.cpp
    src/core/vr/SceneContinuity.hpp
    src/core/vr/SceneTrailRing.cpp
    src/core/vr/SceneTrailRing.hpp
    src/core/vr/SceneIntent.cpp
    src/core/vr/SceneIntent.hpp
    src/core/vr/StageOnce.cpp
    src/core/vr/StageOnce.hpp
    src/core/vr/WalkIn.cpp
    src/core/vr/WalkIn.hpp
    src/core/vr/ArmShell.cpp
    src/core/vr/ArmShell.hpp
    src/core/vr/WalkGuard.cpp
    src/core/vr/WalkGuard.hpp
    src/core/ik/Inertial.cpp
    src/core/ik/Inertial.hpp
    src/core/vr/SceneAction.cpp
    src/core/vr/SceneAction.hpp
    src/core/vr/SceneActionTable.inc
    src/core/vr/SoundPlace.cpp
    src/core/vr/SoundPlace.hpp
    src/core/vr/OmniRail.cpp
    src/core/vr/OmniRail.hpp
    src/core/vr/Spectator.cpp
    src/core/vr/Spectator.hpp
    src/core/vr/ScopeCapture.hpp
    src/core/vr/Sights.cpp
    src/core/vr/Sights.hpp
    src/core/vr/SquadContext.cpp
    src/core/vr/SquadContext.hpp
    src/core/vr/SquadGesture.cpp
    src/core/vr/SquadGesture.hpp
    src/core/vr/SquadPlace.cpp
    src/core/vr/SquadPlace.hpp
    src/core/vr/SquadPowerWheel.cpp
    src/core/vr/SquadPowerWheel.hpp
    src/core/vr/ArmOverlay.cpp
    src/core/vr/ArmOverlay.hpp
    src/core/vr/SquadParser.cpp
    src/core/vr/SquadParser.hpp
    src/core/vr/SquadRetreat.cpp
    src/core/vr/SquadRetreat.hpp
    src/core/vr/VrCover.cpp
    src/core/vr/VrCover.hpp
    src/core/vr/ScriptedCover.cpp
    src/core/vr/ScriptedCover.hpp
    src/core/vr/CooldownSharing.hpp
    src/core/vr/BioticGod.cpp
    src/core/vr/BioticGod.hpp
    src/core/vr/SquadStanding.cpp
    src/core/vr/SquadStanding.hpp
    src/core/vr/SquadGaze.cpp
    src/core/vr/SquadGaze.hpp
    src/core/vr/SquadMenu.cpp
    src/core/vr/SquadMenu.hpp
    src/core/vr/TestRequest.cpp
    src/core/vr/TestRequest.hpp
    src/core/vr/ViewLevel.cpp
    src/core/vr/ViewLevel.hpp
    src/core/vr/ActionCamera.hpp
    src/core/vr/ViewSync.cpp
    src/core/vr/ViewSync.hpp
    src/core/xr/Input.cpp
    src/core/xr/Input.hpp
    src/core/xr/Session.cpp
    src/core/xr/Session.hpp
    src/engine/BonePose.cpp
    src/engine/BonePose.hpp
    src/engine/ClipPose.cpp
    src/engine/SeatPose.cpp
    src/engine/SeatPose.hpp
    src/game/FirewalkerCrewPose.cpp
    src/engine/ClipPose.hpp
    src/engine/HairPose.cpp
    src/engine/HairPose.hpp
    src/engine/ScenePose.cpp
    src/engine/ScenePose.hpp
    src/engine/CallFunction.cpp
    src/engine/CallFunction.hpp
    src/engine/CodeDump.cpp
    src/engine/CodeDump.hpp
    src/engine/ConversationHooks.cpp
    src/engine/ConversationHooks.hpp
    src/engine/ExitHooks.cpp
    src/engine/ExitHooks.hpp
    src/engine/BodyBounds.cpp
    src/engine/ShadowOptions.cpp
    src/engine/ShadowOptions.hpp
    src/engine/NameLookup.cpp
    src/engine/BodyBounds.hpp
    src/engine/VoicePlace.cpp
    src/engine/VoicePlace.hpp
    src/engine/CoverAcquire.cpp
    src/engine/CoverAcquire.hpp
    src/engine/SelectionGaze.cpp
    src/engine/SelectionGaze.hpp
    src/engine/KismetCoverCheck.cpp
    src/engine/KismetCoverCheck.hpp
    src/engine/Engine.cpp
    src/engine/Engine.hpp
    src/engine/GameAdapter.hpp
    src/engine/GameAdapterSdk.hpp
    src/engine/Legacy.cpp
    src/engine/Legacy.hpp
    src/engine/NativesDump.cpp
    src/engine/NativesDump.hpp
    src/engine/ProcessEvent.cpp
    src/engine/ProcessEvent.hpp
    src/engine/ReflectCheck.cpp
    src/engine/ReflectCheck.hpp
    src/engine/SceneView.cpp
    src/engine/SceneView.hpp
    src/engine/Skeleton.cpp
    src/engine/Skeleton.hpp
    src/engine/XrToUnreal.cpp
    src/engine/XrToUnreal.hpp
    src/game/ArmIk.cpp
    src/game/SkycarSeat.cpp
    src/game/SkycarShell.cpp
    src/game/HammerheadScope.cpp
    src/game/HammerheadScope.hpp
    src/core/vr/HammerheadScope.hpp
    src/game/SkycarShell.hpp
    src/game/SkycarHide.cpp
    src/game/SkycarHide.hpp
    src/game/SkycarHideTable.inc
    src/game/SkycarRestyle.cpp
    src/game/SkycarRestyle.hpp
    src/game/SkycarRestyleTable.inc
    src/game/SkycarPassenger.cpp
    src/game/SkycarPassenger.hpp
    src/game/ArmIk.hpp
    src/game/BodyFollow.cpp
    src/game/BodyFollow.hpp
    src/game/BodyBase.cpp
    src/game/BodyBase.hpp
    src/game/BodyCalibration.cpp
    src/game/BodyCalibration.hpp
    src/game/BodyProbe.cpp
    src/game/BodyProbe.hpp
    src/game/BodyScale.cpp
    src/game/BodyScale.hpp
    src/game/Comfort.cpp
    src/game/Comfort.hpp
    src/game/CameraProbe.cpp
    src/game/CameraProbe.hpp
    src/game/CombatStance.cpp
    src/game/Sprint.cpp
    src/game/PowerVfx.cpp
    src/game/PowerVfx.hpp
    src/game/BioticCharge.cpp
    src/game/BioticCharge.hpp
    src/game/PowerVfxBolt.inc
    src/game/PowerArc.cpp
    src/game/PowerArc.hpp
    src/core/vr/PowerArc.cpp
    src/core/vr/PowerArc.hpp
    src/core/vr/GunSeat.cpp
    src/core/vr/GunSeat.hpp
    src/core/vr/GunGrips.cpp
    src/core/vr/GunGrips.hpp
    src/game/QaCombo.cpp
    src/game/QaCombo.hpp
    src/core/vr/VfxDash.cpp
    src/core/vr/VfxDash.hpp
    src/core/vr/VfxBolt.cpp
    src/core/vr/VfxBolt.hpp
    src/game/CombatStance.hpp
    src/game/ConsoleRequest.cpp
    src/game/ConsoleRequest.hpp
    src/game/SystemSettings.cpp
    src/game/SystemSettings.hpp
    src/game/GamepadBridge.cpp
    src/game/GamepadBridge.hpp
    src/game/GamepadMapping.cpp
    src/game/GamepadMapping.hpp
    src/game/GameMenuRequest.cpp
    src/game/GameMenuRequest.hpp
    src/game/GameArt.cpp
    src/game/GameArt.hpp
    src/game/HoloProbe.cpp
    src/game/ArmFxProbe.cpp
    src/game/ArmFxProbe.hpp
    src/game/HoloProbe.hpp
    src/game/InventoryProbe.cpp
    src/game/InventoryProbe.hpp
    src/game/GuiCursor.cpp
    src/game/GuiCursor.hpp
    src/core/vr/GuiEvents.cpp
    src/core/vr/GuiEvents.hpp
    src/game/Voice.cpp
    src/game/Voice.hpp
    src/game/Thespian.cpp
    src/game/Thespian.hpp
    # Vaulting and climbing (research/le2-traversal.md): ME2's own move on the double A, measured and presented.
    src/game/Traversal.cpp
    src/game/Le2Traversal.cpp
    src/game/Le2Traversal.hpp
    src/game/Le3Traversal.cpp
    src/game/Le3Traversal.hpp
    src/game/OneCallWrites.hpp
    src/game/Traversal.hpp
    src/game/WorldTrace.cpp
    src/game/WorldTrace.hpp
    src/game/TraversalClimb.cpp
    src/game/TraversalClimb.hpp
    src/core/vr/Traversal.cpp
    src/core/vr/Traversal.hpp
    src/core/voice/Grammar.cpp
    src/core/voice/Grammar.hpp
    src/core/voice/ScriptMatch.cpp
    src/core/voice/ScriptMatch.hpp
    src/core/vr/Thespian.cpp
    src/core/vr/Thespian.hpp
    src/core/vr/VoiceGesture.cpp
    src/core/vr/VoiceGesture.hpp
    src/core/vr/Voice.hpp
    src/game/Fingers.cpp
    src/game/Fingers.hpp
    src/game/Melee.cpp
    src/game/GunKick.cpp
    src/game/GunKick.hpp
    src/game/AnimDriver.cpp
    src/game/AnimDriver.hpp
    src/game/SquadGaze.cpp
    src/game/SquadGaze.hpp
    src/game/DanceStage.cpp
    src/game/DanceStage.hpp
    src/game/Hair.cpp
    src/game/Hair.hpp
    src/game/HairLook.cpp
    src/game/HairLook.hpp
    src/game/HandContact.cpp
    src/game/CollarCap.cpp
    src/game/CollarCap.hpp
    src/game/HandContact.hpp
    src/game/GunHand.cpp
    src/game/GunHand.hpp
    src/game/HandsTrace.cpp
    src/game/HandsTrace.hpp
    src/game/HandAim.cpp
    src/game/HandCalibration.cpp
    src/game/HandCalibration.hpp
    src/game/HandAim.hpp
    src/game/HandTargets.cpp
    src/game/HandTargets.hpp
    src/game/HeadSim.cpp
    src/game/HeadSim.hpp
    src/game/HeadTracking.cpp
    src/game/HeadTracking.hpp
    src/game/HudPieces.cpp
    src/game/ScreenReticle.cpp
    src/game/ScreenReticle.hpp
    src/game/HudPieces.hpp
    src/game/PowerWheel.cpp
    src/game/PowerWheel.hpp
    src/game/Interact.cpp
    src/game/Interact.hpp
    src/game/SquadContext.cpp
    src/game/SquadContext.hpp
    src/game/SquadOrders.cpp
    src/game/SquadOrders.hpp
    src/game/SquadPlace.cpp
    src/game/SquadPlace.hpp
    src/game/SquadPowerWheel.cpp
    src/game/SquadPowerWheel.hpp
    src/game/SquadAck.cpp
    src/game/SquadAck.hpp
    src/game/CockpitProbe.cpp
    src/game/CockpitProbe.hpp
    src/game/CockpitPanel.cpp
    src/game/CockpitPanel.hpp
    src/game/Mako.cpp
    src/game/MakoControls.cpp
    src/game/MakoControls.hpp
    src/game/Mako.hpp
    src/game/MountedGun.cpp
    src/game/MountedGun.hpp
    src/game/HeavyLoot.cpp
    src/game/HeavyLoot.hpp
    src/game/Holsters.cpp
    src/game/Holsters.hpp
    src/game/FocusPause.cpp
    src/game/FocusPause.hpp
    src/game/TutorialHints.cpp
    src/game/TutorialHints.hpp
    src/game/CameraCollision.cpp
    src/game/CameraCollision.hpp
    src/game/CameraShake.cpp
    src/game/CameraShake.hpp
    src/game/MenuPause.cpp
    src/game/MenuPause.hpp
    src/game/Player.cpp
    src/game/Player.hpp
    src/game/Posture.cpp
    src/game/Posture.hpp
    src/game/VrCover.cpp
    src/game/VrCover.hpp
    src/game/ScriptedCover.cpp
    src/game/ScriptedCover.hpp
    src/game/Reflections.cpp
    src/game/Reflections.hpp
    src/game/ScopeParts.cpp
    src/game/ScopeParts.hpp
    src/game/ScopeCapture.cpp
    src/game/ScopeCapture.hpp
    src/game/GalaxyDump.cpp
    src/game/GalaxyDump.hpp
    src/game/GalaxyMap.cpp
    src/game/GalaxyMap.hpp
    src/game/WorldUi.cpp
    src/game/WorldUi.hpp
    src/game/ConversationWorld.cpp
    src/game/ConversationWorld.hpp
    src/game/AiWalk.cpp
    src/game/AiWalk.hpp
    src/game/SceneWaits.cpp
    src/game/ActedOn.cpp
    src/game/ActedOn.hpp
    src/game/Knockdown.cpp
    src/game/Knockdown.hpp
    src/game/HitReaction.cpp
    src/game/HitReaction.hpp
    src/game/SceneWaits.hpp
    src/game/ConversationExit.cpp
    src/game/ConversationExit.hpp
    src/game/SequelConversationWorld.cpp
    src/game/SequelConversationWorld.hpp
    src/game/ConversationWalk.cpp
    src/game/ConversationWalk.hpp
    src/game/SceneAction.cpp
    src/game/SceneAction.hpp
    src/game/SceneActionSequel.inc
    src/game/SceneActionLe1.inc
    src/game/ConversationFlow.cpp
    src/game/ConversationFlow.hpp
    src/game/SoundPlace.cpp
    src/game/SoundPlace.hpp
    src/game/AuthoredMoment.cpp
    src/game/AuthoredMoment.hpp
    src/game/UiWorldFigure.cpp
    src/game/UiWorldFigure.hpp
    src/game/OmniTool.cpp
    src/game/OmniTool.hpp
    src/game/CallTrace.cpp
    src/game/CallTrace.hpp
    src/game/MakoGunner.cpp
    src/game/MakoGunner.hpp
    src/game/Spectator.cpp
    src/game/SceneCaptureRig.cpp
    src/game/GalaxyProjector.cpp
    src/game/GalaxyProjector.hpp
    src/game/Le3GalaxyRetention.cpp
    src/game/Le3GalaxyRetention.hpp
    src/game/Le3GalaxyCapture.cpp
    src/game/Le3GalaxyCapture.hpp
    src/game/GalaxyProjectorFlow.cpp
    src/game/GalaxyProjectorFlow.hpp
    src/game/GalaxyRay.cpp
    src/game/GalaxyRay.hpp
    src/game/DepthOfFieldHold.cpp
    src/game/SceneLighting.cpp
    src/game/DepthOfFieldHold.hpp
    src/game/GameVignette.cpp
    src/game/GameVignette.hpp
    src/game/LensEffects.cpp
    src/game/LensEffects.hpp
    src/game/CaptureHold.cpp
    src/game/CaptureHold.hpp
    src/game/PausedBody.cpp
    src/game/PausedBody.hpp
    src/game/PoseCovers.cpp
    src/game/PoseCovers.hpp
    src/game/WorldDrawn.cpp
    src/game/WorldDrawn.hpp
    src/game/Le2GalaxyCapture.cpp
    src/game/Le2GalaxyCapture.hpp
    src/game/Spectator.hpp
    src/game/Sights.cpp
    src/game/Sights.hpp
    src/game/ZoomedShots.cpp
    src/game/ZoomedShots.hpp
    src/game/SequelCooldowns.cpp
    src/game/SequelCooldowns.hpp
    src/game/BioticGod.cpp
    src/game/BioticGod.hpp
    src/game/SkeletonProbe.cpp
    src/game/SkeletonProbe.hpp
    src/game/SquadWeapons.cpp
    src/game/SquadWeapons.hpp
    src/game/Le2Squad.hpp
    src/game/SequelPowers.hpp
    src/game/Le2SquadWeapons.inc
    src/game/SupportGrip.cpp
    src/game/SupportGrip.hpp
    src/game/Throwables.cpp
    src/game/Throwables.hpp
    src/game/Vent.cpp
    src/game/Vent.hpp
    src/game/Reload.cpp
    src/game/Reload.hpp
    src/game/ViewAnchor.cpp
    src/game/ViewAnchor.hpp
    src/game/ViewLevel.cpp
    src/game/ViewLevel.hpp
    src/game/Weapon.cpp
    src/game/Weapon.hpp
    src/mod/Mod.cpp
    src/mod/ModApi.hpp
    # Our UE3 reflection layer (research/34)
    src/ue3/Handles.cpp
    src/ue3/Handles.hpp
    src/ue3/Layout.hpp
    src/ue3/Memory.cpp
    src/ue3/Memory.hpp
    src/ue3/Names.cpp
    src/ue3/Names.hpp
    src/ue3/Params.cpp
    src/ue3/Params.hpp
    src/ue3/Reflect.cpp
    src/ue3/Reflect.hpp
    src/ue3/Runtime.cpp
    src/ue3/Runtime.hpp
    src/ue3/Types.hpp
)

# NO_SDK: a target that doesn't link LExSDKv2 (the hot-reload host since research/34 stage 4; everything at stage 6).
function(mevr_configure target game)
    cmake_parse_arguments(PARSE_ARGV 2 arg "NO_SDK" "" "")
    target_include_directories(${target} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
    if (NOT arg_NO_SDK)
        target_link_libraries(${target} PRIVATE LESDK-${game})
    else ()
        target_compile_definitions(${target} PRIVATE MEVR_NO_LESDK)
    endif ()
    target_link_libraries(${target} PRIVATE mevr-minhook mevr-minhook-private version bcrypt d3d11 dxgi)
    target_compile_definitions(${target} PRIVATE _CRT_SECURE_NO_WARNINGS NOMINMAX MEVR_GAME_${game})
    if (MEVR_LE2_DIAGNOSTIC AND game STREQUAL "LE2")
        target_compile_definitions(${target} PRIVATE MEVR_LE2_DIAGNOSTIC)
    endif ()
    # Same warning policy as the SDK's own consumers; the generated headers need /permissive.
    target_compile_options(${target} PRIVATE /W4 /WX /permissive /utf-8 /Zc:__cplusplus /Zi
        /wd4121 /wd4127 /wd4702)
    target_link_options(${target} PRIVATE /DEBUG)
    mevr_pdb_name_only(${target})
endfunction()

# The LE1 host's side of Halcyon's renderer: its startup, and our seams into it (OpenXR loader,
# controller actions, motion controllers as pad 0, its view for our controller mapping, controller
# aim in place of its head aim).
set(MEVR_HALCYON_HOST_SOURCES
    src/core/vr/AimRay.cpp
    src/core/vr/AimRay.hpp
    src/core/vr/Colour.cpp
    src/core/vr/Colour.hpp
    src/core/vr/ColourStrip.cpp
    src/core/vr/ColourStrip.hpp
    src/core/vr/Calibration.cpp
    src/core/vr/Calibration.hpp
    src/core/vr/Comfort.cpp
    src/core/vr/Comfort.hpp
    src/core/vr/CombatStance.cpp
    src/core/vr/FloorLock.cpp
    src/core/vr/Sprint.cpp
    src/core/vr/CombatStance.hpp
    src/core/vr/GameMenuRequest.cpp
    src/core/vr/GameMenuRequest.hpp
    src/core/vr/Controllers.cpp
    src/core/vr/Handedness.cpp
    src/core/vr/Handedness.hpp
    src/core/vr/Controllers.hpp
    src/core/vr/Floor.hpp
    src/core/vr/FrameProbe.cpp
    src/core/vr/FrameProbe.hpp
    src/core/vr/RecentFrames.cpp
    src/core/vr/RecentFrames.hpp
    src/core/vr/QuestPacing.cpp
    src/core/vr/QuestPacing.hpp
    src/core/vr/GamePointer.cpp
    src/core/vr/GamePointer.hpp
    src/core/vr/GuiEvents.cpp
    src/core/vr/GuiEvents.hpp
    src/plugin/Voice.cpp
    src/plugin/Voice.hpp
    src/plugin/VoiceModel.cpp
    src/plugin/VoiceModel.hpp
    src/core/vr/Voice.hpp
    src/voice/VoiceApi.h
    src/core/vr/Upscale.cpp
    src/core/vr/Upscale.hpp
    src/core/Embedded.hpp
    src/core/vr/Haptics.cpp
    src/core/vr/Haptics.hpp
    src/core/vr/HostView.cpp
    src/core/vr/HudPieces.cpp
    src/core/vr/HudPieces.hpp
    src/core/vr/PowerWheel.cpp
    src/core/vr/PowerWheel.hpp
    src/core/vr/MakoControls.cpp
    src/core/vr/MakoControls.hpp
    src/core/vr/CockpitHazard.cpp
    src/core/vr/CockpitHazard.hpp
    src/core/vr/MakoGunner.cpp
    src/core/vr/MakoGunner.hpp
    src/core/vr/InteractLabel.cpp
    src/core/vr/InteractLabel.hpp
    src/core/vr/HostView.hpp
    src/core/vr/ImageConvert.cpp
    src/core/vr/ImageConvert.hpp
    src/core/vr/LayerComposite.cpp
    src/core/vr/LayerComposite.hpp
    src/core/vr/MenuPointer.cpp
    src/core/vr/MenuPointer.hpp
    src/core/vr/CineScreen.cpp
    src/core/vr/CineScreen.hpp
    src/core/vr/PresentationHold.cpp
    src/core/vr/PresentationHold.hpp
    src/core/vr/TransitionFade.cpp
    src/core/vr/TransitionFade.hpp
    src/core/vr/MetricStereo.cpp
    src/core/vr/MetricStereo.hpp
    src/core/vr/OverlayPlacement.cpp
    src/core/vr/OverlayPlacement.hpp
    src/core/vr/PoseRecording.cpp
    src/core/vr/PoseRecording.hpp
    src/core/vr/Recenter.cpp
    src/core/vr/Recenter.hpp
    src/core/vr/SceneCaptureScope.hpp
    src/core/vr/ScopeCapture.cpp
    src/core/vr/ScopeArt.cpp
    src/core/vr/GalaxyHologram.cpp
    src/core/vr/GalaxyHologram.hpp
    src/core/vr/GalaxyMap.cpp
    src/core/vr/GalaxyMap.hpp
    src/core/vr/WorldUi.cpp
    src/core/vr/WorldUi.hpp
    src/core/vr/ConversationWorld.cpp
    src/core/vr/ConversationWorld.hpp
    src/core/vr/OmniRail.cpp
    src/core/vr/OmniRail.hpp
    src/core/vr/OmniPad.cpp
    src/core/vr/OmniPad.hpp
    src/core/vr/Thespian.cpp
    src/core/vr/Thespian.hpp
    src/core/voice/ScriptMatch.cpp
    src/core/voice/ScriptMatch.hpp
    src/core/gfx/Raster.cpp
    src/core/gfx/Raster.hpp
    src/core/gfx/Swf.cpp
    src/core/gfx/Swf.hpp
    src/core/gfx/SwfFont.cpp
    src/core/gfx/SwfFont.hpp
    src/core/vr/Spectator.cpp
    src/core/vr/Spectator.hpp
    src/core/vr/ScopeCapture.hpp
    src/core/vr/Sights.cpp
    src/core/vr/Sights.hpp
    src/core/vr/SquadContext.cpp
    src/core/vr/SquadContext.hpp
    src/core/vr/SquadGesture.cpp
    src/core/vr/SquadGesture.hpp
    src/core/vr/SquadPlace.cpp
    src/core/vr/SquadPlace.hpp
    src/core/vr/SquadPowerWheel.cpp
    src/core/vr/SquadPowerWheel.hpp
    src/core/vr/ArmOverlay.cpp
    src/core/vr/ArmOverlay.hpp
    src/core/vr/SquadParser.cpp
    src/core/vr/SquadParser.hpp
    src/core/vr/SquadRetreat.cpp
    src/core/vr/SquadRetreat.hpp
    src/core/vr/SquadStanding.cpp
    src/core/vr/SquadStanding.hpp
    src/core/vr/SquadMenu.cpp
    src/core/vr/SquadMenu.hpp
    src/core/vr/TestRequest.cpp
    src/core/vr/TestRequest.hpp
    src/core/vr/WheelCrop.cpp
    src/core/vr/WheelCrop.hpp
    src/core/xr/Floor.cpp
    src/core/xr/Floor.hpp
    src/core/xr/Input.cpp
    src/core/xr/Input.hpp
    src/core/Hotkey.cpp
    src/core/Hotkey.hpp
    src/core/PngFile.cpp
    src/core/PngFile.hpp
    src/game/GamepadMapping.cpp
    src/game/GamepadMapping.hpp
    src/halcyon/le1/mevr_bridge.h
    src/plugin/Renderer.hpp
    src/plugin/RendererLe1.cpp
    src/plugin/XrHost.cpp
    src/plugin/XrHost.hpp
    src/plugin/Calibration.cpp
    src/plugin/Calibration.hpp
    src/plugin/Colour.cpp
    src/plugin/Colour.hpp
    src/plugin/CalibrationDraw.cpp
    src/plugin/CalibrationDraw.hpp
    src/plugin/DrawReplay.cpp
    src/plugin/DrawReplay.hpp
    src/core/d3d11/ShaderReflect.cpp
    src/core/d3d11/ShaderReflect.hpp
    src/core/vr/ScreenMatrix.cpp
    src/core/vr/ScreenMatrix.hpp
    # Per-eye depth with the world's projection layer (research/78; a spike, [Stereo] submitDepth, off by default): the
    # shared module and ME1's capture (research/80 section 6).
    src/plugin/DepthLayer.cpp src/plugin/TemporalGuides.cpp src/plugin/MipBias.cpp src/plugin/MipBias.hpp
    src/plugin/DepthLayer.hpp
    src/plugin/DepthCapture.hpp
    src/core/d3d11/VideoMemory.cpp src/core/d3d11/VideoMemory.hpp   # the `video memory:` lines (research/78)
    src/plugin/DepthCaptureLe1.cpp
    src/core/vr/DepthLayer.cpp
    src/core/vr/DepthLayer.hpp
    src/core/CallQueue.hpp
    src/plugin/GamePointer.cpp
    src/plugin/GamePointer.hpp
    src/plugin/GameThreadCalls.cpp
    src/plugin/GameThreadCalls.hpp
    src/plugin/Halcyon.cpp
    src/plugin/Halcyon.hpp
    src/plugin/OpenAlSoft.cpp
    src/plugin/OpenAlSoft.hpp
    src/plugin/HalcyonBridge.cpp
    src/plugin/HdrDisplayPolicy.cpp
    src/plugin/HdrDisplayPolicy.hpp
    src/plugin/Seams.cpp
    src/halcyon/MevrSeams.h
    # The power VFX (research/86 section 9.7, T59): the dash kit, its renderer and the host's eye layer (MevrSeams::EyeEffects).
    src/plugin/Vfx.cpp
    src/plugin/Vfx.hpp
    src/plugin/VfxDraw.cpp
    src/plugin/VfxDraw.hpp
    src/core/vr/VfxDash.cpp
    src/core/vr/VfxDash.hpp
    src/core/vr/VfxBolt.cpp
    src/core/vr/VfxBolt.hpp
    src/plugin/PadMerge.cpp
    src/plugin/PadMerge.hpp
    src/plugin/FloorLock.cpp
    src/plugin/HalcyonOverlays.cpp
    src/plugin/HandReticle.cpp
    src/plugin/HandReticle.hpp
    src/plugin/HudPanel.cpp
    src/plugin/HudPanel.hpp
    src/plugin/HudPieceLayers.cpp
    src/plugin/HudPieceLayers.hpp
    src/plugin/WheelPanel.cpp
    src/plugin/WheelPanel.hpp
    src/plugin/QuadSwapchain.cpp
    src/plugin/QuadSwapchain.hpp
    src/plugin/MevrMenu.hpp
    src/plugin/MevrMenuPointer.cpp
    src/plugin/MevrMenuTab.cpp
    src/plugin/CineScreen.cpp
    src/plugin/FootageHold.cpp
    src/plugin/CineScreen.hpp
    src/plugin/PresentationHold.cpp
    src/plugin/MetricStereo.cpp
    src/plugin/MetricStereo.hpp
    src/plugin/PerfProbe.cpp
    src/plugin/PerfProbe.hpp
    src/plugin/PerfProbeHost.hpp
    src/plugin/PerfProbeLe1.cpp
    src/plugin/RecentFrames.cpp
    src/plugin/RecentFrames.hpp
    src/plugin/QuestPacing.cpp
    src/plugin/QuestPacing.hpp
    src/plugin/RenderLevers.cpp
    src/plugin/RenderLevers.hpp
    src/plugin/RenderLeversSeams.hpp
    src/plugin/RenderLeversTable.hpp
    src/plugin/MotionBlurGuard.cpp
    src/plugin/MotionBlurGuard.hpp
    src/plugin/KeptLocks.cpp
    src/plugin/KeptLocks.hpp
    src/plugin/RecenterTilt.cpp
    src/plugin/RecenterTilt.hpp
    src/plugin/ScopeCaptureSource.cpp
    src/plugin/ScopeCaptureSource.hpp
    src/plugin/SightLayers.cpp
    src/plugin/SightLayers.hpp
    src/plugin/GalaxyHologram.cpp
    src/plugin/GalaxyHologram.hpp
    src/plugin/WorldUi.cpp
    src/plugin/WorldUi.hpp
    src/plugin/ConversationWorld.cpp
    src/plugin/ConversationWorld.hpp
    src/plugin/UiWorldFigure.cpp
    src/plugin/UiWorldFigure.hpp
    src/plugin/GalaxyHologramDraw.cpp
    src/plugin/GalaxyHologramDraw.hpp
    src/plugin/SightPictures.cpp
    src/plugin/SightPictures.hpp
    src/plugin/Spectator.cpp
    src/plugin/Spectator.hpp
    src/plugin/Upscale.cpp
    src/plugin/Upscale.hpp
    src/plugin/Glow.cpp
    src/plugin/Glow.hpp
    src/plugin/PowerIcons.cpp
    src/plugin/PowerIcons.hpp
    src/plugin/PowerWheel.cpp
    src/plugin/PowerWheel.hpp
    src/plugin/PowerWheelDraw.cpp
    src/plugin/PowerWheelDraw.hpp
    src/plugin/Swapchains.cpp
    src/plugin/Swapchains.hpp
    src/plugin/TestLoop.cpp
    src/plugin/TestLoop.hpp
    src/plugin/Vignette.cpp
    src/plugin/Vignette.hpp
    # The traversal cue's blink (plugin/TraversalCue): on LE1 the dip of a knockdown (game/Knockdown, research/76 section 9.2).
    src/plugin/TraversalCue.cpp
    src/plugin/TraversalCue.hpp
    src/core/vr/Traversal.cpp
    src/core/vr/Traversal.hpp
    src/plugin/WorldPanels.cpp
    src/plugin/WorldPanels.hpp
    src/plugin/SquadPlaceDraw.cpp
    src/plugin/SquadPlaceDraw.hpp
    src/plugin/CinemaBackdropDraw.cpp
    src/plugin/CinemaBackdropDraw.hpp
    src/plugin/CinemaBackdrop.cpp
    src/plugin/CinemaBackdrop.hpp
    src/plugin/TransitionFade.cpp
    src/plugin/TransitionFade.hpp
    src/plugin/WristBeam.cpp
    src/plugin/WristBeam.hpp
)

# Text embedded at build time as a char array (tools/cmake/EmbedText.cmake; the declarations in src/core/Embedded.hpp):
# the generated .cpp goes in `out_var` for the targets that use it.
function(mevr_embed_text input symbol out_var)
    set(out "${CMAKE_CURRENT_BINARY_DIR}/embedded/${symbol}.cpp")
    add_custom_command(
        OUTPUT "${out}"
        COMMAND ${CMAKE_COMMAND} -DINPUT=${CMAKE_CURRENT_SOURCE_DIR}/${input} -DOUTPUT=${out} -DSYMBOL=${symbol}
                -P ${CMAKE_CURRENT_SOURCE_DIR}/tools/cmake/EmbedText.cmake
        DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/${input}" "${CMAKE_CURRENT_SOURCE_DIR}/tools/cmake/EmbedText.cmake"
        COMMENT "Embedding ${input} as ${symbol}"
        VERBATIM)
    set(${out_var} "${out}" PARENT_SCOPE)
endfunction()

# AMD FidelityFX Super Resolution 1 (external/fsr1, MIT): the shader headers the eye upscale compiles at run time
# (core/vr/Upscale, plugin/Upscale; research/32).
mevr_embed_text(external/fsr1/ffx_a.h kFfxA MEVR_EMBEDDED_FFX_A)
mevr_embed_text(external/fsr1/ffx_fsr1.h kFfxFsr1 MEVR_EMBEDDED_FFX_FSR1)
set(MEVR_FSR_EMBEDDED ${MEVR_EMBEDDED_FFX_A} ${MEVR_EMBEDDED_FFX_FSR1})

# Shared sequel menu, calibration and wrist presentation. Native capture/input are separate service gates.
set(MEVR_SEQUEL_MENU_SOURCES
src/plugin/MainMenu.cpp src/plugin/MainMenu.hpp src/plugin/MainMenuSettings.cpp
                src/core/vr/RenderTarget.cpp src/core/vr/RenderTarget.hpp   # the render target from the headset (ME1's rule)
                src/plugin/MainMenuSettings.hpp src/plugin/Calibration.cpp src/plugin/Calibration.hpp src/plugin/CalibrationDraw.cpp
                src/plugin/CalibrationDraw.hpp src/plugin/ArmSample.cpp src/plugin/ArmSample.hpp src/core/vr/MenuPointer.cpp src/core/vr/MenuPointer.hpp src/core/vr/GameMenuRequest.cpp
                src/core/vr/GameMenuRequest.hpp src/core/vr/CineScreen.cpp src/core/vr/CineScreen.hpp
                src/core/vr/ConversationWorld.cpp src/core/vr/ConversationWorld.hpp src/core/vr/WorldUi.cpp src/core/vr/WorldUi.hpp
                src/core/vr/OverlayPlacement.cpp src/core/vr/OverlayPlacement.hpp
                # The omni-tool's rail (M4.3, research/le2-menus.md "The rail on ME2"): LE1's module, drawn with ME1's art from
                # the player's cache (plugin/RailArt, core/gfx), beside the game's screens (plugin/WorldUi's host side), its tap
                # at the left wrist (core/vr/HudPieces' wrist point) and its pointer (core/vr/GamePointer).
                src/plugin/OmniToolRail.cpp src/plugin/OmniToolRail.hpp src/plugin/RailArt.cpp src/plugin/RailArt.hpp
                src/core/vr/OmniRail.cpp src/core/vr/OmniRail.hpp src/core/vr/OmniPower.hpp src/core/vr/GamePointer.cpp
                src/core/vr/GamePointer.hpp src/core/vr/HudPieces.cpp src/core/vr/HudPieces.hpp src/core/gfx/Raster.cpp
                src/core/gfx/Raster.hpp src/core/gfx/Swf.cpp src/core/gfx/Swf.hpp src/core/gfx/SwfFont.cpp src/core/gfx/SwfFont.hpp
                src/plugin/WorldUi.cpp src/plugin/WorldUi.hpp
                # The figure screens' squad member as the game renders it (research/57 section 12): the sequels' adapter of
                # LE1's plugin/UiWorldFigure (MevrSeams::WorldUiFigure, WorldUiFigureFrame).
                src/plugin/UiWorldFigureSequel.cpp src/plugin/UiWorldFigure.hpp
                src/plugin/Thespian.cpp src/plugin/Thespian.hpp src/core/vr/Thespian.cpp src/core/vr/Thespian.hpp
                src/core/voice/ScriptMatch.cpp src/core/voice/ScriptMatch.hpp
                src/plugin/GamePointer.cpp src/plugin/GamePointer.hpp src/plugin/WristBeam.cpp src/plugin/WristBeam.hpp
                src/core/vr/GuiEvents.cpp src/core/vr/GuiEvents.hpp
                # Entry.cpp's ExitProcess hook asks it with the menu; nothing writes its request on ME2 yet (MEVR Setup, M7.2).
                src/plugin/SetupRequest.cpp src/plugin/SetupRequest.hpp src/core/Json.cpp src/core/Json.hpp
                src/core/UpdateNotice.cpp src/core/UpdateNotice.hpp  # the menu's new-version line (MEVR Setup's update-check.json)
                # Report a problem and the crash offer (research/33 section 8, T52): the menu's Advanced > Diagnostics > Report
                # starts the setup copy in this game's ASI folder, which writes the zip for the game it sits in.
                src/plugin/ReportRequest.cpp src/plugin/ReportRequest.hpp src/install/ReportMarks.hpp
                # The headset tour's Tour section (research/113): tools/headset-tour.ps1's stop and the owner's answer.
                src/plugin/HeadsetTour.cpp src/plugin/HeadsetTour.hpp src/core/vr/HeadsetTour.cpp src/core/vr/HeadsetTour.hpp
)

# ME1's frame-breakdown probe and render levers in the sequels' hosts (research/sequel-render-levers.md "Shared module"):
# the same modules as LE1's list above, with the sequels' adapter for the probe (plugin/PerfProbeSequel) in place of LE1's
# (plugin/PerfProbeLe1). The levers read each game's rows of engine/Addresses.hpp through plugin/RenderLeversTable.
set(MEVR_SEQUEL_RENDER_PERF_SOURCES
    src/plugin/PerfProbe.cpp src/plugin/PerfProbe.hpp src/plugin/PerfProbeHost.hpp src/plugin/PerfProbeSequel.cpp
    src/plugin/RecentFrames.cpp src/plugin/RecentFrames.hpp
    src/core/vr/FrameProbe.cpp src/core/vr/FrameProbe.hpp src/core/vr/RecentFrames.cpp src/core/vr/RecentFrames.hpp
    src/plugin/RenderLevers.cpp src/plugin/RenderLevers.hpp src/plugin/RenderLeversSeams.hpp src/plugin/RenderLeversTable.hpp
    src/plugin/SceneCaptureTarget.hpp src/core/vr/SceneCaptureScope.hpp
    src/plugin/DrawReplay.cpp src/plugin/DrawReplay.hpp
    src/core/d3d11/ShaderReflect.cpp src/core/d3d11/ShaderReflect.hpp src/core/vr/ScreenMatrix.cpp src/core/vr/ScreenMatrix.hpp
    # ME1's frame pacing (research/22, T10): the early wait, the full loop and the streamed-Meta cadence watch, through
    # MevrSeams group 7 in the renderers' RunFrame.
    src/plugin/QuestPacing.cpp src/plugin/QuestPacing.hpp src/core/vr/QuestPacing.cpp src/core/vr/QuestPacing.hpp
)

function(mevr_add_plugin game)
    set(host MEVR-${game})
    set(host_sources ${MEVR_HOST_SOURCES} ${MEVR_CORE_SOURCES})
    set(with_halcyon OFF)
    set(with_main_menu OFF)
    set(mod_sources ${MEVR_MOD_SOURCES})
    if (game STREQUAL "LE3")
        list(APPEND mod_sources src/game/Le3Gui.cpp src/game/Le3Gui.hpp src/core/Json.cpp src/core/Json.hpp)
    endif ()
    if (game STREQUAL "LE2")
        list(APPEND mod_sources src/core/Json.cpp src/core/Json.hpp)  # game/GalaxyProjectorFlow's status (the sequels' galaxy flow)
    endif ()
    if (game STREQUAL "LE1")
        list(APPEND mod_sources src/core/Json.cpp src/core/Json.hpp)  # game/AnimDriver's generated clips (tools/motion)
    endif ()
    if (game STREQUAL "LE2" OR game STREQUAL "LE3")
        list(APPEND mod_sources src/core/vr/GalaxyRay.cpp src/core/vr/GalaxyRay.hpp)  # game/GalaxyRay: the map picked by a ray
    endif ()
    if (MEVR_LE2_DIAGNOSTIC AND game STREQUAL "LE2")
        list(APPEND mod_sources src/engine/Le2DiagnosticHost.cpp src/engine/Le2DiagnosticHost.hpp
            src/engine/Le2ControlHost.cpp src/engine/Le2ControlHost.hpp
            src/engine/Le2InputControl.inc src/engine/Le2InputContext.hpp src/engine/Le2InputContext.inc
            src/core/qa/DiagnosticPad.cpp src/core/qa/DiagnosticPad.hpp
            src/engine/Le2DiagnosticObservation.cpp src/engine/Le2DiagnosticObservation.hpp
            src/core/qa/BoundedUtf16.cpp src/core/qa/BoundedUtf16.hpp
            src/core/qa/ControlProtocol.cpp src/core/qa/ControlProtocol.hpp src/core/Json.cpp src/core/Json.hpp)
    endif ()
    # LE2: Halcyon's ME2 renderer in the host (src/halcyon/le2, plugin/HalcyonLe2; docs/le2-from-le1.md 3.1). Not in the
    # diagnostic host, which has no Present path.
    set(with_halcyon_le2 OFF)
    if (MEVR_HALCYON AND game STREQUAL "LE2" AND NOT MEVR_LE2_DIAGNOSTIC)
        set(with_halcyon_le2 ON)
        list(APPEND host_sources src/plugin/HalcyonLe2.cpp src/plugin/HalcyonLe2.hpp src/plugin/HalcyonLe2Bridge.cpp
            src/plugin/FirewalkerHotas.hpp src/core/vr/MakoControls.cpp src/engine/XrToUnreal.cpp
            src/plugin/SkycarControls.cpp src/plugin/SkycarControls.hpp
            src/core/ik/Rigid.cpp src/core/ik/Ik.cpp
            src/plugin/KeptLocks.cpp src/plugin/KeptLocks.hpp   # the quit-time lock guard, as LE1's (research/36)
            src/plugin/MotionBlurGuard.cpp src/plugin/MotionBlurGuard.hpp   # ME1's and ME3's (research/le2-motion-blur-guard.md)
            src/plugin/HalcyonSequelBridge.cpp src/plugin/HalcyonSequelBridge.hpp src/plugin/SequelOverlays.cpp
            src/plugin/IndexEdit.cpp src/plugin/IndexEdit.hpp   # the mod's index buffer edits (v53, research/130)
            src/plugin/ConversationUi.cpp src/plugin/ConversationUi.hpp   # a conversation's subtitle and wheel on their quads
            src/plugin/Seams.cpp src/halcyon/MevrSeams.h src/plugin/RecenterTilt.cpp src/plugin/RecenterTilt.hpp
            src/core/vr/Recenter.cpp src/core/vr/Recenter.hpp
            src/plugin/HdrDisplayPolicy.cpp src/plugin/HdrDisplayPolicy.hpp
            # The power VFX (research/86 section 9.7, T59): ME2's renderer calls MevrSeams::EyeEffects.
            src/plugin/Vfx.cpp src/plugin/Vfx.hpp src/plugin/VfxDraw.cpp src/plugin/VfxDraw.hpp src/core/vr/VfxDash.cpp src/core/vr/VfxDash.hpp
            src/core/vr/VfxBolt.cpp src/core/vr/VfxBolt.hpp
            src/plugin/Voice.cpp src/plugin/Voice.hpp src/plugin/VoiceModel.cpp src/plugin/VoiceModel.hpp
            src/halcyon/le2/mevr_bridge.h src/core/CallQueue.hpp src/plugin/GameThreadCalls.cpp src/plugin/GameThreadCalls.hpp
            src/game/GamepadMapping.cpp src/game/GamepadMapping.hpp
            src/core/vr/Controllers.cpp src/core/vr/Controllers.hpp src/core/xr/Input.cpp src/core/xr/Input.hpp
            src/core/vr/Handedness.cpp src/core/vr/Handedness.hpp   # the gun in either hand: the sample in role order (research/89)
            src/plugin/Renderer.hpp src/plugin/RendererLe2.cpp
            # The motion controllers as the game's pad with the mod's flags (plugin/PadMerge, LE1's mapping).
            src/plugin/PadMerge.cpp src/plugin/PadMerge.hpp
            # The floor lock (plugin/FloorLock, LE1's): the view's centre at the player's eye height over the pawn's floor.
            src/plugin/FloorLock.cpp src/plugin/FloorLock.hpp src/core/vr/FloorLock.cpp src/core/vr/FloorLock.hpp
            src/core/vr/Calibration.cpp src/core/vr/Calibration.hpp
            src/core/vr/CombatStance.cpp src/core/vr/CombatStance.hpp   # the constant eye (MevrSeams::ConstantFpEye, research/38 B)
            # The game's float swap chain drawn into the eye images (plugin/EyeCopy over core/d3d11/Blit), and ME1's colour
            # correction in that copy (plugin/Colour, core/vr/Colour; research/le2-picture.md).
            src/plugin/EyeCopy.cpp src/plugin/EyeCopy.hpp src/core/d3d11/Blit.cpp src/core/d3d11/Blit.hpp
            src/core/d3d11/VideoMemory.cpp src/core/d3d11/VideoMemory.hpp   # the `video memory:` lines (research/78)
            src/plugin/Colour.cpp src/plugin/Colour.hpp src/core/vr/Colour.cpp src/core/vr/Colour.hpp
            # ME1's eye upscale in that copy (plugin/Upscale, core/vr/Upscale: FSR 1; research/27 "One eye-image pipeline").
            src/plugin/Upscale.cpp src/plugin/Upscale.hpp src/core/vr/Upscale.cpp src/core/vr/Upscale.hpp
            src/core/Embedded.hpp ${MEVR_FSR_EMBEDDED}
            # Our layers at xrEndFrame (MevrBridge::OverlayLayers): the swapchain budget and the modules that run on LE2.
            src/plugin/Swapchains.cpp src/plugin/Swapchains.hpp
            src/core/vr/SwapchainBudget.hpp src/plugin/Vignette.cpp src/plugin/Vignette.hpp src/core/vr/Comfort.cpp
            src/core/vr/Comfort.hpp
            # The body-locked HUD panel (plugin/HudPanel, LE1's core of HalcyonOverlays) and our quads' swapchains.
            src/plugin/HudPanel.cpp src/plugin/HudPanel.hpp src/plugin/QuadSwapchain.cpp src/plugin/QuadSwapchain.hpp
            src/plugin/HandReticle.cpp src/plugin/HandReticle.hpp
            src/core/vr/OverlayPlacement.cpp src/core/vr/OverlayPlacement.hpp
            # The HUD pieces on the body (plugin/HudPieceLayers, LE1's): the status at the wrist, the weapon panel on the gun.
            src/plugin/HudPieceLayers.cpp src/plugin/HudPieceLayers.hpp src/core/vr/HudPieces.cpp src/core/vr/HudPieces.hpp
            # The game's wheels at the hand (plugin/WheelPanel, LE1's).
            src/plugin/WheelPanel.cpp src/plugin/WheelPanel.hpp src/core/vr/WheelCrop.cpp src/core/vr/WheelCrop.hpp
            src/core/vr/InteractLabel.cpp src/core/vr/InteractLabel.hpp
            # The gun's sights and the scope (plugin/SightLayers, LE1's).
            src/core/vr/ScopeArt.cpp src/core/vr/ScopeCapture.cpp src/core/vr/Sights.cpp
            src/plugin/ScopeCaptureSource.cpp src/plugin/SightLayers.cpp src/plugin/SightPictures.cpp
            # The streamer view (research/49): the spectator's composite and window, every game's host since 2026-11-23.
            src/plugin/Spectator.cpp src/plugin/Spectator.hpp src/core/vr/Spectator.cpp src/core/vr/Spectator.hpp
            # Traversal's cue and blink (research/le2-traversal.md).
            src/plugin/TraversalCue.cpp src/plugin/TraversalCue.hpp src/core/vr/Traversal.cpp src/core/vr/Traversal.hpp
            # ME1's left-hand power wheel, coach and target marker.
            src/core/vr/PowerWheel.cpp src/core/vr/SquadPlace.cpp src/core/vr/SquadPowerWheel.cpp src/core/vr/ArmOverlay.cpp
            src/plugin/PowerWheel.cpp src/plugin/PowerWheelDraw.cpp src/plugin/PowerIcons.cpp src/plugin/Glow.cpp
            src/plugin/SquadPlaceDraw.cpp src/plugin/GalaxyHologramDraw.cpp
            src/core/vr/SquadMenu.cpp
            # The galaxy map's window and view hold over the CIC's projector (ME1's, every game: game/GalaxyProjector).
            src/plugin/GalaxyHologram.cpp src/plugin/GalaxyHologram.hpp src/plugin/PovSwap.hpp
            src/core/vr/GalaxyHologram.cpp src/core/vr/GalaxyHologram.hpp
            src/core/vr/GalaxyMap.cpp src/core/vr/GalaxyMap.hpp
            # ME1's 3D cinema screen for conversations and cutscenes, its floor and horizon, the dip from black and the
            # world-locked placement (research/52, research/le2-cinema.md): LE1's modules, shared.
            src/plugin/CineScreen.cpp src/plugin/CineScreen.hpp src/core/vr/CineScreen.cpp src/core/vr/CineScreen.hpp
            src/plugin/FootageHold.cpp src/plugin/FootageHold.hpp   # remote shots at half rate (research/85)
            # ME1's front end on one presentation (research/56, T18): the title on the 3D screen, no flips at start-up.
            src/plugin/PresentationHold.cpp src/core/vr/PresentationHold.cpp src/core/vr/PresentationHold.hpp
            # Life-size stereo (research/30 section 9): ME1's plan, shared; the render-side edits in src/halcyon/MevrMetricView.h.
            src/plugin/MetricStereo.cpp src/plugin/MetricStereo.hpp src/core/vr/MetricStereo.cpp src/core/vr/MetricStereo.hpp
            src/halcyon/MevrMetricView.h
            # Per-eye depth with the world's projection layer (research/80; a spike, [Stereo] submitDepth, off by default):
            # LE1's shared module with the sequels' capture (every eye render's own scene render, the pair latch).
            src/plugin/DepthLayer.cpp src/plugin/TemporalGuides.cpp src/plugin/MipBias.cpp src/plugin/MipBias.hpp src/plugin/DepthLayer.hpp src/plugin/DepthCapture.hpp src/plugin/DepthCaptureSequel.cpp
            src/core/vr/DepthLayer.cpp src/core/vr/DepthLayer.hpp
            # The hybrid stereo's controller (research/78, [Stereo] alternateFrameWarp): the sequels' one copy.
            src/plugin/AlternateEyeController.cpp src/plugin/AlternateEyeController.hpp src/plugin/AlternateEyeExperiment.hpp
            src/plugin/SequelCinema.cpp src/plugin/SequelCinema.hpp
            src/plugin/SequelWeaponLayers.cpp src/plugin/SequelWeaponLayers.hpp
            src/plugin/SequelSquadLayers.cpp src/plugin/SequelSquadLayers.hpp
            src/core/vr/ConversationWorld.cpp src/core/vr/ConversationWorld.hpp
            src/plugin/CinemaBackdrop.cpp src/plugin/CinemaBackdrop.hpp src/plugin/CinemaBackdropDraw.cpp
            src/plugin/CinemaBackdropDraw.hpp src/plugin/TransitionFade.cpp src/plugin/TransitionFade.hpp
            src/core/vr/TransitionFade.cpp src/core/vr/TransitionFade.hpp src/plugin/WorldPanels.cpp src/plugin/WorldPanels.hpp
            # Our actions, vibration and the floor on Halcyon's session (plugin/XrHost, as LE1's).
            src/plugin/XrHost.cpp src/plugin/XrHost.hpp src/core/vr/Haptics.cpp src/core/vr/Haptics.hpp src/core/xr/Floor.cpp
            src/core/xr/Floor.hpp src/core/vr/Floor.hpp
            # The test loop (plugin/TestLoop: snapshots, pose recording and replay) and what it needs.
            src/plugin/TestLoop.cpp src/plugin/TestLoop.hpp src/core/vr/AimRay.cpp src/core/vr/AimRay.hpp
            src/core/vr/HostView.cpp src/core/vr/HostView.hpp src/core/vr/ImageConvert.cpp src/core/vr/ImageConvert.hpp
            src/core/vr/LayerComposite.cpp src/core/vr/LayerComposite.hpp src/core/vr/PoseRecording.cpp
            src/core/vr/PoseRecording.hpp src/core/vr/TestRequest.cpp src/core/vr/TestRequest.hpp src/core/Hotkey.cpp
            src/core/Hotkey.hpp src/core/PngFile.cpp src/core/PngFile.hpp
            # Our menus' glue on ME2's renderer (plugin/MenusLe2: its OnMenuKey and MainMenuOpen seams, empty without the menu).
            src/plugin/MenusLe2.cpp src/plugin/MenusLe2.hpp
            ${MEVR_SEQUEL_RENDER_PERF_SOURCES})
        if (MEVR_MAIN_MENU)
            # Our main menu and the guided calibration on ME2 (docs/le2-continuation-plan.md M4.1, M4.2; research/le2-menus.md):
            # the same modules as LE1's, in the host (not hot-reloaded).
            set(with_main_menu ON)
            list(APPEND host_sources ${MEVR_SEQUEL_MENU_SOURCES})
        endif ()
    endif ()
    set(with_halcyon_le3 OFF)
    if (MEVR_HALCYON AND game STREQUAL "LE3")
        set(with_halcyon_le3 ON)
        # One shared controller/floor/input/capture implementation. Gameplay/UI service ports are separate gates.
        list(APPEND host_sources src/plugin/HalcyonLe3.cpp src/plugin/HalcyonLe3.hpp src/plugin/Seams.cpp src/halcyon/MevrSeams.h
            src/plugin/Vfx.cpp src/plugin/VfxDraw.cpp src/core/vr/VfxDash.cpp src/core/vr/VfxBolt.cpp   # the power VFX (research/86 sections 9.7, 9.12: LE3's renderer calls EyeEffects)
            src/plugin/KeptLocks.cpp src/plugin/KeptLocks.hpp   # the quit-time lock guard, as LE1's (research/36)
            src/plugin/RecenterTilt.cpp src/plugin/RecenterTilt.hpp src/core/vr/Recenter.cpp src/core/vr/Recenter.hpp
            src/plugin/Le3SceneCapture.cpp src/plugin/Le3SceneCapture.hpp src/plugin/SceneCaptureTarget.hpp
            src/plugin/MotionBlurGuard.cpp src/plugin/MotionBlurGuard.hpp
            src/plugin/HalcyonLe3Bridge.cpp src/plugin/RendererLe3.cpp src/halcyon/le3/mevr_bridge.h
            src/plugin/HalcyonSequelBridge.cpp src/plugin/HalcyonSequelBridge.hpp src/plugin/SequelOverlays.cpp
            src/plugin/IndexEdit.cpp src/plugin/IndexEdit.hpp   # the mod's index buffer edits (v53, research/130)
            src/plugin/ConversationUi.cpp src/plugin/ConversationUi.hpp
            src/plugin/HdrDisplayPolicy.cpp src/plugin/HdrDisplayPolicy.hpp
            src/plugin/GameThreadCalls.cpp src/plugin/XrHost.cpp src/plugin/FloorLock.cpp src/plugin/PadMerge.cpp
            src/plugin/TestLoop.cpp src/plugin/Swapchains.cpp src/plugin/EyeCopy.cpp src/plugin/Colour.cpp
            src/plugin/Upscale.cpp src/plugin/Upscale.hpp src/core/vr/Upscale.cpp src/core/vr/Upscale.hpp ${MEVR_FSR_EMBEDDED}
            src/game/GamepadMapping.cpp src/core/vr/Controllers.cpp src/core/xr/Input.cpp src/core/xr/Floor.cpp
            src/core/vr/Handedness.cpp src/core/vr/Handedness.hpp   # the gun in either hand: the sample in role order (research/89)
            src/core/vr/Haptics.cpp src/core/vr/FloorLock.cpp src/core/vr/Calibration.cpp src/core/vr/Comfort.cpp
            src/core/vr/CombatStance.cpp   # the constant eye (MevrSeams::ConstantFpEye, research/38 B)
            src/core/vr/AimRay.cpp src/core/vr/HostView.cpp src/core/vr/ImageConvert.cpp src/core/vr/LayerComposite.cpp
            src/core/vr/PoseRecording.cpp src/core/vr/Colour.cpp src/core/d3d11/Blit.cpp src/core/PngFile.cpp
            src/core/d3d11/VideoMemory.cpp src/core/d3d11/VideoMemory.hpp   # the `video memory:` lines (research/78)
            src/core/Hotkey.cpp src/core/vr/TestRequest.cpp
            src/plugin/MenusLe2.cpp src/plugin/MenusLe2.hpp src/plugin/WorldPanels.cpp src/plugin/WorldPanels.hpp
            src/plugin/SequelCinema.cpp src/plugin/SequelCinema.hpp
            src/plugin/SequelWeaponLayers.cpp src/plugin/SequelWeaponLayers.hpp
            src/plugin/SequelSquadLayers.cpp src/plugin/SequelSquadLayers.hpp
            src/plugin/CineScreen.cpp src/core/vr/CineScreen.cpp src/plugin/FootageHold.cpp   # FootageHold: research/85
            src/plugin/PresentationHold.cpp src/core/vr/PresentationHold.cpp   # ME1's front end (research/56, T18)
            src/plugin/MetricStereo.cpp src/core/vr/MetricStereo.cpp src/halcyon/MevrMetricView.h   # life-size stereo (research/30 section 9)
            # Per-eye depth with the world's projection layer (research/80 section 13; a spike, [Stereo] submitDepth, off by
            # default): the shared module and the sequels' capture, ME2's.
            src/plugin/DepthLayer.cpp src/plugin/TemporalGuides.cpp src/plugin/MipBias.cpp src/plugin/MipBias.hpp src/plugin/DepthLayer.hpp src/plugin/DepthCapture.hpp src/plugin/DepthCaptureSequel.cpp
            src/core/vr/DepthLayer.cpp src/core/vr/DepthLayer.hpp
            # The hybrid stereo's controller (research/78, [Stereo] alternateFrameWarp), ME2's.
            src/plugin/AlternateEyeController.cpp src/plugin/AlternateEyeController.hpp src/plugin/AlternateEyeExperiment.hpp
            # Lens flares' reflections in mode 2 through the CPU's own window (research/30 section 9.6): ME3's only.
            src/plugin/FlareWindow.cpp src/plugin/FlareWindow.hpp src/core/vr/FlareWindow.cpp src/core/vr/FlareWindow.hpp
            src/core/vr/ConversationWorld.cpp src/plugin/CinemaBackdrop.cpp src/plugin/CinemaBackdropDraw.cpp
            src/plugin/TransitionFade.cpp src/core/vr/TransitionFade.cpp
            src/plugin/HudPanel.cpp src/plugin/QuadSwapchain.cpp
            src/plugin/HudPieceLayers.cpp src/core/vr/HudPieces.cpp
            src/plugin/WheelPanel.cpp src/core/vr/WheelCrop.cpp
            src/plugin/Vignette.cpp src/plugin/HandReticle.cpp
            src/plugin/TraversalCue.cpp src/core/vr/Traversal.cpp
            src/core/vr/ScopeArt.cpp src/core/vr/ScopeCapture.cpp src/core/vr/Sights.cpp
            src/plugin/ScopeCaptureSource.cpp src/plugin/SightLayers.cpp src/plugin/SightPictures.cpp
            # The streamer view (research/49): the spectator's composite and window, every game's host since 2026-11-23.
            src/plugin/Spectator.cpp src/plugin/Spectator.hpp src/core/vr/Spectator.cpp src/core/vr/Spectator.hpp
            src/core/vr/PowerWheel.cpp src/core/vr/SquadPlace.cpp src/core/vr/SquadPowerWheel.cpp src/core/vr/ArmOverlay.cpp src/core/vr/InteractLabel.cpp
            src/plugin/SquadPlaceDraw.cpp src/plugin/GalaxyHologramDraw.cpp src/core/vr/GalaxyHologram.cpp
            src/plugin/GalaxyHologram.cpp
            src/core/vr/GalaxyMap.cpp src/core/vr/GalaxyMap.hpp
            src/core/vr/SquadMenu.cpp
            src/plugin/PowerWheel.cpp src/plugin/PowerWheelDraw.cpp src/plugin/PowerIcons.cpp src/plugin/Glow.cpp
            src/core/vr/OverlayPlacement.cpp src/core/vr/OverlayPlacement.hpp
            ${MEVR_SEQUEL_RENDER_PERF_SOURCES})
        if (MEVR_MAIN_MENU)
            set(with_main_menu ON)
            list(APPEND host_sources ${MEVR_SEQUEL_MENU_SOURCES}
                src/plugin/HudPanel.cpp src/plugin/HudPanel.hpp src/plugin/QuadSwapchain.cpp src/plugin/QuadSwapchain.hpp
                src/plugin/Thespian.cpp src/plugin/Thespian.hpp src/core/vr/Thespian.cpp src/core/vr/Thespian.hpp
                # Shared microphone/device/recognizer and optional local model; native dialogue dispatch is a separate adapter.
                src/plugin/Voice.cpp src/plugin/Voice.hpp src/plugin/VoiceModel.cpp src/plugin/VoiceModel.hpp)
        endif ()
    endif ()
    if (MEVR_HALCYON AND game STREQUAL "LE1")
        set(with_halcyon ON)
        list(APPEND host_sources ${MEVR_HALCYON_HOST_SOURCES} ${MEVR_FSR_EMBEDDED})
        if (MEVR_MAIN_MENU)
            # Our VR main menu (research/28): LE1 only for now, in the host (not hot-reloaded).
            set(with_main_menu ON)
            list(APPEND host_sources src/plugin/MainMenu.cpp src/plugin/MainMenu.hpp src/plugin/OmniToolRail.cpp src/plugin/OmniToolRail.hpp src/plugin/OmniPad.cpp src/plugin/OmniPad.hpp src/plugin/Thespian.cpp src/plugin/Thespian.hpp src/plugin/RailArt.cpp src/plugin/RailArt.hpp
                src/plugin/MainMenuSettings.cpp
                src/plugin/MainMenuSettings.hpp src/plugin/SetupRequest.cpp src/plugin/SetupRequest.hpp src/plugin/ReportRequest.cpp
                src/plugin/ReportRequest.hpp src/plugin/SteamVrSmoothingRequest.cpp src/plugin/SteamVrSmoothingRequest.hpp
                src/install/ReportMarks.hpp src/core/Json.cpp src/core/Json.hpp
                src/core/UpdateNotice.cpp src/core/UpdateNotice.hpp
                src/plugin/HeadsetTour.cpp src/plugin/HeadsetTour.hpp src/core/vr/HeadsetTour.cpp src/core/vr/HeadsetTour.hpp)
        endif ()
    endif ()
    # Without LExSDKv2 (MEVR_<game>_LESDK off: every release build, on every game since T04): neither the mod nor the
    # host links it, and both get MEVR_NO_LESDK.
    set(game_sdk "")
    if (NOT MEVR_${game}_LINKS_LESDK)
        set(game_sdk NO_SDK)
    endif ()
    set(host_sdk ${game_sdk})
    if (MEVR_HOT_RELOAD)
        add_library(${host} SHARED ${host_sources})
        set(host_sdk NO_SDK)  # nothing in the host includes LExSDKv2 since research/34 stage 4

        set(mod MEVR-${game}-mod)
        add_library(${mod} SHARED ${mod_sources} ${MEVR_CORE_SOURCES})
        mevr_configure(${mod} ${game} ${game_sdk})
        target_link_libraries(${mod} PRIVATE OpenXR::openxr_loader d3dcompiler)
        target_compile_definitions(${mod} PRIVATE MEVR_MOD_DLL)
        set_target_properties(${mod} PROPERTIES OUTPUT_NAME "${game}MEVR_mod")
        # Building the host target builds the mod too.
        add_dependencies(${host} ${mod})
    else ()
        set(all_sources ${host_sources} ${mod_sources})
        list(REMOVE_DUPLICATES all_sources)
        add_library(${host} SHARED ${all_sources})
        target_link_libraries(${host} PRIVATE OpenXR::openxr_loader d3dcompiler)
        target_compile_definitions(${host} PRIVATE MEVR_MONOLITHIC)
    endif ()
    # DLSS Super Resolution's paths in every renderer's host (since 0.5.5): they run when the DLSS plugin is installed
    # (plugin/DlssLoader.cpp loads ASI\ngx\MEVR-DLSS.dll); the host links nothing of NVIDIA's.
    if (with_halcyon OR with_halcyon_le2 OR with_halcyon_le3)
        target_sources(${host} PRIVATE src/plugin/DlssLoader.cpp)
        target_compile_definitions(${host} PRIVATE MEVR_STEREO_NGX)
        if (with_halcyon)
            target_compile_definitions(halcyon-le1 PRIVATE MEVR_STEREO_NGX)
        elseif (with_halcyon_le2)
            target_compile_definitions(halcyon-le2 PRIVATE MEVR_STEREO_NGX)
        else ()
            target_compile_definitions(halcyon-le3 PRIVATE MEVR_STEREO_NGX)
        endif ()
    endif ()
    if (with_halcyon)
        # windowscodecs: WIC, the test loop's PNG snapshots (plugin/TestLoop).
        target_link_libraries(${host} PRIVATE halcyon-le1 OpenXR::openxr_loader windowscodecs)
        target_compile_definitions(${host} PRIVATE MEVR_WITH_HALCYON MEVR_WITH_PERF_PROBE)
    endif ()
    if (with_halcyon_le2)
        # windowscodecs: WIC, the test loop's PNG snapshots (plugin/TestLoop).
        target_link_libraries(${host} PRIVATE halcyon-le2 OpenXR::openxr_loader windowscodecs d3dcompiler)
        target_compile_definitions(${host} PRIVATE MEVR_WITH_HALCYON_LE2 MEVR_WITH_PERF_PROBE)
    endif ()
    if (with_halcyon_le3)
        target_link_libraries(${host} PRIVATE halcyon-le3 OpenXR::openxr_loader windowscodecs d3dcompiler)
        target_compile_definitions(${host} PRIVATE MEVR_WITH_HALCYON_LE3 MEVR_WITH_PERF_PROBE)
    endif ()
    if ((with_halcyon_le2 OR with_halcyon_le3) AND TARGET mevr-afw-shaders)
        # The hybrid's controller (plugin/AlternateEyeController) with its baked shaders.
        add_dependencies(${host} mevr-afw-shaders)
        target_include_directories(${host} PRIVATE "${afw_shader_dir}")
        target_compile_definitions(${host} PRIVATE MEVR_AFW_PRECOMPILED)
    endif ()
    if (MEVR_LE2_DIAGNOSTIC AND game STREQUAL "LE2")
        target_link_libraries(${host} PRIVATE bcrypt shell32 ole32)
    endif ()
    if (with_main_menu)
        target_link_libraries(${host} PRIVATE mevr-menu)
        target_compile_definitions(${host} PRIVATE MEVR_WITH_MAIN_MENU)
    endif ()
    mevr_configure(${host} ${game} ${host_sdk})
    # The version and commit (mevr/Version.hpp, tools/cmake/BuildInfo.cmake): the attach line, the menu's About and the
    # ASI's version resource (plugin/Plugin.rc).
    target_sources(${host} PRIVATE src/plugin/Plugin.rc)
    target_include_directories(${host} PRIVATE ${MEVR_GENERATED_DIR})
    add_dependencies(${host} mevr-build-info)
    set_target_properties(${host} PROPERTIES OUTPUT_NAME "${game}MEVR" SUFFIX ".asi")
endfunction()

foreach (game LE1 LE2 LE3)
    if (MEVR_BUILD_${game})
        mevr_add_plugin(${game})
    endif ()
endforeach ()
# The model tier's runtime (research/54; core/voice/Llm) needs llama.cpp's header (external/llama-cpp, tools/fetch-voice.ps1
# -Llm; gitignored): all three voice hosts share it; without it VoiceModel reports the tier off.
if (EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/external/llama-cpp/include/llama.h")
    foreach (game LE1 LE2 LE3)
        # A sequel host has the tier where it compiles plugin/VoiceModel.cpp (its own Halcyon host; LE3's with the main menu),
        # whichever other games this build has: until 2026-11-16 LE3 got it only when LE2 was built too (`TARGET halcyon-le2`).
        set(has_voice_model OFF)
        if (TARGET MEVR-${game})
            get_target_property(game_host_sources MEVR-${game} SOURCES)
            if (game STREQUAL "LE1" OR "src/plugin/VoiceModel.cpp" IN_LIST game_host_sources)
                set(has_voice_model ON)
            endif ()
        endif ()
        if (has_voice_model)
            target_sources(MEVR-${game} PRIVATE src/core/voice/Llm.cpp src/core/voice/Llm.hpp)
            target_include_directories(MEVR-${game} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/external/llama-cpp/include)
            target_compile_definitions(MEVR-${game} PRIVATE MEVR_HAVE_LLAMA)
        endif ()
    endforeach ()
endif ()

# The installer's logic (research/33): game and VR detection, the manifest with backups, INI edits that never reset a
# profile, the VR game settings, the launch arguments, optional content (texture packs through Mass Effect Modder),
# the update check. Linked by the setup app (tools/setup) and the tests. No game code, no LExSDKv2.
add_library(mevr-install STATIC
    src/core/Json.cpp
    src/core/Json.hpp
    src/core/UpdateNotice.cpp
    src/core/UpdateNotice.hpp
    src/core/Version.cpp
    src/core/Version.hpp
    src/install/Detect.cpp
    src/install/Detect.hpp
    src/install/Game.cpp
    src/install/Game.hpp
    src/install/SteamVrSettings.cpp
    src/install/SteamVrSettings.hpp
    src/install/GameSettings.cpp
    src/install/GameSettings.hpp
    src/install/Http.cpp
    src/install/Http.hpp
    src/install/Ini.cpp
    src/install/Ini.hpp
    src/install/Hammerhead.cpp
    src/install/CharacterTextures.cpp
    src/install/CharacterTextures.hpp
    src/install/Installer.cpp
    src/install/DlssDownload.cpp
    src/install/NeuralRendering.cpp
    src/install/Downloads.cpp
    src/install/Downloads.hpp
    src/install/Installer.hpp
    src/install/Launch.cpp
    src/install/Launch.hpp
    src/install/LaunchArgs.cpp
    src/install/LaunchArgs.hpp
    src/install/Manifest.cpp
    src/install/Manifest.hpp
    src/install/Packs.cpp
    src/install/Packs.hpp
    src/install/Report.cpp
    src/install/Report.hpp
    src/install/ReportMarks.hpp
    src/install/Toc.cpp
    src/install/Toc.hpp
    src/install/Bodies.cpp
    src/install/Bodies.hpp
    src/install/Updates.cpp
    src/install/Updates.hpp
    src/install/UpdateInstall.cpp
    src/install/Voice.cpp
    src/install/Voice.hpp
    src/install/Zip.cpp
    src/install/Zip.hpp
)
# Public: install/Updates.hpp's kVersion is mevr/Version.hpp's (configure time; BuildInfo.hpp stays this library's own).
target_include_directories(mevr-install PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src ${MEVR_GENERATED_DIR})
add_dependencies(mevr-install mevr-build-info)
# dxgi: the problem report's GPU and driver (install/Report).
target_link_libraries(mevr-install PUBLIC version msdelta bcrypt winhttp shell32 ole32 advapi32 dxgi)
target_compile_definitions(mevr-install PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
target_compile_options(mevr-install PRIVATE /W4 /WX /permissive- /utf-8 /Zc:__cplusplus)

# Our own ASI loader (src/loader, research/33): bink2w64.dll, a proxy for RAD's Bink DLL that forwards every export to
# bink2w64_original.dll and loads Binaries\Win64\ASI\*.asi, offering LExSDKv2-based plugins the SPI interface they
# expect. Our own new code (MIT; no LEBinkProxy code), MinHook (BSD-2, mevr-minhook above) for the hooks, no LExSDKv2.
# The setup app installs it when no ASI loader is there (ME3Tweaks' LEBinkProxy, if installed, is used instead).
add_library(MEVR-Loader SHARED
    src/loader/Loader.cpp
    src/loader/Loader.rc
    src/install/LaunchArgs.cpp
    src/install/LaunchArgs.hpp
    src/loader/LoaderCore.cpp
    src/loader/LoaderCore.hpp
    src/loader/Forwarders.hpp
    src/loader/SpiAbi.hpp
)
# The generated headers: Loader.rc's version and commit.
target_include_directories(MEVR-Loader PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src ${MEVR_GENERATED_DIR})
add_dependencies(MEVR-Loader mevr-build-info)
target_link_libraries(MEVR-Loader PRIVATE mevr-minhook)
target_compile_definitions(MEVR-Loader PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE _CRT_SECURE_NO_WARNINGS)
target_compile_options(MEVR-Loader PRIVATE /W4 /WX /permissive- /utf-8 /Zc:__cplusplus /Zi)
target_link_options(MEVR-Loader PRIVATE /DEBUG)
mevr_pdb_name_only(MEVR-Loader)
set_target_properties(MEVR-Loader PROPERTIES OUTPUT_NAME bink2w64)

# MEVR-Voice.dll (src/voice, research/54): shipping voice recognizer DLL, always available even when MEVR_BUILD_TESTS=OFF.
set(MEVR_VOICE_SDK "${CMAKE_CURRENT_SOURCE_DIR}/external/moonshine-voice")
option(MEVR_VOICE "Build MEVR-Voice.dll and mevr-voice-bench (needs external/moonshine-voice)" ON)
if (MEVR_VOICE AND EXISTS "${MEVR_VOICE_SDK}/lib/moonshine.lib")
    set(MEVR_VOICE_LIBS ${MEVR_VOICE_SDK}/lib/moonshine.lib ${MEVR_VOICE_SDK}/lib/bin-tokenizer.lib ${MEVR_VOICE_SDK}/lib/moonshine-utils.lib
        ${MEVR_VOICE_SDK}/lib/ort-utils.lib ${MEVR_VOICE_SDK}/lib/onnxruntime.lib)
    add_library(MEVR-Voice SHARED
        src/voice/Voice.cpp
        src/voice/Voice.rc
        src/voice/VoiceApi.h
        src/core/voice/Wav.cpp
        src/core/voice/Wav.hpp
        src/core/vr/Voice.hpp
    )
    # The generated headers: Voice.rc's version and commit (the release ships the DLL: tools/package-release.ps1).
    target_include_directories(MEVR-Voice PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src ${MEVR_VOICE_SDK}/include ${MEVR_GENERATED_DIR})
    add_dependencies(MEVR-Voice mevr-build-info)
    target_link_libraries(MEVR-Voice PRIVATE ${MEVR_VOICE_LIBS} ole32 avrt)
    target_compile_definitions(MEVR-Voice PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
    target_compile_options(MEVR-Voice PRIVATE /W4 /WX /permissive- /utf-8 /Zc:__cplusplus /Zi)
    target_link_options(MEVR-Voice PRIVATE /DEBUG)  # its PDB goes in the release's symbols (tools/package-release.ps1)
    mevr_pdb_name_only(MEVR-Voice)
    add_custom_command(TARGET MEVR-Voice POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${MEVR_VOICE_SDK}/lib/onnxruntime.dll $<TARGET_FILE_DIR:MEVR-Voice>)
endif ()

# Offline tests for game-independent math (no game, no runtime needed).
option(MEVR_BUILD_TESTS "Build the offline tests" ON)
if (MEVR_BUILD_TESTS)
    enable_testing()
    add_executable(mevr-eye-publication-tests tests/EyePublicationTests.cpp)
    target_include_directories(mevr-eye-publication-tests PRIVATE src)
    target_compile_features(mevr-eye-publication-tests PRIVATE cxx_std_17)
    target_compile_options(mevr-eye-publication-tests PRIVATE /W4 /WX /utf-8)
    add_test(NAME mevr-eye-publication COMMAND mevr-eye-publication-tests)
    add_executable(mevr-stereo-pose-tag-tests tests/StereoPoseTagTests.cpp)
    target_include_directories(mevr-stereo-pose-tag-tests PRIVATE src)
    target_compile_features(mevr-stereo-pose-tag-tests PRIVATE cxx_std_17)
    target_compile_options(mevr-stereo-pose-tag-tests PRIVATE /W4 /WX /utf-8)
    add_test(NAME mevr-stereo-pose-tag COMMAND mevr-stereo-pose-tag-tests)
    add_executable(mevr-mod-reload-tests tests/ModReloadTests.cpp src/core/Ini.cpp)
    target_include_directories(mevr-mod-reload-tests PRIVATE src)
    # ModLoader.cpp reaches core/vr/GalaxyHologram.hpp, which names OpenXR types (headers only).
    target_link_libraries(mevr-mod-reload-tests PRIVATE OpenXR::headers)
    target_compile_definitions(mevr-mod-reload-tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN MEVR_GAME_LE3 MEVR_NO_LESDK)
    target_compile_options(mevr-mod-reload-tests PRIVATE /W4 /WX /utf-8)
    add_test(NAME mevr-mod-reload COMMAND mevr-mod-reload-tests)
    set_tests_properties(mevr-mod-reload PROPERTIES TIMEOUT 30)
    add_executable(mevr-call-scope-tests tests/CallScopeTests.cpp)
    target_include_directories(mevr-call-scope-tests PRIVATE src)
    target_compile_definitions(mevr-call-scope-tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN MEVR_CALL_SCOPE_STANDALONE)
    target_compile_options(mevr-call-scope-tests PRIVATE /W4 /WX /utf-8 /EHsc)
    add_test(NAME mevr-call-scope COMMAND mevr-call-scope-tests)
    add_executable(mevr-eye-copy-warp-tests tests/EyeCopyWarpTests.cpp
        src/plugin/EyeCopy.cpp src/core/d3d11/Blit.cpp src/core/d3d11/VideoMemory.cpp src/core/vr/Colour.cpp
        src/plugin/Upscale.cpp src/core/vr/Upscale.cpp src/core/vr/TestRequest.cpp ${MEVR_FSR_EMBEDDED}
        src/core/Ini.cpp src/core/Log.cpp)
    target_include_directories(mevr-eye-copy-warp-tests PRIVATE src)
    target_compile_features(mevr-eye-copy-warp-tests PRIVATE cxx_std_20)
    target_compile_definitions(mevr-eye-copy-warp-tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
    target_compile_options(mevr-eye-copy-warp-tests PRIVATE /W4 /WX /permissive- /utf-8 /EHsc)
    target_link_libraries(mevr-eye-copy-warp-tests PRIVATE d3d11 dxgi d3dcompiler)
    add_test(NAME mevr-eye-copy-warp COMMAND mevr-eye-copy-warp-tests)
    set_tests_properties(mevr-eye-copy-warp PROPERTIES SKIP_RETURN_CODE 77)

    add_executable(mevr-alternate-eye-warp-tests tests/AlternateEyeWarpTests.cpp)
    target_include_directories(mevr-alternate-eye-warp-tests PRIVATE src)
    if (TARGET mevr-afw-shaders)
        add_dependencies(mevr-alternate-eye-warp-tests mevr-afw-shaders)
        target_include_directories(mevr-alternate-eye-warp-tests PRIVATE "${afw_shader_dir}")
        target_compile_definitions(mevr-alternate-eye-warp-tests PRIVATE MEVR_AFW_PRECOMPILED)
    endif ()
    target_compile_features(mevr-alternate-eye-warp-tests PRIVATE cxx_std_20)
    target_compile_definitions(mevr-alternate-eye-warp-tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
    target_compile_options(mevr-alternate-eye-warp-tests PRIVATE /W4 /WX /permissive- /utf-8 /EHsc)
    target_link_libraries(mevr-alternate-eye-warp-tests PRIVATE d3d11 d3dcompiler)
    add_test(NAME mevr-alternate-eye-warp COMMAND mevr-alternate-eye-warp-tests)
    add_executable(mevr-le3-logger-tests tests/Le3LoggerTests.cpp src/halcyon/le3/logger.cpp)
    target_include_directories(mevr-le3-logger-tests PRIVATE src)
    target_compile_features(mevr-le3-logger-tests PRIVATE cxx_std_17)
    target_compile_definitions(mevr-le3-logger-tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
    target_compile_options(mevr-le3-logger-tests PRIVATE /W4 /WX /utf-8 /EHsc)
    target_link_libraries(mevr-le3-logger-tests PRIVATE shell32)
    add_test(NAME mevr-le3-logger COMMAND mevr-le3-logger-tests ${CMAKE_CURRENT_BINARY_DIR}/logger-tests)
    add_test(NAME mevr-protected-session COMMAND powershell -NoProfile -ExecutionPolicy Bypass
        -File ${CMAKE_CURRENT_SOURCE_DIR}/tools/le2-halcyon-run/test-session.ps1)
    add_test(NAME mevr-protected-load COMMAND powershell -NoProfile -ExecutionPolicy Bypass
        -File ${CMAKE_CURRENT_SOURCE_DIR}/tools/le2-halcyon-run/test-load.ps1)
    foreach(game LE1 LE2 LE3)
        add_executable(mevr-context-${game}-tests tests/GameContextTests.cpp)
        target_include_directories(mevr-context-${game}-tests PRIVATE src)
        target_compile_definitions(mevr-context-${game}-tests PRIVATE MEVR_GAME_${game})
        target_compile_features(mevr-context-${game}-tests PRIVATE cxx_std_20)
        target_compile_options(mevr-context-${game}-tests PRIVATE /W4 /WX /utf-8)
        add_test(NAME mevr-context-${game} COMMAND mevr-context-${game}-tests)
    endforeach()
    add_executable(mevr-le2-string-output-tests tests/le2-string-output/StringTests.cpp src/core/qa/BoundedUtf16.cpp)
    target_include_directories(mevr-le2-string-output-tests PRIVATE src)
    target_compile_definitions(mevr-le2-string-output-tests PRIVATE MEVR_BOUNDED_UTF16_TEST NOMINMAX WIN32_LEAN_AND_MEAN)
    target_compile_options(mevr-le2-string-output-tests PRIVATE /W4 /WX /utf-8 /EHsc)
    add_test(NAME mevr-le2-string-output COMMAND mevr-le2-string-output-tests)
    set_tests_properties(mevr-le2-string-output PROPERTIES TIMEOUT 30)
    add_executable(mevr-le2-process-event-witness-tests tests/le2-process-event-diagnostic/WitnessTests.cpp)
    target_include_directories(mevr-le2-process-event-witness-tests PRIVATE src)
    target_compile_options(mevr-le2-process-event-witness-tests PRIVATE /W4 /WX /utf-8)
    add_test(NAME mevr-le2-process-event-witness COMMAND mevr-le2-process-event-witness-tests)
    add_executable(mevr-le2-process-event-diagnostic-tests tests/le2-process-event-diagnostic/ChainTests.cpp)
    target_include_directories(mevr-le2-process-event-diagnostic-tests PRIVATE src)
    target_compile_options(mevr-le2-process-event-diagnostic-tests PRIVATE /W4 /WX /utf-8)
    add_test(NAME mevr-le2-process-event-diagnostic COMMAND mevr-le2-process-event-diagnostic-tests)
    add_executable(mevr-le2-console-input-tests tests/le2-console-input/InputTests.cpp)
    target_include_directories(mevr-le2-console-input-tests PRIVATE src)
    target_compile_definitions(mevr-le2-console-input-tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
    target_compile_options(mevr-le2-console-input-tests PRIVATE /W4 /WX /utf-8)
    add_test(NAME mevr-le2-console-input COMMAND mevr-le2-console-input-tests)
    add_executable(mevr-le2-console-lifetime-tests tests/le2-console-lifetime/LifetimeTests.cpp)
    target_include_directories(mevr-le2-console-lifetime-tests PRIVATE src)
    target_compile_options(mevr-le2-console-lifetime-tests PRIVATE /W4 /WX /utf-8)
    add_test(NAME mevr-le2-console-lifetime COMMAND mevr-le2-console-lifetime-tests)
    add_executable(mevr-le2-control-codec-tests tests/le2-control/ControlTests.cpp src/core/qa/ControlProtocol.cpp src/core/Json.cpp)
    target_include_directories(mevr-le2-control-codec-tests PRIVATE src)
    target_compile_options(mevr-le2-control-codec-tests PRIVATE /W4 /WX /utf-8)
    add_test(NAME mevr-le2-control-codec COMMAND mevr-le2-control-codec-tests)
    add_executable(mevr-le2-control-host-tests tests/Le2ControlHostTests.cpp
        src/engine/Le2ControlHost.cpp src/core/qa/ControlProtocol.cpp src/core/Json.cpp)
    target_include_directories(mevr-le2-control-host-tests PRIVATE src)
    target_compile_definitions(mevr-le2-control-host-tests PRIVATE MEVR_LE2_CONTROL_TEST NOMINMAX WIN32_LEAN_AND_MEAN)
    target_compile_options(mevr-le2-control-host-tests PRIVATE /W4 /WX /utf-8)
    target_link_libraries(mevr-le2-control-host-tests PRIVATE bcrypt shell32 ole32)
    add_test(NAME mevr-le2-control-host COMMAND mevr-le2-control-host-tests)
    add_subdirectory(tests/le2-diagnostic-pad)
    add_subdirectory(tests/le2-diagnostic-bridge)
    add_subdirectory(tests/le2-input-control)
    add_executable(mevr-le2-diagnostic-tests tests/Le2DiagnosticTests.cpp)
    target_include_directories(mevr-le2-diagnostic-tests PRIVATE src)
    target_compile_options(mevr-le2-diagnostic-tests PRIVATE /W4 /WX /utf-8)
    add_test(NAME mevr-le2-diagnostic COMMAND mevr-le2-diagnostic-tests)
    add_executable(mevr-tests
        tests/Main.cpp
        tests/InstallTests.cpp
        tests/ReportTests.cpp
        src/loader/LoaderCore.cpp
        tests/ReflectTests.cpp
        tests/BreadcrumbTests.cpp
        tests/ExeTests.cpp
        tests/PowerWheelTests.cpp
        tests/BioticGestureTests.cpp
        src/core/vr/BioticGestures.cpp
        tests/BioticHapticsTests.cpp
        src/core/vr/BioticHaptics.cpp
        tests/VfxDashTests.cpp
        src/core/vr/VfxDash.cpp
        tests/VfxBoltTests.cpp
        src/core/vr/VfxBolt.cpp
        tests/PowerArcTests.cpp
        src/core/vr/PowerArc.cpp
        tests/GunSeatTests.cpp
        src/core/vr/GunSeat.cpp
        tests/GunGripsTests.cpp
        src/core/vr/GunGrips.cpp
        tests/GunHoldTests.cpp
        tests/MetricStereoSequelTests.cpp
        tests/VoiceMenuTests.cpp
        tests/HeadsetTourTests.cpp
        src/core/vr/HeadsetTour.cpp
        tests/SquadPlaceTests.cpp
        tests/SquadPowerWheelTests.cpp
        src/core/vr/SquadPowerWheel.cpp
        tests/ArmOverlayTests.cpp
        src/core/vr/ArmOverlay.cpp
        tests/ArmShellTests.cpp
        src/core/vr/ArmShell.cpp
        tests/BodyScaleTests.cpp
        tests/EyesInBodyTests.cpp
        tests/HeadDriveTests.cpp
        tests/InertialTests.cpp
        src/core/ik/Inertial.cpp
        tests/SceneContinuityTests.cpp
        src/core/vr/SceneContinuity.cpp
        tests/ContinuityLe1Tests.cpp
        tests/SceneTrailRingTests.cpp
        src/core/vr/SceneTrailRing.cpp
        tests/StageOnceTests.cpp
        src/core/vr/StageOnce.cpp
        tests/SceneIntentTests.cpp
        src/core/vr/SceneIntent.cpp
        tests/WalkInTests.cpp
        src/core/vr/WalkIn.cpp
        tests/WalkGuardTests.cpp
        src/core/vr/WalkGuard.cpp
        tests/KnockdownTests.cpp
        tests/HitReactionTests.cpp
        tests/SceneHandsTests.cpp
        tests/BasePoseTests.cpp
        tests/SeatedBodyTests.cpp
        tests/HammerheadScopeTests.cpp
        tests/SteppingTests.cpp
        tests/SceneActionTests.cpp
        tests/CrouchAnchorTests.cpp
        tests/ReplayFloorTests.cpp
        tests/BodySlotsSeatedTests.cpp
        tests/BodySlotsSmgTests.cpp
        tests/HolsterGrabBufferTests.cpp
        tests/HeavyBackGrabTests.cpp
        tests/HeavyLootTests.cpp
        tests/FloorLockTests.cpp
        tests/ReloadGestureTests.cpp
        tests/ManualCalibrationTests.cpp
        tests/CalibrationFileTests.cpp
        tests/SettingsFileTests.cpp
        tests/CalibrationWeaponTests.cpp
        tests/CameraDiagnosticTests.cpp
        tests/LandmarkTests.cpp
        tests/ScreenMatrixTests.cpp
        src/core/d3d11/ShaderReflect.cpp
        src/core/vr/ScreenMatrix.cpp
        tests/DepthLayerTests.cpp
        src/core/vr/DepthLayer.cpp
        tests/FlareWindowTests.cpp
        src/core/vr/FlareWindow.cpp
        tests/VideoMemoryTests.cpp
        src/core/d3d11/VideoMemory.cpp
        tests/OtherEyeWedgeTests.cpp
        tests/HeldVisibilityTests.cpp
        tests/ConversationWorldTests.cpp
        tests/ConversationExitTests.cpp
        tests/SoundPlaceTests.cpp
        tests/GuiEventsTests.cpp
        tests/OmniPadTests.cpp
        tests/TableReturnTests.cpp
        tests/WorldUiReturnTests.cpp
        tests/OmniRailMotionTests.cpp
        tests/SwapchainBudgetTests.cpp
        tests/ReplayStateShadowTests.cpp
        tests/VrCoverTests.cpp
        tests/ScriptedCoverTests.cpp
        src/core/vr/ScriptedCover.cpp
        tests/CooldownSharingTests.cpp
        tests/BioticGodTests.cpp
        src/core/vr/BioticGod.cpp
        tests/PerformanceModesTests.cpp
        tests/QuestPacingTests.cpp
        src/core/vr/GuiEvents.cpp
        tests/SquadPhrasings.cpp
        tests/VoiceTests.cpp
        src/core/voice/Wav.cpp
        src/core/voice/Grammar.cpp
        src/core/voice/ScriptMatch.cpp
        tests/ScriptMatchTests.cpp
        src/core/vr/Thespian.cpp
        tests/ThespianTests.cpp
        src/core/vr/Traversal.cpp
        tests/TraversalTests.cpp
        tests/GoalStepTests.cpp
        tests/HandContactTests.cpp
        tests/ContactShapesTests.cpp
        tests/GunHandTests.cpp
        tests/ForearmTwistTests.cpp
        tests/ClipTests.cpp
        tests/LocomotionTests.cpp
        tests/StanceTests.cpp
        tests/SquadGazeTests.cpp
        tests/BodySpheresTests.cpp
        tests/BodyStandInTests.cpp
        tests/ClubBoostTests.cpp
    tests/HairChainTests.cpp
    tests/JiggleTests.cpp
        tests/GameMenuBackOutTests.cpp
        tests/GameMenuLeaveTests.cpp
        tests/TraversalPresentationTests.cpp
        tests/RendererRequestTests.cpp
        tests/HostServicesTests.cpp
        tests/MenuBodyHoldTests.cpp
        tests/PostureOwnershipTests.cpp
        tests/GfxTransformProbeTests.cpp
        tests/MeleeTests.cpp
        src/core/vr/VoiceGesture.cpp
        tests/CockpitPanelTests.cpp
        src/core/Exe.cpp
        src/core/ExeCheck.cpp
        src/core/Hook.cpp
        src/core/Ini.cpp
        src/core/Log.cpp
        src/ue3/Memory.cpp
        src/ue3/Names.cpp
        src/ue3/SafeNames.cpp
        src/ue3/Params.cpp
        src/ue3/Pattern.cpp
        src/ue3/Reflect.cpp
        src/core/PngFile.cpp
        src/core/ik/ArmLength.cpp
        src/core/ik/BodyScale.cpp
        src/core/ik/ArmPose.cpp
        src/core/ik/ForearmTwist.cpp
        src/core/ik/BodySlots.cpp
        src/core/ik/HeavyLoot.cpp
        src/core/ik/HandFrame.cpp
        src/core/ik/HandleHold.cpp
        src/core/ik/BoneNames.cpp
        src/core/ik/CameraHook.cpp
        src/core/ik/Fingers.cpp
        src/core/ik/GoalStep.cpp
        src/core/ik/HandContact.cpp
        src/core/ik/ContactShapes.cpp
        src/core/ik/HandMirror.cpp
        src/core/vr/Handedness.cpp
        src/core/vr/GunHand.cpp
        src/core/ik/Clip.cpp
        src/core/ik/Locomotion.cpp
        src/core/ik/Stance.cpp
        src/core/ik/BodySpheres.cpp
        src/core/ik/BodyStandIn.cpp
        src/core/ik/ClubBoost.cpp
        src/core/ik/HairChain.cpp
        src/core/ik/Jiggle.cpp
        src/core/ik/Melee.cpp
    src/core/ik/GunKick.cpp
        src/core/ik/Ik.cpp
        src/core/ik/Posture.cpp
        src/core/ik/BasePose.cpp
        src/core/ik/Stepping.cpp
        src/core/ik/PoseGraft.cpp
        src/core/ik/Rigid.cpp
        src/core/ik/SceneHands.cpp
        src/core/ik/SeatedBody.cpp
        src/core/ik/BodyFollow.cpp
        src/core/ik/TorsoPose.cpp
        src/core/ik/Throwing.cpp
        src/core/ik/TouchReference.cpp
        src/core/ik/TwoHand.cpp
        src/core/vr/Ads.cpp
        src/core/ik/Vent.cpp
        src/core/vr/ReloadGesture.cpp
        src/core/vr/Calibration.cpp
        src/core/vr/Comfort.cpp
        src/core/vr/CombatStance.cpp
        src/core/vr/FloorLock.cpp
        src/core/vr/Sprint.cpp
        src/core/vr/HostView.cpp
        src/core/vr/GameMenuRequest.cpp
        src/core/vr/HudPieces.cpp
        src/core/vr/MakoControls.cpp
        src/core/vr/CockpitHazard.cpp
        src/core/vr/CockpitPanel.cpp
        src/core/vr/MakoGunner.cpp
        src/core/vr/InteractLabel.cpp
        src/core/vr/Colour.cpp
        src/core/vr/ColourStrip.cpp
        src/core/vr/FrameProbe.cpp
        src/core/vr/RecentFrames.cpp
        src/core/vr/FakeHeadset.cpp
        src/core/vr/QuestPacing.cpp
        src/core/vr/GamePointer.cpp
        src/core/vr/Haptics.cpp
        src/core/vr/ImageConvert.cpp
        src/core/vr/LayerComposite.cpp
        src/core/vr/MenuPointer.cpp
        src/core/vr/MenuSettings.cpp
        src/core/vr/RenderTarget.cpp
        src/core/vr/PerformanceModes.cpp
        src/core/vr/CineScreen.cpp
        src/core/vr/PresentationHold.cpp
        src/core/vr/TransitionFade.cpp
        src/core/vr/MetricStereo.cpp
        src/core/vr/OverlayPlacement.cpp
        src/core/vr/PoseRecording.cpp
        src/core/vr/PowerWheel.cpp
        src/core/vr/Recenter.cpp
        src/core/vr/SceneCaptureScope.hpp
        src/core/vr/ScopeCapture.cpp
        src/core/vr/ScopeArt.cpp
        src/core/vr/GalaxyHologram.cpp
        src/core/vr/GalaxyMap.cpp
        src/core/vr/GalaxyRay.cpp
        src/core/vr/WorldUi.cpp
        src/core/vr/ConversationWorld.cpp
        src/core/vr/Knockdown.cpp
        src/core/vr/HitReaction.cpp
        src/core/vr/ConversationExit.cpp
        src/core/vr/SceneAction.cpp
        src/core/vr/SoundPlace.cpp
        src/core/vr/OmniRail.cpp
        src/core/vr/OmniPad.cpp
        src/core/gfx/Raster.cpp
        src/core/gfx/Swf.cpp
        src/core/gfx/SwfFont.cpp
        tests/GfxTests.cpp
        src/core/vr/Spectator.cpp
        src/core/vr/Sights.cpp
        src/core/vr/SquadContext.cpp
        src/core/vr/SquadGesture.cpp
        src/core/vr/SquadPlace.cpp
        src/core/vr/SquadParser.cpp
        src/core/vr/SquadRetreat.cpp
        src/core/vr/VrCover.cpp
        src/core/vr/SquadStanding.cpp
        src/core/vr/SquadGaze.cpp
        src/core/vr/SquadMenu.cpp
        src/core/vr/TestRequest.cpp
        src/core/vr/Upscale.cpp
        src/core/vr/ViewLevel.cpp
        src/core/vr/ViewSync.cpp
        src/core/vr/WheelCrop.cpp
        src/engine/XrToUnreal.cpp
        src/game/GamepadMapping.cpp
        src/game/HeadSim.cpp
    )
    target_include_directories(mevr-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_link_libraries(mevr-tests PRIVATE mevr-install mevr-minhook mevr-minhook-private OpenXR::headers windowscodecs ole32 d3dcompiler d3d11)
    target_compile_definitions(mevr-tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
    target_compile_options(mevr-tests PRIVATE /W4 /WX /permissive- /utf-8 /Zc:__cplusplus)
    # core/gfx's TrueType fonts are checked by loading them with FreeType (the menu's font engine), when it's built.
    if (TARGET freetype)
        target_link_libraries(mevr-tests PRIVATE freetype)
        target_compile_definitions(mevr-tests PRIVATE MEVR_TEST_FREETYPE)
    endif ()
    add_test(NAME mevr-tests COMMAND mevr-tests)
    add_executable(mevr-draw-replay-tests tests/DrawReplayGpuTests.cpp src/plugin/DrawReplay.cpp
        src/core/d3d11/ShaderReflect.cpp src/core/vr/ScreenMatrix.cpp
        src/core/Hook.cpp src/core/Ini.cpp src/core/Log.cpp)
    target_include_directories(mevr-draw-replay-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_link_libraries(mevr-draw-replay-tests PRIVATE mevr-minhook-private d3d11 d3dcompiler)
    target_compile_definitions(mevr-draw-replay-tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
    target_compile_options(mevr-draw-replay-tests PRIVATE /W4 /WX /permissive- /utf-8 /Zc:__cplusplus)
    add_dependencies(mevr-tests mevr-draw-replay-tests)
    add_test(NAME mevr-draw-replay COMMAND mevr-draw-replay-tests)
    add_executable(mevr-motion-blur-guard-tests tests/MotionBlurGuardTests.cpp src/core/Ini.cpp)
    target_include_directories(mevr-motion-blur-guard-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_link_libraries(mevr-motion-blur-guard-tests PRIVATE OpenXR::headers)
    target_compile_definitions(mevr-motion-blur-guard-tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
    target_compile_options(mevr-motion-blur-guard-tests PRIVATE /W4 /WX /permissive- /utf-8 /Zc:__cplusplus)
    add_dependencies(mevr-tests mevr-motion-blur-guard-tests)
    add_test(NAME mevr-motion-blur-guard COMMAND mevr-motion-blur-guard-tests)
    # Same detour/health tests, compiled against ME3's independently verified seven-pair adapter.
    add_executable(mevr-le3-motion-blur-guard-tests tests/MotionBlurGuardTests.cpp src/core/Ini.cpp)
    target_include_directories(mevr-le3-motion-blur-guard-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_link_libraries(mevr-le3-motion-blur-guard-tests PRIVATE OpenXR::headers)
    target_compile_definitions(mevr-le3-motion-blur-guard-tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN MEVR_GAME_LE3)
    target_compile_options(mevr-le3-motion-blur-guard-tests PRIVATE /W4 /WX /permissive- /utf-8 /Zc:__cplusplus)
    add_dependencies(mevr-tests mevr-le3-motion-blur-guard-tests)
    add_test(NAME mevr-le3-motion-blur-guard COMMAND mevr-le3-motion-blur-guard-tests)

    add_executable(mevr-le2-motion-blur-guard-tests tests/MotionBlurGuardTests.cpp src/core/Ini.cpp)
    target_include_directories(mevr-le2-motion-blur-guard-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_link_libraries(mevr-le2-motion-blur-guard-tests PRIVATE OpenXR::headers)
    target_compile_definitions(mevr-le2-motion-blur-guard-tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN MEVR_GAME_LE2)
    target_compile_options(mevr-le2-motion-blur-guard-tests PRIVATE /W4 /WX /permissive- /utf-8 /Zc:__cplusplus)
    add_dependencies(mevr-tests mevr-le2-motion-blur-guard-tests)
    add_test(NAME mevr-le2-motion-blur-guard COMMAND mevr-le2-motion-blur-guard-tests)
    # plugin/RenderLevers finds its addresses by row name in engine/Addresses.hpp: the names it asks for against all three tables.
    add_executable(mevr-render-levers-table-tests tests/RenderLeversTableTests.cpp)
    target_include_directories(mevr-render-levers-table-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_compile_definitions(mevr-render-levers-table-tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
    target_compile_options(mevr-render-levers-table-tests PRIVATE /W4 /WX /permissive- /utf-8 /Zc:__cplusplus)
    add_dependencies(mevr-tests mevr-render-levers-table-tests)
    add_test(NAME mevr-render-levers-table COMMAND mevr-render-levers-table-tests)
    # The sequels' life-size stereo render side (src/halcyon/MevrMetricView.h, GPL): the latch, the submit's plan, mode 2's
    # containment (research/30 section 9.5).
    add_executable(mevr-metric-view-tests tests/MetricViewTests.cpp)
    target_include_directories(mevr-metric-view-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_compile_definitions(mevr-metric-view-tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
    target_compile_options(mevr-metric-view-tests PRIVATE /W4 /WX /permissive- /utf-8 /Zc:__cplusplus)
    add_dependencies(mevr-tests mevr-metric-view-tests)
    add_test(NAME mevr-metric-view COMMAND mevr-metric-view-tests)
    # The same, compiled as each sequel: its layout, lever defaults and verified groups pinned (and ME3's command gate row).
    foreach(game LE2 LE3)
        string(TOLOWER ${game} gameLower)
        add_executable(mevr-${gameLower}-render-levers-table-tests tests/RenderLeversTableTests.cpp)
        target_include_directories(mevr-${gameLower}-render-levers-table-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
        target_compile_definitions(mevr-${gameLower}-render-levers-table-tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN
            MEVR_GAME_${game})
        target_compile_options(mevr-${gameLower}-render-levers-table-tests PRIVATE /W4 /WX /permissive- /utf-8
            /Zc:__cplusplus)
        add_dependencies(mevr-tests mevr-${gameLower}-render-levers-table-tests)
        add_test(NAME mevr-${gameLower}-render-levers-table COMMAND mevr-${gameLower}-render-levers-table-tests)
    endforeach()
    add_executable(mevr-system-settings-tests tests/SystemSettingsTests.cpp src/core/Ini.cpp)
    target_include_directories(mevr-system-settings-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_link_libraries(mevr-system-settings-tests PRIVATE OpenXR::headers)
    target_compile_definitions(mevr-system-settings-tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN MEVR_GAME_LE1)
    target_compile_options(mevr-system-settings-tests PRIVATE /W4 /WX /permissive- /utf-8 /Zc:__cplusplus)
    add_dependencies(mevr-tests mevr-system-settings-tests)
    add_test(NAME mevr-system-settings COMMAND mevr-system-settings-tests)
    # The same compiled as each sequel: its built-in values (dynamic shadows on: engine::adapter::kVrDynamicShadows), the
    # character-shadow rule without a replay, ME2's held new level.
    foreach(game LE2 LE3)
        string(TOLOWER ${game} gameLower)
        add_executable(mevr-${gameLower}-system-settings-tests tests/SystemSettingsTests.cpp src/core/Ini.cpp)
        target_include_directories(mevr-${gameLower}-system-settings-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
        target_link_libraries(mevr-${gameLower}-system-settings-tests PRIVATE OpenXR::headers)
        target_compile_definitions(mevr-${gameLower}-system-settings-tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN
            MEVR_GAME_${game})
        target_compile_options(mevr-${gameLower}-system-settings-tests PRIVATE /W4 /WX /permissive- /utf-8
            /Zc:__cplusplus)
        add_dependencies(mevr-tests mevr-${gameLower}-system-settings-tests)
        add_test(NAME mevr-${gameLower}-system-settings COMMAND mevr-${gameLower}-system-settings-tests)
    endforeach()
    add_executable(mevr-hand-targets-tests tests/HandTargetsTests.cpp
        src/engine/XrToUnreal.cpp src/core/ik/Rigid.cpp src/core/ik/Ik.cpp src/core/ik/BodyFollow.cpp)
    target_include_directories(mevr-hand-targets-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_link_libraries(mevr-hand-targets-tests PRIVATE OpenXR::headers)
    target_compile_definitions(mevr-hand-targets-tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
    target_compile_options(mevr-hand-targets-tests PRIVATE /W4 /WX /permissive- /utf-8 /Zc:__cplusplus)
    add_dependencies(mevr-tests mevr-hand-targets-tests)
    add_test(NAME mevr-hand-targets COMMAND mevr-hand-targets-tests)
    add_executable(mevr-floor-lock-host-tests tests/FloorLockHostTests.cpp
        src/core/Ini.cpp src/core/vr/FloorLock.cpp src/core/vr/HostView.cpp src/core/vr/Calibration.cpp)
    target_include_directories(mevr-floor-lock-host-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_link_libraries(mevr-floor-lock-host-tests PRIVATE OpenXR::headers)
    target_compile_definitions(mevr-floor-lock-host-tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
    target_compile_options(mevr-floor-lock-host-tests PRIVATE /W4 /WX /permissive- /utf-8 /Zc:__cplusplus)
    add_dependencies(mevr-tests mevr-floor-lock-host-tests)
    add_test(NAME mevr-floor-lock-host COMMAND mevr-floor-lock-host-tests)
    foreach(selection_game IN ITEMS LE1 LE2 LE3)
        add_executable(mevr-selection-gaze-${selection_game}-tests tests/SelectionGazeTests.cpp)
        target_include_directories(mevr-selection-gaze-${selection_game}-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
        target_compile_definitions(mevr-selection-gaze-${selection_game}-tests PRIVATE
            MEVR_GAME_${selection_game} NOMINMAX WIN32_LEAN_AND_MEAN)
        target_compile_options(mevr-selection-gaze-${selection_game}-tests PRIVATE /W4 /WX /permissive- /utf-8 /Zc:__cplusplus)
        add_dependencies(mevr-tests mevr-selection-gaze-${selection_game}-tests)
        add_test(NAME mevr-selection-gaze-${selection_game} COMMAND mevr-selection-gaze-${selection_game}-tests)
    endforeach()
    # plugin/PadMerge (both hosts' pad mapping with the mod's flags) against LE1's merge before the move, and its rules.
    add_executable(mevr-pad-merge-tests tests/PadMergeTests.cpp src/plugin/PadMerge.cpp src/game/GamepadMapping.cpp
        src/core/vr/Controllers.cpp src/core/vr/Comfort.cpp src/core/Log.cpp)
    target_include_directories(mevr-pad-merge-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_link_libraries(mevr-pad-merge-tests PRIVATE OpenXR::headers)
    target_compile_definitions(mevr-pad-merge-tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
    target_compile_options(mevr-pad-merge-tests PRIVATE /W4 /WX /permissive- /utf-8 /Zc:__cplusplus)
    add_dependencies(mevr-tests mevr-pad-merge-tests)
    add_test(NAME mevr-pad-merge COMMAND mevr-pad-merge-tests)
    add_executable(mevr-quest-pacing-host-tests tests/QuestPacingHostTests.cpp
        src/plugin/QuestPacing.cpp src/core/vr/QuestPacing.cpp src/core/Ini.cpp src/core/vr/TestRequest.cpp)
    target_include_directories(mevr-quest-pacing-host-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(mevr-quest-pacing-host-tests PRIVATE OpenXR::headers)
    target_compile_definitions(mevr-quest-pacing-host-tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
    target_compile_options(mevr-quest-pacing-host-tests PRIVATE /W4 /WX /permissive- /utf-8 /Zc:__cplusplus)
    add_dependencies(mevr-tests mevr-quest-pacing-host-tests)
    foreach(pacing_case no-headset unsupported refresh cycle single-rate rejected stop-restore performance perf-unsupported psvr2-auto
            early-auto-le1 early-auto-sequel early-forced)
        add_test(NAME mevr-quest-pacing-${pacing_case} COMMAND mevr-quest-pacing-host-tests ${pacing_case})
    endforeach()
    # Every `k...Rva = 0x...` constant in src/ is in our RVA table (engine/Addresses.hpp, research/34 stage 4).
    find_package(Python3 COMPONENTS Interpreter)
    if (Python3_Interpreter_FOUND)
        add_test(NAME mevr-perf-probe COMMAND Python3::Interpreter -I ${CMAKE_CURRENT_SOURCE_DIR}/tests/PerfProbeTests.py)
        # The LE1 save reader/writer (tools/le1-save.py, research/59 "The launcher"), over synthetic saves.
        add_test(NAME mevr-le1-save COMMAND Python3::Interpreter -I ${CMAKE_CURRENT_SOURCE_DIR}/tests/Le1SaveTests.py)
        # LE2 save preparation, protected fake-install lifecycle and evidence integrity.
        add_test(NAME mevr-le2-save COMMAND Python3::Interpreter -I ${CMAKE_CURRENT_SOURCE_DIR}/tests/Le2SaveTests.py)
        # The story beats shared by the save tools (tools/plot_beats.py: rewind, plot names, hand edits).
        add_test(NAME mevr-plot-beats COMMAND Python3::Interpreter -I ${CMAKE_CURRENT_SOURCE_DIR}/tests/PlotBeatsTests.py)
        # The owner's scene trails replayed through the root lock (tools/scene-trail-replay.py).
        add_test(NAME mevr-scene-trail-replay COMMAND Python3::Interpreter -I ${CMAKE_CURRENT_SOURCE_DIR}/tests/SceneTrailReplayTests.py)
        add_test(NAME mevr-le3-save COMMAND Python3::Interpreter -I ${CMAKE_CURRENT_SOURCE_DIR}/tests/Le3SaveTests.py)
        # The QA combinations (tools/qa-combos, research/88): the sequels' re-encoder, the spec, the save adapters, the check.
        add_test(NAME mevr-qa-combos COMMAND Python3::Interpreter -I ${CMAKE_CURRENT_SOURCE_DIR}/tests/QaComboTests.py)
        add_test(NAME mevr-le2-session COMMAND Python3::Interpreter -I ${CMAKE_CURRENT_SOURCE_DIR}/tools/qa-le2/test-session.py)
        add_test(NAME mevr-le2-scenario COMMAND Python3::Interpreter -I ${CMAKE_CURRENT_SOURCE_DIR}/tools/qa-le2/test-scenario.py)
        add_test(NAME mevr-le2-oracle COMMAND Python3::Interpreter -I ${CMAKE_CURRENT_SOURCE_DIR}/tools/qa-le2/test-oracle.py)
        add_test(NAME mevr-le2-workflow COMMAND Python3::Interpreter -I ${CMAKE_CURRENT_SOURCE_DIR}/tools/qa-le2/test-workflow.py)
        add_test(NAME mevr-le2-variants COMMAND Python3::Interpreter -I ${CMAKE_CURRENT_SOURCE_DIR}/tools/qa-le2/test-variants.py)
        add_test(NAME mevr-le2-story-review COMMAND Python3::Interpreter -I ${CMAKE_CURRENT_SOURCE_DIR}/tools/qa-le2/test-story-review.py)
        add_test(NAME mevr-le2-observe COMMAND Python3::Interpreter -I ${CMAKE_CURRENT_SOURCE_DIR}/tools/qa-le2/test-observe.py)
        add_test(NAME mevr-le2-capture COMMAND Python3::Interpreter -I ${CMAKE_CURRENT_SOURCE_DIR}/tools/qa-le2/test-capture.py)
        set_tests_properties(mevr-le2-capture PROPERTIES TIMEOUT 30)
        add_test(NAME mevr-le2-launch COMMAND Python3::Interpreter -I ${CMAKE_CURRENT_SOURCE_DIR}/tools/qa-le2/test-launch.py)
        add_test(NAME mevr-le2-control-client COMMAND Python3::Interpreter -I ${CMAKE_CURRENT_SOURCE_DIR}/tools/qa-le2/test-control.py)
        add_test(NAME mevr-le2-export-state COMMAND Python3::Interpreter -I ${CMAKE_CURRENT_SOURCE_DIR}/tools/qa-le2/test-export-state.py)
        add_test(NAME mevr-le2-save-evidence COMMAND Python3::Interpreter -I ${CMAKE_CURRENT_SOURCE_DIR}/tools/qa-le2/test-save-evidence.py)
        # These start dozens of processes each (the C++ codec per frame): 5-16 s on a quiet machine, up to 60 s under a parallel build
        # and another session's game (2026-11-29: the client timed out at 60 s, export-state took 55 s, save-evidence 52 s), so their
        # timeouts leave room for a loaded machine (lane TOOLS1).
        set_tests_properties(mevr-le2-save-evidence PROPERTIES
            ENVIRONMENT "LE2_CONTROL_CPP=$<TARGET_FILE:mevr-le2-control-codec-tests>" TIMEOUT 240)
        set_tests_properties(mevr-le2-export-state PROPERTIES
            ENVIRONMENT "LE2_CONTROL_CPP=$<TARGET_FILE:mevr-le2-control-codec-tests>" TIMEOUT 240)
        set_tests_properties(mevr-le2-control-client PROPERTIES
            ENVIRONMENT "LE2_CONTROL_CPP=$<TARGET_FILE:mevr-le2-control-codec-tests>")
        add_test(NAME mevr-le2-control-attach COMMAND Python3::Interpreter -I ${CMAKE_CURRENT_SOURCE_DIR}/tools/qa-le2/test-control-attach.py)
        add_test(NAME mevr-le2-control-negative COMMAND Python3::Interpreter -I ${CMAKE_CURRENT_SOURCE_DIR}/tools/qa-le2/test-control-negative.py)
        set_tests_properties(mevr-le2-launch mevr-le2-control-client mevr-le2-control-attach PROPERTIES TIMEOUT 240)
        add_test(NAME mevr-le2-control-producer-smoke COMMAND Python3::Interpreter -B
            ${CMAKE_CURRENT_SOURCE_DIR}/tests/le2-control/ProducerSmoke.py $<TARGET_FILE:mevr-le2-control-host-tests>)
        set_tests_properties(mevr-le2-control-producer-smoke PROPERTIES TIMEOUT 45)
        # The conversation sweep's predictions, work list and judge (tools/conversation-sweep.py, research/69), over a
        # synthetic scan.
        add_test(NAME mevr-conversation-sweep COMMAND Python3::Interpreter -I ${CMAKE_CURRENT_SOURCE_DIR}/tests/ConversationSweepTests.py)
        # The hands census's rule (tools/hands-census.py, research/74): which scripted scenes have Shepard's hands acting, over
        # synthetic scenes.
        add_test(NAME mevr-hands-census COMMAND Python3::Interpreter -I ${CMAKE_CURRENT_SOURCE_DIR}/tests/HandsCensusTests.py)
        add_test(NAME mevr-scene-action-table COMMAND Python3::Interpreter -I ${CMAKE_CURRENT_SOURCE_DIR}/tests/SceneActionTableTests.py)
        # The scenes where someone acts on Shepard (tools/acted-on-scenes.py, research/76 section 9), over synthetic scenes.
        add_test(NAME mevr-acted-on-table COMMAND Python3::Interpreter -I ${CMAKE_CURRENT_SOURCE_DIR}/tests/ActedOnTableTests.py)
        # The rules over first-person scenes' stance records (tools/scene_audit.py, research/69 "Auditing scenes by rule").
        add_test(NAME mevr-scene-audit COMMAND Python3::Interpreter -I ${CMAKE_CURRENT_SOURCE_DIR}/tests/SceneAuditTests.py)
        add_test(NAME mevr-scene-gaze COMMAND Python3::Interpreter -I ${CMAKE_CURRENT_SOURCE_DIR}/tests/SceneGazeTests.py)
        add_test(NAME mevr-scene-goal COMMAND Python3::Interpreter -I ${CMAKE_CURRENT_SOURCE_DIR}/tests/SceneGoalTests.py)
        # The continuity census (tools/pose-census.py, research/103): the pops a line's poses and facings predict, over synthetic
        # lines, and the calibration's log and trail-ring readers.
        add_test(NAME mevr-pose-census COMMAND Python3::Interpreter -I ${CMAKE_CURRENT_SOURCE_DIR}/tests/PoseCensusTests.py)
        # Stage once offline (tools/stage-once-plan.py, lane STAGE1): the space, a shuffle dropped, a real move and its new home, the
        # squad never moved for distance alone, the facings of another place.
        add_test(NAME mevr-stage-once-plan COMMAND Python3::Interpreter -I ${CMAKE_CURRENT_SOURCE_DIR}/tests/StageOncePlanTests.py)
        # How a conversation flows (tools/scene-flow.py, research/110 section 11): the cover picks through a hub wheel, a plan's
        # rank toward a target line, a line behind another start, the picks inferred from a trail, predicted walk-ins judged.
        add_test(NAME mevr-scene-flow COMMAND Python3::Interpreter -I ${CMAKE_CURRENT_SOURCE_DIR}/tests/SceneFlowTests.py)
        # A canary for every one of those rules, per game (tools/scene_canaries.py over tools/scene-audit-canaries.json, lane RULES1):
        # a rule added without its row, or a row naming a canary the sets lack, fails it.
        add_test(NAME mevr-scene-canaries COMMAND Python3::Interpreter -I ${CMAKE_CURRENT_SOURCE_DIR}/tests/SceneCanariesTests.py)
        # The sequels' scene census (tools/sequel-scene-census.py, research/97 and 96): ME1's kinds and verdicts, what holds the player
        # still, and where the drawn scene stands from where the player engages.
        add_test(NAME mevr-sequel-scene-census COMMAND Python3::Interpreter -I ${CMAKE_CURRENT_SOURCE_DIR}/tests/SequelSceneCensusTests.py)
        # Any scene on demand (tools/scene-reach.py, research/99): the nav graph's walk up, the start a player reaches, the arrival.
        add_test(NAME mevr-scene-reach COMMAND Python3::Interpreter -I ${CMAKE_CURRENT_SOURCE_DIR}/tests/SceneReachTests.py)
        # The scene sweep's sample and report (tools/scene-sweep.py, research/114): the strata and the budget, ME1's plan cut to the
        # sample, a made-up run's plays judged per kind, what varied from play to play, the reach failures apart, the eye check.
        add_test(NAME mevr-scene-sweep COMMAND Python3::Interpreter -I ${CMAKE_CURRENT_SOURCE_DIR}/tests/SceneSweepTests.py)
        # The scene tools' durable home (tools/scene_data.py, 2026-12-11): paths, the runner's history kept, the rebuild's order.
        add_test(NAME mevr-scene-data COMMAND Python3::Interpreter -I ${CMAKE_CURRENT_SOURCE_DIR}/tests/SceneDataTests.py)
        # The judge before and after a change over the recorded plays (tools/scene-rejudge.py, 2026-12-12): its self-test.
        add_test(NAME mevr-scene-rejudge COMMAND Python3::Interpreter -I ${CMAKE_CURRENT_SOURCE_DIR}/tools/scene-rejudge.py self-test)
        add_test(NAME mevr-session-ledger COMMAND Python3::Interpreter -I ${CMAKE_CURRENT_SOURCE_DIR}/tests/SessionLedgerTests.py)
        # The scoreboard by distinct scene (tools/scene-scoreboard.py): playable, clean, the light's markers.
        add_test(NAME mevr-scene-scoreboard COMMAND Python3::Interpreter -I ${CMAKE_CURRENT_SOURCE_DIR}/tests/SceneScoreboardTests.py)
        add_test(NAME mevr-scene-addressee COMMAND Python3::Interpreter -I ${CMAKE_CURRENT_SOURCE_DIR}/tests/SceneAddresseeTests.py)
        # Which scene checks a change calls for (tools/scene-select.py, research/114 section 9): each path's class, a game's checks.
        add_test(NAME mevr-scene-select COMMAND Python3::Interpreter -I ${CMAKE_CURRENT_SOURCE_DIR}/tests/SceneSelectTests.py)
        # How much dialogue is seen in first person (tools/scene-coverage.py, research/114 section 10) over made-up log lines.
        add_test(NAME mevr-scene-coverage COMMAND Python3::Interpreter -I ${CMAKE_CURRENT_SOURCE_DIR}/tests/SceneCoverageTests.py)
        # The headset tour's stop list and summary (tools/headset-tour.py, research/113) over made-up routes, results and verdicts.
        add_test(NAME mevr-headset-tour COMMAND Python3::Interpreter -I ${CMAKE_CURRENT_SOURCE_DIR}/tools/headset-tour.py self-test)
        # The known bad signs in a play session's log (tools/session-judge.py, lane SMOKE), over synthetic lines in the mod's wording.
        add_test(NAME mevr-session-judge COMMAND Python3::Interpreter -I ${CMAKE_CURRENT_SOURCE_DIR}/tests/SessionJudgeTests.py)
        # tools/land-on-main.py (deletions, renames, the main checkout's own edits, the roll-back) in scratch repositories.
        add_test(NAME mevr-land-on-main COMMAND Python3::Interpreter -I ${CMAKE_CURRENT_SOURCE_DIR}/tests/LandOnMainTests.py)
        # The agents' Claude Code hooks (tools/hooks/guard.py and rules.json, research/93): each deny row and hint row.
        add_test(NAME mevr-hook-guard COMMAND Python3::Interpreter -I ${CMAKE_CURRENT_SOURCE_DIR}/tests/HookGuardTests.py)
        # CLAUDE.md within its size budget, and its map of docs/systems true (tools/check-claude-md.py, 2026-11-27).
        add_test(NAME mevr-claude-md COMMAND Python3::Interpreter -I ${CMAKE_CURRENT_SOURCE_DIR}/tools/check-claude-md.py
            ${CMAKE_CURRENT_SOURCE_DIR})
        # The audit report's picture checks (tools/audit-report.py, research/69 "Obvious bugs, measured"), on made-up snapshots.
        add_test(NAME mevr-audit-report COMMAND Python3::Interpreter -I ${CMAKE_CURRENT_SOURCE_DIR}/tests/AuditReportTests.py)
        # The one-eye picture check (tools/eye-pair-check.py, research/112) on made-up eye snapshots: a stable pair, one eye
        # alternating, a swapped frame, a patch in one eye only, a dark eye, a head move dropped, a moving one-eye quad.
        add_test(NAME mevr-eye-pair-check COMMAND Python3::Interpreter -I ${CMAKE_CURRENT_SOURCE_DIR}/tests/EyePairCheckTests.py)
        # No log line's JSON keys that differ only in case (tools/check-json-key-case.py): PowerShell 5.1 can't read such a line
        # (2026-12-03: every ME1 scene's live audit dropped by walkInGuards/walkInGuardS).
        add_test(NAME mevr-json-key-case COMMAND Python3::Interpreter -I ${CMAKE_CURRENT_SOURCE_DIR}/tools/check-json-key-case.py)
        add_test(NAME mevr-rva-table COMMAND Python3::Interpreter -I ${CMAKE_CURRENT_SOURCE_DIR}/tools/check-rva-table.py
            ${CMAKE_CURRENT_SOURCE_DIR})
        # core/Hook's private MinHook exports only renamed names (src/core/MinHookPrivate.h), apart from Halcyon's.
        add_test(NAME mevr-minhook-private COMMAND Python3::Interpreter -I
            ${CMAKE_CURRENT_SOURCE_DIR}/tools/check-minhook-private.py $<TARGET_FILE:mevr-minhook-private>)
        # The knowledge bundle (docs/knowledge, Open Knowledge Format): a typed frontmatter on every concept, complete
        # indexes, resolving links, dated log headings (docs/knowledge/how-to-write.md).
        add_test(NAME mevr-okf COMMAND Python3::Interpreter -I ${CMAKE_CURRENT_SOURCE_DIR}/tools/check-okf.py
            ${CMAKE_CURRENT_SOURCE_DIR}/docs/knowledge)
        # The trilogy parity ledger's generated facts (docs/trilogy-parity-ledger.md, .json): each game's host files,
        # services, module gates and MevrBridge seams as the sources say. A change to any fails it until
        # `python tools/parity-ledger.py --write` and a look at the ledger rows it touches.
        add_test(NAME mevr-parity-ledger COMMAND Python3::Interpreter -I ${CMAKE_CURRENT_SOURCE_DIR}/tools/parity-ledger.py
            --check)
    endif ()
    # The installed build kept and put back around a test run's deploy (tools/installed-build.ps1, used by
    # tools/fake-headset-session.ps1; 2026-11-28), on a made-up ASI folder.
    add_test(NAME mevr-installed-build COMMAND powershell -NoProfile -ExecutionPolicy Bypass
        -File ${CMAKE_CURRENT_SOURCE_DIR}/tests/InstalledBuildTests.ps1)
    add_test(NAME mevr-scene-plot-start COMMAND powershell -NoProfile -ExecutionPolicy Bypass
        -File ${CMAKE_CURRENT_SOURCE_DIR}/tests/PlotStartTests.ps1)
    # Publishing a release (tools/publish-release.ps1, used by release.yml): the pinned add-ons before the code, nothing
    # published replaced or deleted; against a made-up GitHub (a function named gh), no network.
    add_test(NAME mevr-publish-release COMMAND powershell -NoProfile -ExecutionPolicy Bypass
        -File ${CMAKE_CURRENT_SOURCE_DIR}/tests/PublishReleaseTests.ps1)
    # Every PowerShell script parses (two parse errors reached main on 2026-12-05, research/119).
    add_test(NAME mevr-ps1-parse COMMAND powershell -NoProfile -ExecutionPolicy Bypass
        -File ${CMAKE_CURRENT_SOURCE_DIR}/tools/check-ps1-parse.ps1)

    # Our ASI loader in a tiny host process (tools/loader-test, research/33): a folder like the game's Win64 with our
    # bink2w64.dll, a stand-in bink2w64_original.dll (the same 79 export names) and a test ASI built against
    # LExSDKv2's own SPI header; the host checks the forwarders, the attach, FindPattern and the hooks. Skipped without
    # the submodule (a source build of the release).
    if (MEVR_HAVE_LESDK_SPI)
    set(loader_test_dir ${CMAKE_BINARY_DIR}/loader-test/$<CONFIG>)
    add_library(mevr-loader-test-original SHARED tools/loader-test/TestOriginal.cpp tools/loader-test/TestOriginal.def)
    set_target_properties(mevr-loader-test-original PROPERTIES OUTPUT_NAME bink2w64_original RUNTIME_OUTPUT_DIRECTORY ${loader_test_dir})
    target_compile_options(mevr-loader-test-original PRIVATE /W4 /WX /utf-8)
    add_library(mevr-loader-test-asi SHARED tools/loader-test/TestAsi.cpp)
    set_target_properties(mevr-loader-test-asi PROPERTIES OUTPUT_NAME MEVRLoaderTest SUFFIX ".asi" RUNTIME_OUTPUT_DIRECTORY ${loader_test_dir}/ASI)
    target_include_directories(mevr-loader-test-asi PRIVATE external/LExSDKv2/External)
    target_compile_options(mevr-loader-test-asi PRIVATE /W4 /WX /permissive /utf-8)  # the SDK's macros need /permissive, as for our ASI
    add_executable(mevr-loader-test tools/loader-test/Main.cpp)
    set_target_properties(mevr-loader-test PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${loader_test_dir})
    target_include_directories(mevr-loader-test PRIVATE external/LExSDKv2/External)
    target_compile_definitions(mevr-loader-test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
    target_compile_options(mevr-loader-test PRIVATE /W4 /WX /utf-8)
    target_link_options(mevr-loader-test PRIVATE /INCREMENTAL:NO)
    add_dependencies(mevr-loader-test MEVR-Loader mevr-loader-test-original mevr-loader-test-asi)
    add_custom_command(TARGET mevr-loader-test POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:MEVR-Loader> ${loader_test_dir}/bink2w64.dll
        VERBATIM)
    add_test(NAME mevr-loader COMMAND mevr-loader-test WORKING_DIRECTORY ${loader_test_dir})
    endif ()

    # A stand-in MassEffect1.exe with the real one's version number, for testing the setup on a fake game folder.
    add_executable(mevr-fake-game tools/setup/FakeGame.cpp tools/setup/FakeGame.rc)
    set_target_properties(mevr-fake-game PROPERTIES OUTPUT_NAME MassEffect1 RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/fake-game/$<CONFIG>)
    target_compile_options(mevr-fake-game PRIVATE /W4 /WX)
    # A stand-in for Mass Effect Modder's command line (MassEffectModderNoGui.exe): logs its calls, "unpacks" and
    # "installs" on a fake game, so the setup's texture-pack flow is tested without MEM (research/33 section 10).
    add_executable(mevr-fake-mem tools/setup/FakeMem.cpp)
    set_target_properties(mevr-fake-mem PROPERTIES OUTPUT_NAME MassEffectModderNoGui RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/fake-mem/$<CONFIG>)
    target_compile_definitions(mevr-fake-mem PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
    target_compile_options(mevr-fake-mem PRIVATE /W4 /WX /permissive- /utf-8)
    # A stand-in for the rigged bodies' builder (tools/rig's mevr-rig.exe bodies): writes small packages, their index and
    # bodies.json, so the setup's bodies step (install/Bodies) is tested on a fake game (TestBodies, test-fake-game.ps1).
    add_executable(mevr-fake-rig tools/setup/FakeRig.cpp)
    set_target_properties(mevr-fake-rig PROPERTIES OUTPUT_NAME mevr-rig RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/fake-rig/$<CONFIG>)
    target_compile_definitions(mevr-fake-rig PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
    target_compile_options(mevr-fake-rig PRIVATE /W4 /WX /permissive- /utf-8)
    add_dependencies(mevr-tests mevr-fake-rig)
    # MEVR Setup's web and MEM paths against a local server (tools/setup/test-network.py, research/33 section 10): the
    # update check's answers, MEM's download and unpacking, a texture pack's install and uninstall on a fake game, and
    # "Install after I quit". Nothing reaches the internet (--test-server); skipped without Python or the setup.
    if (MEVR_MAIN_MENU AND Python3_Interpreter_FOUND)
        add_test(NAME mevr-character-textures COMMAND Python3::Interpreter -I
            ${CMAKE_CURRENT_SOURCE_DIR}/tools/setup/test-character-textures.py --setup $<TARGET_FILE:MEVR-Setup>
            --fake-game $<TARGET_FILE:mevr-fake-game>)
        add_test(NAME mevr-setup-network COMMAND Python3::Interpreter -I ${CMAKE_CURRENT_SOURCE_DIR}/tools/setup/test-network.py
            --setup $<TARGET_FILE:MEVR-Setup> --fake-game $<TARGET_FILE:mevr-fake-game> --fake-mem $<TARGET_FILE:mevr-fake-mem>
            --repo ${CMAKE_CURRENT_SOURCE_DIR})
        set_tests_properties(mevr-setup-network PROPERTIES TIMEOUT 900)  # section 5 (the voice files) moves ~250 MB locally
        add_test(NAME mevr-setup-updates COMMAND Python3::Interpreter -I ${CMAKE_CURRENT_SOURCE_DIR}/tools/setup/test-updates.py
            --setup $<TARGET_FILE:MEVR-Setup> --fake-game $<TARGET_FILE:mevr-fake-game> --repo ${CMAKE_CURRENT_SOURCE_DIR})
        set_tests_properties(mevr-setup-updates PROPERTIES TIMEOUT 300)
    endif ()

    # The gun sights' look, offline (tools/sight-preview): the scope's picture with the host's own shader, the
    # reticles and the window ring, as PNGs from a ray-traced test scene.
    add_executable(mevr-sight-preview
        tools/sight-preview/Main.cpp
        src/core/PngFile.cpp
        src/core/vr/ImageConvert.cpp
        src/core/vr/LayerComposite.cpp
        src/core/vr/OverlayPlacement.cpp
        src/core/vr/SceneCaptureScope.hpp
        src/core/vr/ScopeCapture.cpp
        src/core/vr/ScopeArt.cpp
        src/core/vr/Sights.cpp
        src/plugin/SightPictures.cpp
    )
    target_include_directories(mevr-sight-preview PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_link_libraries(mevr-sight-preview PRIVATE OpenXR::headers windowscodecs ole32 d3d11 d3dcompiler)
    target_compile_definitions(mevr-sight-preview PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
    target_compile_options(mevr-sight-preview PRIVATE /W4 /WX /permissive- /utf-8 /Zc:__cplusplus)

    # The galaxy hologram, offline (tools/galaxy-preview, research/51 section 8): each map level for both eyes with the host's
    # own drawing code, as PNGs, and a stereo check (every star found in both images and triangulated back into the room).
    add_executable(mevr-galaxy-preview
        tools/galaxy-preview/Main.cpp
        src/core/Json.cpp
        src/core/PngFile.cpp
        src/core/vr/GalaxyHologram.cpp
        src/core/vr/OverlayPlacement.cpp
        src/plugin/GalaxyHologramDraw.cpp
    )
    target_include_directories(mevr-galaxy-preview PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src ${CMAKE_CURRENT_SOURCE_DIR}/third_party/imgui)
    target_link_libraries(mevr-galaxy-preview PRIVATE OpenXR::headers windowscodecs ole32 d3d11 d3dcompiler)
    target_compile_definitions(mevr-galaxy-preview PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
    target_compile_options(mevr-galaxy-preview PRIVATE /W4 /WX /permissive- /utf-8 /Zc:__cplusplus)

    # The cinema screen's floor and horizon, offline (tools/cinema-preview, research/52): both eyes as PNGs with the host's shader.
    add_executable(mevr-cinema-preview
        tools/cinema-preview/Main.cpp
        src/core/PngFile.cpp
        src/plugin/CinemaBackdropDraw.cpp
    )
    target_include_directories(mevr-cinema-preview PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_link_libraries(mevr-cinema-preview PRIVATE OpenXR::headers windowscodecs ole32 d3d11 d3dcompiler)
    target_compile_definitions(mevr-cinema-preview PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
    target_compile_options(mevr-cinema-preview PRIVATE /W4 /WX /permissive- /utf-8 /Zc:__cplusplus)

    # The scene predictor's geometry (tools/scene-predict, research/98, the scene ledger): the mod's own conversation rules
    # (core/vr/ConversationWorld) over scenes described offline from the game files; tools/scene-ledger.py drives it.
    add_executable(mevr-scene-predict
        tools/scene-predict/Main.cpp
        src/core/Json.cpp
        src/core/vr/ConversationWorld.cpp
        src/core/vr/SceneIntent.cpp
        src/core/vr/StageOnce.cpp
    )
    target_include_directories(mevr-scene-predict PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_link_libraries(mevr-scene-predict PRIVATE OpenXR::headers)
    target_compile_definitions(mevr-scene-predict PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
    target_compile_options(mevr-scene-predict PRIVATE /W4 /WX /permissive- /utf-8 /Zc:__cplusplus)
    if (Python3_Interpreter_FOUND)
        # The predictor on synthetic scenes, and the ledger's joins, rates and diff (tools/scene-ledger.py) on synthetic records.
        add_test(NAME mevr-scene-predict COMMAND Python3::Interpreter -I ${CMAKE_CURRENT_SOURCE_DIR}/tests/ScenePredictTests.py
            $<TARGET_FILE:mevr-scene-predict>)
        # The composition timeline (tools/scene-composition.py, research/115, the ledger's --composition): a re-stage, a walk, a
        # scene change, a matinee move, a join, an anchored rank and seat, the composition distance with and without the turn.
        add_test(NAME mevr-scene-composition COMMAND Python3::Interpreter -I ${CMAKE_CURRENT_SOURCE_DIR}/tests/SceneCompositionTests.py)
    endif ()

    # The power VFX, offline (tools/vfx-preview, research/86 section 9): the Biotic Charge dash drawn by the host's own renderer.
    add_executable(mevr-vfx-preview
        tools/vfx-preview/Main.cpp
        src/core/PngFile.cpp
        src/core/vr/VfxDash.cpp
        src/core/vr/VfxBolt.cpp
        src/core/vr/ArmShell.cpp
        src/core/ik/Rigid.cpp
        src/core/ik/Ik.cpp
        src/plugin/VfxDraw.cpp
        src/plugin/PowerIcons.cpp
        src/core/vr/PowerWheel.cpp
        src/core/gfx/Raster.cpp
        src/core/gfx/Swf.cpp
    )
    target_include_directories(mevr-vfx-preview PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_link_libraries(mevr-vfx-preview PRIVATE OpenXR::headers windowscodecs ole32 d3d11 d3dcompiler)
    target_compile_definitions(mevr-vfx-preview PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
    target_compile_options(mevr-vfx-preview PRIVATE /W4 /WX /permissive- /utf-8 /Zc:__cplusplus)
    # Also a test: the host's VFX shaders compile (a `bool const` in the HLSL failed them all in the game, 2026-12-01: b8014700).
    add_test(NAME mevr-vfx-shader COMMAND mevr-vfx-preview ${CMAKE_CURRENT_BINARY_DIR}/vfx-shader-check)

    # The Mako's lever and stick, offline (tools/mako-preview, research/46): PNGs with the host's own pixels.
    add_executable(mevr-mako-preview
        tools/mako-preview/Main.cpp
        src/core/PngFile.cpp
        src/core/vr/MakoControls.cpp
    )
    target_include_directories(mevr-mako-preview PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_link_libraries(mevr-mako-preview PRIVATE OpenXR::headers windowscodecs ole32)
    target_compile_definitions(mevr-mako-preview PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
    target_compile_options(mevr-mako-preview PRIVATE /W4 /WX /permissive- /utf-8 /Zc:__cplusplus)

    # Where a game thread's time goes, sampled from outside (tools/stack-sampler, research/22).
    add_executable(mevr-stack-sampler tools/stack-sampler/sampler.cpp)
    target_link_libraries(mevr-stack-sampler PRIVATE dbghelp winmm)
    target_compile_definitions(mevr-stack-sampler PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
    target_compile_options(mevr-stack-sampler PRIVATE /W4 /WX /permissive- /utf-8)

    # What the PC plays, recorded to a WAV (tools/audio-loopback, research/69 "The voices, placed"): the game's stereo
    # balance and level measured without ears (tools/audio-balance.py).
    add_executable(mevr-audio-loopback tools/audio-loopback/Main.cpp)
    target_link_libraries(mevr-audio-loopback PRIVATE ole32)
    target_compile_definitions(mevr-audio-loopback PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
    target_compile_options(mevr-audio-loopback PRIVATE /W4 /WX /permissive- /utf-8)

    # How many swapchains the active OpenXR runtime lets a session hold (tools/swapchain-probe, research/21 section 18).
    add_executable(mevr-swapchain-probe tools/swapchain-probe/Main.cpp)
    target_link_libraries(mevr-swapchain-probe PRIVATE OpenXR::openxr_loader d3d11 dxgi)
    target_compile_definitions(mevr-swapchain-probe PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
    target_compile_options(mevr-swapchain-probe PRIVATE /W4 /WX /permissive- /utf-8)
    if (TARGET mevr-ngx)   # `frames ... dlss`: DLSS Super Resolution on the probe's session device (research/78)
        target_link_libraries(mevr-swapchain-probe PRIVATE mevr-ngx)
        target_compile_definitions(mevr-swapchain-probe PRIVATE MEVR_PROBE_DLSS)
    endif ()

    # How an OpenXR runtime paces an app, with no game (tools/pace-probe, research/125): set CPU and GPU time a frame,
    # xrWaitFrame/xrEndFrame and the interval timed; the fake headset's gates A and B.
    add_executable(mevr-pace-probe tools/pace-probe/Main.cpp)
    target_link_libraries(mevr-pace-probe PRIVATE OpenXR::openxr_loader d3d11 dxgi d3dcompiler)
    target_compile_definitions(mevr-pace-probe PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
    target_compile_options(mevr-pace-probe PRIVATE /W4 /WX /permissive- /utf-8)

    # Our SteamVR fake headset (tools/fake-headset-driver, research/125): driver direct mode with a clock for a vsync, so
    # an unattended session holds 90 Hz. Built into <build>/mevrfake/ as a SteamVR driver folder (dev trees only, never
    # packaged); tools/fake-headset.ps1 -Driver mevrfake copies and registers it.
    add_library(mevr-fake-headset-driver SHARED
        tools/fake-headset-driver/Driver.cpp
        src/core/vr/FakeHeadset.cpp
        src/core/Json.cpp
    )
    set_target_properties(mevr-fake-headset-driver PROPERTIES OUTPUT_NAME driver_mevrfake)
    target_include_directories(mevr-fake-headset-driver PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src ${CMAKE_CURRENT_SOURCE_DIR}/third_party/openvr)
    target_link_libraries(mevr-fake-headset-driver PRIVATE d3d11 dxgi)
    target_compile_definitions(mevr-fake-headset-driver PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
    target_compile_options(mevr-fake-headset-driver PRIVATE /W4 /WX /permissive- /utf-8 /Zc:__cplusplus)
    set(mevrfake_dir ${CMAKE_BINARY_DIR}/mevrfake)
    # The driver folder, refreshed on every build of this target (a profile's edit alone relinks nothing).
    add_custom_target(mevr-fake-headset
        COMMAND ${CMAKE_COMMAND} -E make_directory ${mevrfake_dir}/bin/win64 ${mevrfake_dir}/resources/settings ${mevrfake_dir}/resources/profiles
        COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:mevr-fake-headset-driver> ${mevrfake_dir}/bin/win64/
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${CMAKE_CURRENT_SOURCE_DIR}/tools/fake-headset-driver/driver.vrdrivermanifest ${mevrfake_dir}/
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${CMAKE_CURRENT_SOURCE_DIR}/tools/fake-headset-driver/resources/settings/default.vrsettings ${mevrfake_dir}/resources/settings/
        COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_CURRENT_SOURCE_DIR}/tools/fake-headset-driver/profiles ${mevrfake_dir}/resources/profiles
        VERBATIM)
    add_dependencies(mevr-fake-headset mevr-fake-headset-driver)

    # Whether Virtual Desktop's LibOVR plays buffered haptics and honours a vibration's frequency (tools/vd-haptics-probe,
    # research/105): its public API only, with the headset connected through Virtual Desktop.
    add_executable(mevr-vd-haptics-probe tools/vd-haptics-probe/Main.cpp)
    target_link_libraries(mevr-vd-haptics-probe PRIVATE advapi32)
    target_compile_definitions(mevr-vd-haptics-probe PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
    target_compile_options(mevr-vd-haptics-probe PRIVATE /W4 /WX /permissive- /utf-8)

    # The colour correction, offline (tools/colour-preview, research/27): the shader (core/vr/Colour's prelude) on a
    # D3D11 device of its own, checked against the CPU reference, and the test strip through each preset as PNGs.
    # Also a test: the shader must match the CPU reference within one 8-bit step.
    add_executable(mevr-colour-preview
        tools/colour-preview/Main.cpp
        src/core/PngFile.cpp
        src/core/vr/Colour.cpp
        src/core/vr/ColourStrip.cpp
    )
    target_include_directories(mevr-colour-preview PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_link_libraries(mevr-colour-preview PRIVATE windowscodecs ole32 d3d11 d3dcompiler)
    target_compile_definitions(mevr-colour-preview PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
    target_compile_options(mevr-colour-preview PRIVATE /W4 /WX /permissive- /utf-8 /Zc:__cplusplus)
    add_test(NAME mevr-colour-shader COMMAND mevr-colour-preview --check)

    # The eye upscale, offline (tools/upscale-preview, research/32): FSR 1's EASU and RCAS from core/vr/Upscale's
    # shader text (the embedded AMD headers) on a D3D11 device of its own, over a synthetic test image, as PNGs
    # next to a bilinear scale of the same; --check (a ctest test) compiles them and checks what the output must
    # keep (flat stays flat, nothing beyond the source's range, sharper than bilinear); --bench times an eye.
    add_executable(mevr-upscale-preview
        tools/upscale-preview/Main.cpp
        src/core/PngFile.cpp
        src/core/vr/Colour.cpp
        src/core/vr/Upscale.cpp
        ${MEVR_FSR_EMBEDDED}
    )
    target_include_directories(mevr-upscale-preview PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_link_libraries(mevr-upscale-preview PRIVATE windowscodecs ole32 d3d11 d3dcompiler)
    target_compile_definitions(mevr-upscale-preview PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
    target_compile_options(mevr-upscale-preview PRIVATE /W4 /WX /permissive- /utf-8 /Zc:__cplusplus)
    add_test(NAME mevr-upscale-shader COMMAND mevr-upscale-preview --check)

    add_executable(mevr-motion-probe tools/motion-probe/Main.cpp tools/motion-probe/TemporalGuideCheck.cpp
        src/core/vr/ScreenMatrix.cpp src/core/vr/DepthLayer.cpp src/plugin/TemporalGuides.cpp src/core/Log.cpp)
    target_include_directories(mevr-motion-probe PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_link_libraries(mevr-motion-probe PRIVATE d3d11 d3dcompiler)
    target_compile_definitions(mevr-motion-probe PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
    target_compile_options(mevr-motion-probe PRIVATE /W4 /WX /permissive- /utf-8)
    add_test(NAME mevr-camera-motion COMMAND mevr-motion-probe --check)

    # The voice orders' recognizer (research/54): MEVR-Voice.dll, our C interface (src/voice/VoiceApi.h) over Moonshine
    # Voice's prebuilt static libraries (MIT; external/moonshine-voice, fetched by tools/fetch-voice.ps1; /MD release, MSVC
    # 14.40) and ONNX Runtime (MIT, its DLL copied next to ours). The host loads the DLL from ASIoice at run time, so a
    # build without the library is still complete: the game then has no voice. mevr-voice-bench times the models over WAV
    # files (step 2 of the research's plan). MEVR-Voice itself is defined above outside MEVR_BUILD_TESTS.
    if (MEVR_VOICE AND EXISTS "${MEVR_VOICE_SDK}/lib/moonshine.lib")
        add_executable(mevr-voice-bench
            tools/voice-bench/Main.cpp
            src/core/voice/Wav.cpp
        )
        target_include_directories(mevr-voice-bench PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src ${MEVR_VOICE_SDK}/include)
        target_link_libraries(mevr-voice-bench PRIVATE ${MEVR_VOICE_LIBS})
        target_compile_definitions(mevr-voice-bench PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
        target_compile_options(mevr-voice-bench PRIVATE /W4 /WX /permissive- /utf-8 /Zc:__cplusplus)
        add_dependencies(mevr-voice-bench MEVR-Voice)  # for onnxruntime.dll next to it
    endif ()

    # The model tier offline (research/54 step 6): core/voice/Llm loads llama.cpp's shared build (MIT; external/llama-cpp,
    # tools/fetch-voice.ps1 -Llm) by name at run time, so only its header is needed to build; the bench answers a dataset's
    # prompts under their grammars.
    set(MEVR_LLAMA_DIR "${CMAKE_CURRENT_SOURCE_DIR}/external/llama-cpp")
    if (EXISTS "${MEVR_LLAMA_DIR}/include/llama.h")
        add_executable(mevr-llm-bench
            tools/llm-bench/Main.cpp
            src/core/voice/Grammar.cpp
            src/core/voice/Llm.cpp
            src/core/vr/SquadContext.cpp
        )
        target_include_directories(mevr-llm-bench PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src ${MEVR_LLAMA_DIR}/include)
        target_compile_definitions(mevr-llm-bench PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
        target_compile_options(mevr-llm-bench PRIVATE /W4 /WX /permissive- /utf-8 /Zc:__cplusplus)
    endif ()

    # Thespian mode's matcher over every dialogue wheel of the game, offline (research/70): reads the cases
    # tools/thespian-census.py writes from the conversation scan's line dump.
    add_executable(mevr-thespian-bench
        tools/thespian-bench/Main.cpp
        src/core/voice/ScriptMatch.cpp
    )
    target_include_directories(mevr-thespian-bench PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_compile_definitions(mevr-thespian-bench PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
    target_compile_options(mevr-thespian-bench PRIVATE /W4 /WX /permissive- /utf-8 /Zc:__cplusplus)

    # The hair simulation over a generated clip, offline (tools/hair-bench, tools/motion/README.md): parameter sweeps.
    add_executable(mevr-hair-bench
        tools/hair-bench/Main.cpp
        src/core/Json.cpp
        src/core/ik/Clip.cpp
        src/core/ik/BodySpheres.cpp
        src/core/ik/HairChain.cpp
        src/core/ik/HandContact.cpp
        src/core/ik/Rigid.cpp
        src/core/ik/TwoHand.cpp
        src/core/ik/Ik.cpp
        src/core/ik/BoneNames.cpp
        src/core/ik/Jiggle.cpp
    )
    target_include_directories(mevr-hair-bench PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_compile_definitions(mevr-hair-bench PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
    target_compile_options(mevr-hair-bench PRIVATE /W4 /WX /permissive- /utf-8 /Zc:__cplusplus)

    # How far a hand collider set is from the model, offline (research/104 section 6, tools/contact-bench): reads
    # `mevr-rig contact probe`'s files.
    add_executable(mevr-contact-bench
        tools/contact-bench/Main.cpp
        src/core/Json.cpp
        src/core/ik/HandContact.cpp
        src/core/ik/ContactShapes.cpp
        src/core/ik/Rigid.cpp
        src/core/ik/Ik.cpp
        src/core/ik/BoneNames.cpp
    )
    target_include_directories(mevr-contact-bench PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_compile_definitions(mevr-contact-bench PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
    target_compile_options(mevr-contact-bench PRIVATE /W4 /WX /permissive- /utf-8 /Zc:__cplusplus)

    # Every program ctest runs, as one target: CI (.github/workflows) and tools/package-release.ps1 build it before ctest.
    # The loader too: mevr-tests installs the bink2w64.dll built next to it into its fake game.
    add_custom_target(mevr-test-programs)
    add_dependencies(mevr-test-programs mevr-motion-probe)
    add_dependencies(mevr-test-programs mevr-context-LE1-tests mevr-context-LE2-tests mevr-context-LE3-tests)
    add_dependencies(mevr-test-programs mevr-tests mevr-colour-preview mevr-upscale-preview MEVR-Loader mevr-fake-game mevr-fake-mem mevr-fake-rig)
    # The LE2 tests' programs (above): CI and package-release build only this target, so a test whose program isn't
    # listed here is "Not Run" there, and the Python tests that call one fail.
    add_dependencies(mevr-test-programs
        mevr-le2-string-output-tests mevr-le2-process-event-witness-tests mevr-le2-process-event-diagnostic-tests
        mevr-le2-console-input-tests mevr-le2-console-lifetime-tests mevr-le2-control-codec-tests mevr-le2-control-host-tests
        mevr-le2-diagnostic-tests le2-diagnostic-pad-tests le2-diagnostic-bridge-tests le2-input-control-tests)
    # Programs whose names the collector below doesn't match (ctest mevr-test-programs-listed names any other).
    foreach (program IN ITEMS mevr-scene-predict mevr-vfx-preview)
        if (TARGET ${program})
            add_dependencies(mevr-test-programs ${program})
        endif ()
    endforeach ()
    if (MEVR_MAIN_MENU)
        add_dependencies(mevr-test-programs MEVR-Setup)
    endif ()
    if (MEVR_HAVE_LESDK_SPI)
        add_dependencies(mevr-test-programs mevr-loader-test)
    endif ()

    if (MEVR_HALCYON)
        # The guided calibration's look, offline (tools/calibration-preview, research/25): the panel's screens, the
        # target board, the orbs and the check dot as PNGs, and eye views composited as the runtime shows them.
        add_executable(mevr-calibration-preview
            tools/calibration-preview/Main.cpp
            src/core/PngFile.cpp
            src/core/vr/Calibration.cpp
            src/core/vr/ImageConvert.cpp
            src/core/vr/LayerComposite.cpp
            src/plugin/CalibrationDraw.cpp
        )
        target_include_directories(mevr-calibration-preview PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
        target_link_libraries(mevr-calibration-preview PRIVATE halcyon-le1 OpenXR::headers windowscodecs ole32 d3d11)
        target_compile_definitions(mevr-calibration-preview PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
        target_compile_options(mevr-calibration-preview PRIVATE /W4 /WX /permissive- /utf-8 /Zc:__cplusplus)

        # The power wheel's look, offline (tools/power-wheel-preview, research/55): the wheel in its states, the hint card
        # and every icon as PNGs, drawn with the host's own code and glow, to set against the concept.
        add_executable(mevr-power-wheel-preview
            tools/power-wheel-preview/Main.cpp
            src/core/PngFile.cpp
            src/core/gfx/Raster.cpp
            src/core/gfx/Swf.cpp
            src/core/gfx/SwfFont.cpp
            src/core/vr/ImageConvert.cpp
            src/core/vr/PowerWheel.cpp
            src/core/vr/SquadPowerWheel.cpp
            src/core/vr/ArmOverlay.cpp
            src/plugin/Glow.cpp
            src/plugin/PowerIcons.cpp
            src/plugin/PowerWheelDraw.cpp
        )
        target_include_directories(mevr-power-wheel-preview PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
        target_link_libraries(mevr-power-wheel-preview PRIVATE halcyon-le1 OpenXR::headers windowscodecs ole32 d3d11 d3dcompiler)
        target_compile_definitions(mevr-power-wheel-preview PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
        target_compile_options(mevr-power-wheel-preview PRIVATE /W4 /WX /permissive- /utf-8 /Zc:__cplusplus)
    endif ()
endif ()

# The game's own UI art, locally (tools/gfx-dump, research/57 section 5): a GFx movie's exports, sprites, shapes and fonts; a
# character drawn to PNG (core/gfx/Raster), a nine-slice fit, a font rebuilt as TrueType (core/gfx/SwfFont) and a text
# sample FreeType renders from it. Reads the player's own files; never commit what it writes.
if (MEVR_BUILD_TESTS AND MEVR_MAIN_MENU)
    add_executable(mevr-gfx-dump
        tools/gfx-dump/Main.cpp
        src/core/PngFile.cpp
        src/core/gfx/Raster.cpp
        src/core/gfx/Swf.cpp
        src/core/gfx/SwfFont.cpp
    )
    target_include_directories(mevr-gfx-dump PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_link_libraries(mevr-gfx-dump PRIVATE freetype windowscodecs ole32)
    target_compile_definitions(mevr-gfx-dump PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
    target_compile_options(mevr-gfx-dump PRIVATE /W4 /WX /permissive- /utf-8 /Zc:__cplusplus)
endif ()

# The VR main menu's look, offline (tools/menu-preview, research/28): every section and state as PNGs, drawn with the
# host's own RmlUi setup, renderer, document and backdrop passes, plus the frame's CPU and GPU time.
if (MEVR_BUILD_TESTS AND MEVR_MAIN_MENU)
    add_executable(mevr-menu-preview
        tools/menu-preview/Main.cpp
        src/core/vr/OmniRail.cpp
        src/core/vr/Thespian.cpp
        src/core/voice/ScriptMatch.cpp
        src/core/vr/WorldUi.cpp
        src/core/vr/OverlayPlacement.cpp
        src/core/vr/GalaxyHologram.cpp
        src/core/vr/RenderTarget.cpp   # the sequels' Display rows (le2-section-display-*.png)
        src/core/PngFile.cpp
        src/plugin/RailArt.cpp
        src/core/gfx/Raster.cpp
        src/core/gfx/Swf.cpp
        src/core/gfx/SwfFont.cpp
    )
    # The generated headers: About shows this build's version and commit, as in the game.
    target_include_directories(mevr-menu-preview PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src ${MEVR_GENERATED_DIR})
    add_dependencies(mevr-menu-preview mevr-build-info)
    target_link_libraries(mevr-menu-preview PRIVATE mevr-menu OpenXR::headers windowscodecs ole32 d3d11)
    target_compile_definitions(mevr-menu-preview PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
    target_compile_options(mevr-menu-preview PRIVATE /W4 /WX /permissive- /utf-8 /Zc:__cplusplus)
endif ()

# Every test program is built by mevr-test-programs, which is all CI (.github/workflows) and tools/package-release.ps1
# build before ctest: a test whose program that target doesn't build is "Not Run" there (2026-11-14 and 11-16: tests
# added with their programs but not to the list above). So, at the end of the configure, every executable named
# *-test or *-tests in this directory and the folders under tests/ is added to it, whoever adds the next one.
if (TARGET mevr-test-programs)
    function(mevr_collect_test_programs dir)
        get_property(targets DIRECTORY "${dir}" PROPERTY BUILDSYSTEM_TARGETS)
        foreach (target IN LISTS targets)
            get_target_property(type ${target} TYPE)
            if (type STREQUAL "EXECUTABLE" AND target MATCHES "-tests?$")
                add_dependencies(mevr-test-programs ${target})
            endif ()
        endforeach ()
        get_property(subdirs DIRECTORY "${dir}" PROPERTY SUBDIRECTORIES)
        foreach (subdir IN LISTS subdirs)
            if (subdir MATCHES "^${CMAKE_CURRENT_SOURCE_DIR}/tests/")
                mevr_collect_test_programs("${subdir}")
            endif ()
        endforeach ()
    endfunction ()
    mevr_collect_test_programs("${CMAKE_CURRENT_SOURCE_DIR}")
    # And a test for any program the collector can't know (a *-preview or *-predict a test runs): every Release program
    # in CTestTestfile.cmake must be one mevr-test-programs builds (tools/check-test-programs.py; 2026-12-06).
    if (Python3_Interpreter_FOUND AND CMAKE_GENERATOR MATCHES "Visual Studio")
        add_test(NAME mevr-test-programs-listed COMMAND Python3::Interpreter -I
            ${CMAKE_CURRENT_SOURCE_DIR}/tools/check-test-programs.py ${CMAKE_BINARY_DIR})
    endif ()
endif ()
