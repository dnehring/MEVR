// SPDX-License-Identifier: MIT
// MEVR-Setup.exe (research/33): installs, tunes, repairs, uninstalls and launches the VR mod for Mass Effect 1 LE
// without ME3Tweaks Mod Manager. A Win32 window drawing our in-game menu's glass style with the same RmlUi, D3D11
// renderer, decorators, fonts and stylesheet (src/plugin/menu, assets/menu/main.rcss + setup.rml/.rcss); the work
// is src/install.
//
//   MEVR-Setup.exe                         the window
//   MEVR-Setup.exe --request [--wait-pid N] opened by the game after "Install after I quit": Optional content, once
//                                          the game has exited
//   MEVR-Setup.exe --game <folder>         a game folder of your choice (e.g. a fake one for testing)
//   MEVR-Setup.exe --preview <folder>      every page to PNGs, offline (no game, no window)
//   Command line (no window; --out <file> also writes the output there):
//     --status | --install [--quality headset|auto|performance|balanced|sharp|max|keep] [--dlss|--no-dlss]
//       [--neural-rendering|--no-neural-rendering] [--no-settings] [--ignore-version]
//     [--source Steam] [--keep-upstream (refuse instead of moving Halcyon's MELE-VR aside)] [--no-bodies (the moving bodies
//     aren't built)] | --uninstall [--keep-settings] [--remove-local-data] | --repair | --launch (the Launch button: SteamVR first when it's the runtime, then the game; for a
//     desktop shortcut) | --apply-settings [--quality q] | --restore-settings
//     | --report [--snapshot] [--perf] [--report-dir <folder>] [--local <folder>] [--from-game]  (the problem report's zip:
//       on the Desktop unless --report-dir; --local reads another %LOCALAPPDATA%\MEVR, for tests; --from-game: started by
//       the in-game menu, at background priority, its report.request's choices)
//     | --check-update [--repo <url>]  (the update check: GitHub's latest release against this version)
//     | --download-update (stage and verify only) | --apply-update (this package, settings preserved)
//     --finish-update --game <folder> --wait-pid <old setup pid>: the downloaded installer's automatic UI handoff.
//     | --steamvr-smoothing get|off|default [--app <key>] (SteamVR per-app override; one line, no game detection or window)
//     | --get-mem  (Mass Effect Modder's latest CLI build from its GitHub releases into %LOCALAPPDATA%\MEVR\tools, unpacked)
//     | --install-pack <id> --file <download>  (a texture pack through MEM, recorded, our recorded VR game settings again where
//       MEM wrote over them)
//     | --install-voice [--voice-small] [--voice-medium] [--no-voice-llm]  (the voice orders' files, install/Voice: downloaded,
//       checked, put in ASI\voice, recorded; the model's release from MEVR-Setup.ini's [Voice] keys, or --repo) | --remove-voice
//       | --check-voice [--deep]  (their sizes, or with --deep their SHA-256 sums)
//     | --build-bodies | --remove-bodies  (the moving bodies and hair, install/Bodies: built from the game's own files with
//       payload\rig's builder and put in, or taken out; Install builds them too unless --no-bodies)
//   with --game <folder> and --payload <folder> (default: payload\ next to the exe).
//   --for LE1|LE2|LE3: which of the Legendary Edition's three games the command (or the window) is about. Without it:
//     the game whose folder --game names (...\Game\ME2\Binaries\Win64: a game's own setup copy and its in-game Report say
//     it that way), else Mass Effect 1. Each game has its own install record; the window offers the sequels only when
//     MEVR-Setup.ini says so ([Setup] games, tools/package-release.ps1 -Games) or they are installed already.
//   --preview <folder> --request [--wait-pid N] [--game <folder>] [--out <file>]: the window's real start for "Install after I
//     quit" (the request file read and removed, the page, the wait for the game's exit) as PNGs and its state as text.
//   --test-server http://127.0.0.1:<port>: TESTS ONLY (research/33 section 10). Every web request goes to that local server
//     instead (https://api.github.com/x -> http://127.0.0.1:<port>/api.github.com/x); anything but http://127.0.0.1 or
//     https:// is refused. Never on by default.

#include "SetupApp.hpp"
#include "install/Bodies.hpp"
#include "install/CharacterTextures.hpp"
#include "install/Voice.hpp"
#include "install/SteamVrSettings.hpp"

#include "core/PngFile.hpp"
#include "install/Detect.hpp"
#include "install/GameSettings.hpp"
#include "core/Json.hpp"
#include "install/Http.hpp"
#include "install/NeuralRendering.hpp"
#include "install/Installer.hpp"
#include "install/Launch.hpp"
#include "install/Packs.hpp"
#include "install/Report.hpp"
#include "install/ReportMarks.hpp"
#include "install/Updates.hpp"
#include "plugin/menu/MenuBackdrop.hpp"
#include "plugin/menu/MenuRenderer.hpp"
#include "plugin/menu/MenuUi.hpp"

#include <RmlUi/Core.h>

#include <Windows.h>
#include <ShObjIdl.h>
#include <ShlObj.h>
#include <d3d11.h>
#include <dwmapi.h>
#include <dxgi1_2.h>
#include <shellapi.h>
#include <windowsx.h>
#include <wrl/client.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace {

using Microsoft::WRL::ComPtr;
namespace fs = std::filesystem;
namespace detect = mevr::install::detect;

constexpr int kWidthDp = 1280;
constexpr int kHeightDp = 800;

fs::path ExePath() {
    wchar_t path[MAX_PATH]{};
    GetModuleFileNameW(nullptr, path, MAX_PATH);
    return path;
}

// The first folder that exists: next to the exe (payload\<name>, <name>), else the repository's (a development build).
fs::path FindDir(fs::path const& exeDir, wchar_t const* name, wchar_t const* repoRelative) {
    std::error_code ec;
    for (fs::path const& candidate : {exeDir / L"payload" / name, exeDir / name}) {
        if (fs::is_directory(candidate, ec)) {
            return candidate;
        }
    }
    for (fs::path dir = exeDir; !dir.empty(); dir = dir.parent_path()) {
        if (fs::is_directory(dir / repoRelative, ec)) {
            return dir / repoRelative;
        }
        if (dir == dir.parent_path()) {
            break;
        }
    }
    return exeDir / name;
}

// ---- A stand-in for the game behind the glass: deep space, a nebula, a planet's limb, stars --------------------------
std::vector<std::uint32_t> SpaceScene(int size) {
    std::vector<std::uint32_t> px(static_cast<std::size_t>(size) * size);
    auto hash = [](std::uint32_t x) {
        x ^= x >> 16;
        x *= 0x7feb352dU;
        x ^= x >> 15;
        x *= 0x846ca68bU;
        x ^= x >> 16;
        return x;
    };
    auto glow = [](float x, float y, float cx, float cy, float rx, float ry) {
        float const dx = (x - cx) / rx;
        float const dy = (y - cy) / ry;
        return std::max(0.0f, 1.0f - std::sqrt(dx * dx + dy * dy));
    };
    for (int y = 0; y < size; ++y) {
        for (int x = 0; x < size; ++x) {
            float const u = static_cast<float>(x) / static_cast<float>(size);
            float const v = static_cast<float>(y) / static_cast<float>(size);
            float r = 0.02f + 0.03f * v, g = 0.04f + 0.04f * v, b = 0.08f + 0.06f * v;
            float const nebula = glow(u, v, 0.28f, 0.34f, 0.42f, 0.30f);
            r += 0.30f * nebula * nebula;
            g += 0.10f * nebula * nebula;
            b += 0.34f * nebula;
            float const cyan = glow(u, v, 0.70f, 0.22f, 0.34f, 0.22f);
            g += 0.30f * cyan * cyan;
            b += 0.38f * cyan * cyan;
            float const warm = glow(u, v, 0.86f, 0.62f, 0.20f, 0.16f);
            r += 0.95f * warm * warm;
            g += 0.50f * warm * warm;
            b += 0.15f * warm * warm;
            // A planet's limb across the bottom, lit from the right.
            float const pdx = u - 0.42f;
            float const pdy = v - 1.55f;
            float const d = std::sqrt(pdx * pdx + pdy * pdy);
            if (d < 0.86f) {
                float const lit = std::clamp(0.5f + 0.8f * pdx, 0.0f, 1.0f);
                r = 0.05f + 0.25f * lit;
                g = 0.07f + 0.20f * lit;
                b = 0.10f + 0.16f * lit;
                float const rim = std::clamp((d - 0.84f) / 0.02f, 0.0f, 1.0f);
                r += 0.4f * rim;
                g += 0.7f * rim;
                b += 0.9f * rim;
            } else {
                std::uint32_t const h = hash(static_cast<std::uint32_t>(y * size + x));
                if ((h & 1023u) < 2u) {
                    float const s = 0.5f + static_cast<float>((h >> 10) & 255u) / 512.0f;
                    r = g = b = s;
                }
            }
            auto byte = [](float c) { return static_cast<std::uint32_t>(std::clamp(c, 0.0f, 1.0f) * 255.0f + 0.5f); };
            px[static_cast<std::size_t>(y) * size + x] = 0xFF000000u | (byte(b) << 16) | (byte(g) << 8) | byte(r);
        }
    }
    return px;
}

// The glass's backdrop: the scene above through the menu's own backdrop passes (blurred, darkened, graded).
struct Glass {
    mevr::menu::Backdrop backdrop;
    ComPtr<ID3D11Texture2D> scene;
    ComPtr<ID3D11ShaderResourceView> sceneSrv;

    bool Init(ID3D11Device* device, ID3D11DeviceContext* context) {
        int const size = 1024;
        std::vector<std::uint32_t> const pixels = SpaceScene(size);
        D3D11_TEXTURE2D_DESC td{};
        td.Width = td.Height = size;
        td.MipLevels = 1;
        td.ArraySize = 1;
        td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        td.SampleDesc.Count = 1;
        td.Usage = D3D11_USAGE_DEFAULT;
        td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        D3D11_SUBRESOURCE_DATA data{pixels.data(), size * 4u, 0};
        if (FAILED(device->CreateTexture2D(&td, &data, scene.GetAddressOf())) ||
            FAILED(device->CreateShaderResourceView(scene.Get(), nullptr, sceneSrv.GetAddressOf())) || !backdrop.Init(device, context)) {
            return false;
        }
        int const rect[4] = {0, 0, size, size};
        backdrop.Capture(context, sceneSrv.Get(), rect, size, size, false);
        mevr::menu::BackdropView view;
        view.center[2] = -1.2f;
        view.right[0] = 0.72f;
        view.up[1] = 0.45f;
        float const t = std::tan(50.0f * 3.14159265f / 180.0f);
        view.tanLeft = -t;
        view.tanRight = t;
        view.tanUp = t;
        view.tanDown = -t;
        return backdrop.Compose(context, view);
    }
};

bool MakeDevice(bool warp, ComPtr<ID3D11Device>& device, ComPtr<ID3D11DeviceContext>& context) {
    D3D_FEATURE_LEVEL const levels[] = {D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0};
    HRESULT hr = E_FAIL;
    if (!warp) {
        hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, levels, 2, D3D11_SDK_VERSION,
            device.GetAddressOf(), nullptr, context.GetAddressOf());
    }
    if (FAILED(hr)) {
        hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, levels, 2, D3D11_SDK_VERSION,
            device.GetAddressOf(), nullptr, context.GetAddressOf());
    }
    return SUCCEEDED(hr);
}

mevr::menu::UiSetup MakeUiSetup(ID3D11Device* device, fs::path const& exeDir, int width, int height) {
    mevr::menu::UiSetup setup;
    setup.device = device;
    setup.documents = FindDir(exeDir, L"menu", L"assets/menu");
    setup.document = L"setup.rml";
    setup.fontDirs = {FindDir(exeDir, L"fonts", L"third_party/fonts")};
    setup.width = width;
    setup.height = height;
    return setup;
}

std::string RepoSetting(fs::path const& exeDir) {
    wchar_t buffer[512]{};
    GetPrivateProfileStringW(L"Update", L"repo", detect::Wide(mevr::install::updates::kDefaultRepo).c_str(), buffer, 512,
        (exeDir / L"MEVR-Setup.ini").c_str());
    return detect::Utf8(buffer);
}

// MEVR-Setup.ini [Update] checkOnStart = 0 turns off the check when the window opens (the Check button still works).
bool CheckOnStartSetting(fs::path const& exeDir) {
    return GetPrivateProfileIntW(L"Update", L"checkOnStart", 1, (exeDir / L"MEVR-Setup.ini").c_str()) != 0;
}

// ---- The offline preview ------------------------------------------------------------------------------------------
int Preview(fs::path const& output, bool warp, mevr::setup::Options const& real, std::optional<fs::path> const& out) {
    fs::create_directories(output);
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    if (!MakeDevice(warp, device, context)) {
        std::fprintf(stderr, "no D3D11 device\n");
        return 1;
    }
    Glass glass;
    if (!glass.Init(device.Get(), context.Get())) {
        std::fprintf(stderr, "backdrop failed\n");
        return 1;
    }
    int const w = kWidthDp;
    int const h = kHeightDp;
    double clock = 0.0;
    mevr::menu::Ui ui;
    mevr::menu::UiSetup setup = MakeUiSetup(device.Get(), ExePath().parent_path(), w, h);
    setup.clock = [&clock] { return clock; };
    setup.log = [](mevr::menu::LogLevel level, std::string const& text) {
        if (level != mevr::menu::LogLevel::Info) {
            std::printf("%s\n", text.c_str());
        }
    };
    if (!ui.Init(setup)) {
        return 1;
    }
    ui.GetRenderer()->SetExternalTexture("backdrop", glass.backdrop.View(), static_cast<int>(mevr::menu::kBackdropWidth),
        static_cast<int>(mevr::menu::kBackdropHeight));
    mevr::setup::Options options;
    options.exe = ExePath();
    // --request: the window's real start (Start, Tick) instead of the sample states.
    mevr::setup::App app(real.request || real.finishUpdate ? real : options, {});
    if (!app.Bind(ui.Context()) || !ui.LoadDocument()) {
        return 1;
    }
    D3D11_TEXTURE2D_DESC td{};
    td.Width = static_cast<UINT>(w);
    td.Height = static_cast<UINT>(h);
    td.MipLevels = 1;
    td.ArraySize = 1;
    td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_DEFAULT;
    td.BindFlags = D3D11_BIND_RENDER_TARGET;
    ComPtr<ID3D11Texture2D> target, staging;
    ComPtr<ID3D11RenderTargetView> rtv;
    device->CreateTexture2D(&td, nullptr, target.GetAddressOf());
    device->CreateRenderTargetView(target.Get(), nullptr, rtv.GetAddressOf());
    td.Usage = D3D11_USAGE_STAGING;
    td.BindFlags = 0;
    td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    device->CreateTexture2D(&td, nullptr, staging.GetAddressOf());
    ui.Context()->ProcessMouseMove(-50, -50, 0);

    // Renders the page as it is now (30 frames: the layout catches up) into <output>\<name>.png.
    auto capture = [&](char const* name, bool bottom, bool tick) {
        for (int i = 0; i < 30; ++i) {
            clock += 1.0 / 60.0;
            if (tick) {
                app.Tick();
            }
            if (i == 2 || i == 20) {  // after the layout has caught up with the new state
                if (Rml::Element* content = ui.Document()->GetElementById("content")) {
                    content->SetScrollTop(bottom ? content->GetScrollHeight() : 0.0f);
                }
            }
            ui.Render(context.Get(), rtv.Get());
        }
        context->CopyResource(staging.Get(), target.Get());
        D3D11_MAPPED_SUBRESOURCE mapped{};
        std::vector<std::uint32_t> pixels(static_cast<std::size_t>(w) * h);
        if (SUCCEEDED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) {
            for (int y = 0; y < h; ++y) {
                std::memcpy(&pixels[static_cast<std::size_t>(y) * w], static_cast<std::uint8_t const*>(mapped.pData) + static_cast<std::size_t>(y) * mapped.RowPitch,
                    static_cast<std::size_t>(w) * 4);
            }
            context->Unmap(staging.Get(), 0);
        }
        // The window's black behind the (premultiplied) page, as the swapchain shows it.
        for (std::uint32_t& p : pixels) {
            p |= 0xFF000000u;
        }
        fs::path const file = output / (std::string(name) + ".png");
        std::string error;
        if (mevr::png::Write(file, w, h, pixels.data(), &error)) {
            std::printf("wrote %s\n", file.string().c_str());
        } else {
            std::printf("%s: %s\n", file.string().c_str(), error.c_str());
        }
    };

    if (real.request || real.finishUpdate) {
        // "Install after I quit" (research/33 section 10): what the window does when the game starts it as it exits.
        app.Start();
        std::string text = "== started\n" + app.StateText();
        capture("request-start", false, true);
        text += "== while waiting\n" + app.StateText();
        // --wait-pid: the window waits for the game to exit (Tick polls it), at most 60 s here.
        ULONGLONG const until = GetTickCount64() + 60000;
        app.Tick();
        while ((app.Waiting() || app.Busy()) && GetTickCount64() < until) {
            app.Tick();
            Sleep(50);
        }
        capture("request-after-exit", false, true);
        text += "== after the game exited\n" + app.StateText();
        std::printf("%s", text.c_str());
        if (out) {
            std::ofstream(*out, std::ios::binary) << text;
        }
        ui.Shutdown();
        return app.Waiting() || app.Busy() ? 3 : 0;
    }

    struct Shot {
        char const* file;
        char const* state;
        char const* page;
        bool bottom = false;  // scrolled to the end (the log)
    };
    Shot const shots[] = {
        {"welcome-fresh", "fresh", "welcome"},
        {"welcome-installed", "installed", "welcome"},
        {"welcome-update", "update-available", "welcome", true},
        {"welcome-nogame", "nogame", "welcome"},
        {"welcome-oldversion", "oldversion", "welcome"},
        {"install", "fresh", "install"},
        {"install-oldversion", "oldversion", "install"},
        {"install-busy", "busy", "install"},
        {"install-done", "installed-log", "install", true},
        {"install-waiting", "waiting", "install"},
        {"content", "fresh", "content"},
        {"content-request", "content", "content"},
        {"content-confirm", "confirm-pack", "content"},
        {"settings", "installed", "settings"},
        {"settings-fresh", "fresh", "settings"},
        {"repair", "installed", "repair"},
        {"uninstall", "installed", "uninstall"},
        {"uninstall-confirm", "confirm-uninstall", "uninstall"},
        {"launch", "installed", "launch"},
        {"welcome-crash", "crash", "welcome"},
        {"report", "report", "report"},
        {"report-request", "report-request", "report"},
        {"report-saved", "report-saved", "report"},
        {"report-files", "report-request", "report", true},
        // The game's first start, Steam's "verify files", the VR runtime first (research/33 section 9).
        {"welcome-firststart-fresh", "firststart-fresh", "welcome"},
        {"install-firststart", "firststart-fresh", "install"},
        {"install-firststart-done", "firststart-installed", "install", true},
        {"welcome-firststart", "firststart", "welcome"},
        {"welcome-firststart-busy", "firststart-busy", "welcome"},
        {"settings-firststart", "firststart", "settings"},
        {"launch-firststart", "firststart", "launch"},
        {"welcome-pending", "pending-apply", "welcome"},
        {"welcome-repair", "repair-needed", "welcome"},
        {"repair-needed", "repair-needed", "repair"},
        {"launch-repair", "repair-needed", "launch"},
        {"launch-meta", "meta", "launch"},
        // The three games (docs/trilogy-plan.md T52): a release that offers the sequels, nothing installed yet; then the
        // pages about Mass Effect 2 with the mod in.
        {"welcome-games", "games-fresh", "welcome"},
        {"install-games", "games-fresh", "install"},
        {"welcome-le2", "games-installed", "welcome"},
        {"install-le2", "games-installed", "install"},
        {"content-le2", "games-installed", "content"},
        {"settings-le2", "games-installed", "settings"},
        {"character-textures", "games-installed", "characters"},
        {"launch-le2", "games-installed", "launch"},
    };
    for (Shot const& shot : shots) {
        app.Sample(shot.state);
        app.SetPage(shot.page);
        capture(shot.file, shot.bottom, false);
        if (std::string_view(shot.file) == "install-games") {
            mevr::install::Payload const payload{L"payload"};
            for (auto game : mevr::install::kAllGames) {
                auto check = [&](std::string_view prefix) {
                    auto const id = std::string(prefix) + std::to_string(mevr::install::Spec(game).number);
                    auto* toggle = ui.Document()->GetElementById(id);
                    if (!toggle || !toggle->IsVisible() || toggle->IsClassSet("on")) return false;
                    toggle->Click();
                    ui.Context()->Update();
                    return toggle->IsClassSet("on");
                };
                if (payload.CanInstallDlss(game) && !check("install-dlss")) return 1;
                if (mevr::install::neural::HasPayload(payload) && !check("install-neural")) return 1;
            }
        }
    }
    ui.Shutdown();
    return 0;
}

// ---- The command line --------------------------------------------------------------------------------------------
struct Cli {
    std::string command;
    DWORD restartPid = 0;
    HWND gameWindow = nullptr;
    std::optional<fs::path> game;
    std::optional<mevr::install::GameId> forGame;  // --for
    std::optional<fs::path> payload;
    std::optional<fs::path> out;
    std::string quality = "auto";
    std::string source;
    bool noSettings = false;
    bool ignoreVersion = false;
    bool keepSettings = false;
    bool removeLocalData = false;
    bool keepUpstream = false;
    // --report
    bool snapshot = false;
    bool perf = false;
    bool fromGame = false;
    std::optional<fs::path> reportDir;
    std::optional<fs::path> localData;
    // --check-update, --get-mem, --install-pack
    std::string repo;
    bool repoGiven = false;  // --repo: also where the voice model's release is looked up
    std::string packId;
    std::optional<fs::path> packFile;
    std::optional<fs::path> characterManifest;
    // --install-voice, --check-voice
    mevr::install::voice::Choices voice;
    bool deep = false;
    bool noBodies = false;  // --install --no-bodies: the moving bodies aren't built (install/Bodies)
    std::optional<bool> dlss;  // --install --dlss / --no-dlss, per game
    std::optional<bool> neuralRendering;
};

// The moving bodies' build as lines: one per new stage of its text's first word, and per quarter of the whole.
std::function<void(std::string const&, int)> BodiesLines(std::function<void(std::string const&)> const& say) {
    auto last = std::make_shared<std::pair<std::string, int>>("", -1);
    return [say, last](std::string const& text, int percent) {
        std::string const head = text.substr(0, text.find(' '));
        if (head != last->first || percent / 25 != last->second / 25) {
            last->first = head;
            last->second = percent;
            say(std::format("  [{}] {}", percent, text));
        }
    };
}

// --check-update: the update check the Settings page's Check button runs (install/Updates), its answer as text.
int RunCheckUpdate(Cli const& cli, std::function<void(std::string const&)> const& say) {
    namespace updates = mevr::install::updates;
    say("update check: " + cli.repo + " (this version " + std::string(updates::kVersion) + ")");
    updates::CheckResult const r = updates::Check(cli.repo);
    say(std::string("update: ") + updates::StateName(r.state));
    say("text: " + r.text);
    if (!r.tag.empty()) {
        say("tag: " + r.tag);
    }
    if (!r.page.empty()) {
        say("page: " + r.page);
    }
    return r.state == updates::CheckResult::State::Failed || r.state == updates::CheckResult::State::RateLimited ? 1 : 0;
}

// --get-mem: what the Optional content page's Download button does (install/Packs), without the confirmation.
int RunGetMem(std::function<void(std::string const&)> const& say) {
    namespace packs = mevr::install::packs;
    namespace http = mevr::install::http;
    packs::MemLookup const found = packs::FindMemRelease();
    if (!found.asset) {
        say("mem: FAILED: " + found.error);
        return 1;
    }
    packs::Asset const& a = *found.asset;
    say(std::format("mem release: {} {} ({} bytes, sha256 {}) {}", a.tag, a.name, a.size, a.sha256.empty() ? "not listed" : a.sha256, a.url));
    int lastQuarter = -1;
    std::string const error = packs::DownloadMem(a, [&](http::Progress const& p) {
        int const quarter = p.total > 0 ? static_cast<int>(4 * p.received / p.total) : 0;
        if (quarter != lastQuarter) {
            lastQuarter = quarter;
            say(std::format("  {} of {}", p.received, p.total));
        }
    }, nullptr);
    if (!error.empty()) {
        say("mem: FAILED: " + error);
        return 1;
    }
    say("mem: ready: " + detect::Utf8(packs::MemExe().wstring()));
    return 0;
}

// --report: the problem report's zip, no window (install/Report, research/33 section 8). With --from-game (the in-game
// menu started us while the game runs): the request file's choices, a background priority (CPU and disk), the request
// removed; report.result tells the menu where the zip went.
int RunReport(Cli const& cli, std::optional<fs::path> const& root, std::string const& source, std::function<void(std::string const&)> const& say) {
    namespace report = mevr::install::report;
    namespace marks = mevr::install::report_marks;
    report::Options options;
    options.game = cli.forGame.value_or(mevr::install::GameId::LE1);
    options.gameRoot = root.value_or(fs::path());
    options.store = source == "Steam" || source == "EA app" ? source : std::string();
    options.snapshot = cli.snapshot;
    options.perf = cli.perf;
    options.outputDir = cli.reportDir.value_or(fs::path());
    options.localData = cli.localData.value_or(fs::path());
    fs::path const local = options.localData.empty() ? mevr::install::LocalDataDir() : options.localData;
    DWORD gamePid = 0;
    bool issueAfterGame = false;
    std::string relay;    // the report relay's URL ([Report] relay), when the player chose Send
    std::string install;  // this install's random id ([Report] install), for the relay's counter
    bool keepLocal = false;  // development mode: into %LOCALAPPDATA%\MEVR\reports\inbox, not the relay
    if (cli.fromGame) {
        // Below normal, not the background mode: that mode also drops the disk and memory priority so far that a report
        // which takes 2.6 s at normal priority took 84 s beside a running ME1 (2026-11-29). Below normal still yields the
        // CPU to the game.
        SetPriorityClass(GetCurrentProcess(), BELOW_NORMAL_PRIORITY_CLASS);
        if (auto const text = mevr::install::ReadFile(marks::RequestFile(local))) {
            if (auto const request = mevr::json::Parse(*text)) {
                options.snapshot = options.snapshot || request->Bool("snapshot");
                options.perf = options.perf || request->Bool("perf");
                if (std::string const frames = request->String("recentFrames"); !frames.empty()) {
                    options.recentFrames = detect::Wide(frames);  // every report from the game: its last 30 s of frame timing
                }
                // The menu's bug report (research/100): the player's words, the movements before the menu, and after the game
                // the issue page with the folder beside it. Its zips go to %LOCALAPPDATA%\MEVR\reports, the newest 5 kept.
                options.description = request->String("description");
                if (std::string const recent = request->String("recent"); !recent.empty()) {
                    options.recent = detect::Wide(recent);
                }
                if (request->Bool("menuReport")) {
                    if (!cli.reportDir) options.outputDir = local / L"reports";
                    options.keepNewest = 5;
                    options.worldEyes = true;
                    // The scene's people before the menu opened (the mod's, as our menu opened: lane POSE1), when fresh.
                    options.sceneTrail = local / L"reports" / L"scene-trail.json";
                }
                issueAfterGame = request->Bool("issueAfterGame");
                gamePid = static_cast<DWORD>(request->Number("pid"));
                // Send (research/101): the player pressed Send and accepted it once; the relay files the issue.
                if (request->Bool("send")) {
                    relay = request->String("relay");
                    install = request->String("install");
                    options.deferResult = !relay.empty();
                }
                // The owner's development mode ([Report] mode = local): Send keeps it on this PC for the agents instead.
                if (request->Bool("local")) {
                    keepLocal = true;
                    relay.clear();
                    options.deferResult = true;
                    options.noZip = true;  // the inbox folder holds it all: no zip to write and keep
                    issueAfterGame = false;
                }
            }
        }
        std::error_code ec;
        fs::remove(marks::RequestFile(local), ec);
    }
    report::Bundle bundle = report::Collect(options);
    report::Result const result = report::Write(bundle, options);
    if (!options.recent.empty()) {
        std::error_code ec;
        fs::remove(options.recent, ec);  // it is in the zip now
    }
    if (!options.recentFrames.empty()) {
        std::error_code ec;
        fs::remove(options.recentFrames, ec);  // the same
    }
    say("game: " + (root ? detect::Utf8(root->wstring()) : std::string("not found (local files only)")));
    for (report::File const& f : bundle.files) {
        say("  " + f.name + " (" + report::SizeText(f.bytes.size()) + (f.note.empty() ? "" : "; " + f.note) + ")");
    }
    for (std::string const& m : bundle.missing) {
        say("  not found: " + m);
    }
    say(std::format("redactions: {} (user name {}, computer name {}, profile folder {}, e-mail {})", bundle.redactions.Total(),
        bundle.redactions.userName, bundle.redactions.computerName, bundle.redactions.profilePath, bundle.redactions.email));
    say("headline: " + report::Headline(bundle));
    say("REPORT.md: " + report::SizeText(bundle.reportMd.size()));
    say(result.ok ? "report: " + detect::Utf8(result.zip.wstring()) : "report FAILED: " + result.error);
    // Send (research/101): a slimmer zip (under 3.8 MB) to the relay, which files the issue. On success there's no issue page
    // after the game; on failure the page opens as without Send.
    if (keepLocal) {
        report::Sent kept;
        std::string error;
        fs::path const dir = result.ok ? report::WriteInbox(bundle, local / L"reports" / L"inbox", std::time(nullptr), 30, &error) : fs::path();
        kept.ok = !dir.empty();
        kept.inbox = kept.ok ? detect::Utf8(dir.wstring()) : std::string();
        kept.error = kept.ok ? std::string() : (error.empty() ? result.error : error);
        say(kept.ok ? "kept for the agents: " + kept.inbox : "keeping it FAILED: " + kept.error);
        report::WriteResult(bundle, result, options, &kept);
    } else if (options.deferResult) {
        report::Sent sent;
        if (result.ok) {
            std::vector<std::string> dropped;
            std::string const zip = report::UploadZip(bundle, std::time(nullptr), report::kUploadBudget, &dropped);
            std::string summary = report::IssueSummary(bundle);
            if (!dropped.empty()) {
                summary += "Left out of the upload (too big):";
                for (std::string const& d : dropped) summary += " " + d;
                summary += "\n";
            }
            std::string const game = mevr::install::Spec(options.game).key;
            std::string const version = bundle.system.runningMod.empty() ? bundle.system.installedVersion : bundle.system.runningMod;
            std::string const boundary = "mevr-" + std::to_string(GetTickCount64()) + "-" + std::to_string(GetCurrentProcessId());
            std::string const body = report::MultipartBody(boundary,
                {{"install", install}, {"game", game}, {"version", version}, {"title", bundle.moment.description.substr(0, 110)},
                    {"description", bundle.moment.description}, {"summary", summary}},
                zip);
            mevr::install::http::Response const answer =
                mevr::install::http::Post(relay, "multipart/form-data; boundary=" + boundary, &body);
            sent = report::ReadRelayAnswer(answer.status, answer.body);
            if (!sent.ok && !answer.error.empty()) sent.error = answer.error;
            say(sent.ok ? std::format("sent: issue #{} {}", sent.issue, sent.url) : "send FAILED: " + sent.error);
        }
        report::WriteResult(bundle, result, options, &sent);
        if (sent.ok) {
            issueAfterGame = false;  // filed: nothing left for the player to do
        }
    }
    // After the game (research/100 section 3): the issue page, filled in with the summary and the player's words, and the
    // folder with the zip selected to attach it. Nothing is sent: the player reads, signs in and submits. This process waits
    // for the game's end at background priority, doing nothing.
    if (result.ok && issueAfterGame && gamePid != 0) {
        if (HANDLE const game = OpenProcess(SYNCHRONIZE, FALSE, gamePid)) {
            WaitForSingleObject(game, INFINITE);
            CloseHandle(game);
        }
        // A browser started from here would inherit the background priority (CreateProcess: below normal is inherited).
        SetPriorityClass(GetCurrentProcess(), NORMAL_PRIORITY_CLASS);
        CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);  // ShellExecute's URL handlers want COM
        std::wstring const url = detect::Wide(report::IssueUrl(bundle));
        ShellExecuteW(nullptr, L"open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        std::wstring const select = L"/select,\"" + result.zip.wstring() + L"\"";
        ShellExecuteW(nullptr, L"open", L"explorer.exe", select.c_str(), nullptr, SW_SHOWNORMAL);
    }
    return result.ok ? 0 : 1;
}

// Only close the requesting game process and its own window. A refused close or a lingering launcher
// times out without starting a second instance. The launch then uses the ordinary Setup launch path.
bool CloseForRestart(Cli const& cli, mevr::install::Layout const& layout) {
    DWORD owner = 0;
    if (!cli.restartPid || !GetWindowThreadProcessId(cli.gameWindow, &owner) || owner != cli.restartPid) return false;
    HANDLE process = OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, owner);
    if (!process) return false;
    wchar_t path[32768]{};
    DWORD count = static_cast<DWORD>(std::size(path));
    std::error_code ec;
    bool const ours = QueryFullProcessImageNameW(process, 0, path, &count) &&
        fs::equivalent(path, layout.Win64() / layout.Game().exeW, ec);
    bool const closed = ours && PostMessageW(cli.gameWindow, WM_CLOSE, 0, 0) && WaitForSingleObject(process, 60000) == WAIT_OBJECT_0;
    CloseHandle(process);
    return closed && mevr::install::packs::WaitForGameExit(layout.root, 30000, nullptr, {}, layout.game);
}

int RunCli(Cli const& given) {
    Cli cli = given;
    std::string text;
    auto say = [&](std::string const& line) {
        text += line + "\n";
        std::printf("%s\n", line.c_str());
    };
    std::optional<fs::path> root;
    std::string source = cli.source;
    if (cli.game) {
        root = detect::RootFromPicked(*cli.game);
        source = source.empty() ? "Folder" : source;
    } else if (auto const installs = detect::FindInstalls(); !installs.empty()) {
        root = installs.front().root;
        source = source.empty() ? installs.front().source : source;
    }
    // Which of the three games: --for, else the game whose folder --game names, else Mass Effect 1.
    if (!cli.forGame && cli.game && root) {
        cli.forGame = detect::GameFromPicked(*cli.game, *root);
    }
    mevr::install::GameId const game = cli.forGame.value_or(mevr::install::GameId::LE1);
    mevr::install::GameSpec const& spec = mevr::install::Spec(game);
    cli.forGame = game;
    int code = 0;
    if (cli.command == "check-update" || cli.command == "get-mem" || cli.command == "download-update") {
        if (cli.command == "download-update") {
            namespace updates = mevr::install::updates;
            auto const status = root ? mevr::install::ReadStatus(*root,source) : mevr::install::Status{};
            auto const result = updates::Check(cli.repo,status.installedVersion.empty() ? updates::kVersion : status.installedVersion);
            say(result.text);
            if (!result.release) {
                code = 1;
            } else {
                auto const prepared = updates::Prepare(*result.release,[&](std::string const& line,int) { say(line); },nullptr);
                code = prepared.error.empty() ? 0 : 1;
                say(prepared.error.empty() ? "prepared: " + detect::Utf8(prepared.installer.wstring()) : prepared.error);
            }
        } else {
            code = cli.command == "check-update" ? RunCheckUpdate(cli, say) : RunGetMem(say);
        }
        if (cli.out) {
            std::ofstream(*cli.out, std::ios::binary) << text;
        }
        return code;
    }
    if (cli.command == "report") {
        code = RunReport(cli, root, source, say);
        if (cli.out) {
            std::ofstream(*cli.out, std::ios::binary) << text;
        }
        return code;
    }
    if (!root) {
        say("game: not found");
        code = 2;
    } else {
        mevr::install::Layout const layout{*root, game};
        mevr::install::settings::Choices choices;
        if (cli.quality == "headset") {
            if (auto const log = mevr::install::ReadFile(detect::HalcyonLogPath())) {
                if (auto const size = detect::EyeSizeFromHalcyonLog(*log)) {
                    choices.target = mevr::install::settings::TargetFor("headset", size->width, size->height);
                }
            }
        } else {
            choices.target = mevr::install::settings::TargetFor(cli.quality, 0, 0);
            choices.eyeSizeAtFirstStart = cli.quality == "auto";
        }
        auto report = [&](mevr::install::Outcome const& o) {
            for (std::string const& line : o.log) {
                say("  " + line);
            }
            say(o.ok ? "ok" : "FAILED");
            code = o.ok ? 0 : 1;
        };
        if (cli.command == "apply-update") {
            auto const payload = mevr::install::FindPayload(ExePath().parent_path());
            if (!payload) { say("payload: not found"); code = 1; }
            else report(mevr::install::updates::Apply(layout,*payload,ExePath(),[&](std::string const& line,int) { say(line); },nullptr));
        } else if (cli.command == "install") {
            auto const payload = cli.payload ? std::optional<mevr::install::Payload>(mevr::install::Payload{*cli.payload})
                                             : mevr::install::FindPayload(ExePath().parent_path());
            if (!payload || !payload->Has(game)) {
                say(game == mevr::install::GameId::LE1 ? std::string("payload: not found or incomplete")
                                                       : std::string("payload: not found, or without ") + spec.key + "MEVR.asi");
                code = 1;
            } else {
                mevr::install::InstallOptions options;
                options.gameSettings = !cli.noSettings;
                options.choices = choices;
                options.setupExe = ExePath();
                options.source = source;
                options.ignoreVersion = cli.ignoreVersion;
                options.moveUpstreamAside = !cli.keepUpstream;
                options.bodies = !cli.noBodies;
                options.dlss = cli.dlss;
                options.neuralRendering = cli.neuralRendering;
                options.progress = BodiesLines(say);
                report(mevr::install::Install(layout, *payload, options));
            }
        } else if (cli.command == "install-dlss-component") {
            auto payload = mevr::install::FindPayload(ExePath().parent_path());
            if (payload) report(mevr::install::InstallDlssComponent(layout, *payload, ExePath(), BodiesLines(say)));
            else { say("Run the downloaded DLSS-enabled Setup."); code = 1; }
        } else if (cli.command == "uninstall") {
            report(mevr::install::Uninstall(layout, cli.keepSettings, ExePath(), cli.removeLocalData));
        } else if (cli.command == "repair") {
            auto const payload = cli.payload ? std::optional<mevr::install::Payload>(mevr::install::Payload{*cli.payload})
                                             : mevr::install::FindPayload(ExePath().parent_path());
            if (!payload) {
                say("payload: not found");
                code = 1;
            } else {
                report(mevr::install::Repair(layout, *payload, BodiesLines(say)));
            }
        } else if (cli.command == "build-bodies") {
            auto const payload = cli.payload ? std::optional<mevr::install::Payload>(mevr::install::Payload{*cli.payload})
                                             : mevr::install::FindPayload(ExePath().parent_path());
            if (!payload || !payload->HasRig()) {
                say("payload: not found, or without the body builder (payload\\rig)");
                code = 1;
            } else {
                auto const lines = BodiesLines(say);
                report(mevr::install::bodies::Build(layout, *payload, [&](mevr::install::bodies::Step const& s) { lines(s.text, s.percent); }, nullptr));
            }
        } else if (cli.command == "remove-bodies") {
            report(mevr::install::bodies::Remove(layout));
        } else if (cli.command == "enable-enhanced-squadmates") {
            report(mevr::install::character_textures::Enable(layout, ExePath().parent_path()));
        } else if (cli.command == "download-enhanced-squadmates") {
            report(mevr::install::character_textures::Download(game, cli.repo, {}, nullptr,
                mevr::install::downloads::SquadmatePin(ExePath().parent_path(), game)));
        } else if (cli.command == "apply-character-textures") {
            if (cli.characterManifest) report(mevr::install::character_textures::Apply(layout, *cli.characterManifest));
            else { say("Choose a character-texture preview manifest."); code = 2; }
        } else if (cli.command == "restore-character-textures") {
            report(mevr::install::character_textures::Restore(layout));
        } else if (cli.command == "character-textures-status") {
            auto const selected = mevr::install::character_textures::Inspect(layout);
            say(std::format("character textures: {} ({} packages)", selected.packages ? selected.name : "off", selected.packages));
        } else if (cli.command == "launch" || cli.command == "restart-game" || cli.command == "restart-le1") {
            // The Launch button's start (SteamVR first when it's the runtime, then the game): for a desktop shortcut, and to test it.
            bool const restart = cli.command != "launch";
            if (restart && ((cli.command == "restart-le1" && game != mevr::install::GameId::LE1) || !CloseForRestart(cli, layout))) {
                say("Restart cancelled. Close the game and its launcher, then launch again.");
                code = 1;
            } else if (detect::GameRunningIn(*root, game)) {
                say("Mass Effect is already running.");
            } else {
                std::wstring lower = root->wstring();
                std::transform(lower.begin(), lower.end(), lower.begin(), ::towlower);
                bool const steam = source == "Steam" || lower.find(L"\\steamapps\\common\\") != std::wstring::npos;
                detect::XrRuntime const xr = detect::ActiveRuntime();
                mevr::install::launch::LaunchHooks hooks;
                std::string lastStep;
                hooks.progress = [&](std::string const& step, int) {
                    if (step != lastStep) {
                        lastStep = step;
                        say("  " + step);
                    }
                };
                hooks.post = [&](std::string const& line, bool warning) { say(std::string(warning ? "  ! " : "  ") + line); };
                // On restart the headset runtime is already up. Only relaunch the game.
                mevr::install::launch::Result const r = restart
                    ? mevr::install::launch::StartGame(*root, game, steam)
                    : mevr::install::launch::StartGameWithVr(*root, game, steam, xr.kind, xr.manifest, hooks);
                // Through Steam there's no pid of ours: Steam starts the launcher, which starts the game.
                say(!r.started ? std::string("FAILED") : r.pid != 0 ? std::format("started (pid {})", r.pid) : std::string("started (through Steam)"));
                code = r.started ? 0 : 1;
            }
        } else if (cli.command == "apply-settings") {
            report(mevr::install::ApplySettings(layout, choices));
        } else if (cli.command == "restore-settings") {
            report(mevr::install::RestoreSettings(layout));
        } else if (cli.command == "install-voice") {
            namespace voice = mevr::install::voice;
            auto const payload = cli.payload ? std::optional<mevr::install::Payload>(mevr::install::Payload{*cli.payload})
                                             : mevr::install::FindPayload(ExePath().parent_path());
            voice::ModelSource model = voice::ReadModelSource(ExePath().parent_path() / L"MEVR-Setup.ini");
            if (cli.repoGiven) {
                model.repo = cli.repo;
            }
            std::string lastText;
            int lastPercent = -1;
            report(voice::Install(layout, payload, cli.voice, model, [&](voice::Step const& step) {
                // One line per file and per quarter of the whole.
                std::string const head = step.text.substr(0, step.text.find(" · "));
                if (head != lastText || step.percent / 25 != lastPercent / 25) {
                    lastText = head;
                    lastPercent = step.percent;
                    say(std::format("  [{}] {}", step.percent, step.text));
                }
            }, nullptr));
        } else if (cli.command == "remove-voice") {
            report(mevr::install::voice::Remove(layout));
        } else if (cli.command == "check-voice") {
            report(mevr::install::voice::Check(layout, cli.deep));
        } else if (cli.command == "install-pack") {
            if (cli.packId.empty() || !cli.packFile) {
                say("--install-pack <id> needs --file <the downloaded pack>");
                code = 1;
            } else {
                int lastPercent = -1;
                std::string lastStage;
                report(mevr::install::InstallPack(layout, cli.packId, *cli.packFile, [&](mevr::install::packs::InstallStep const& s) {
                    if (s.stage != lastStage || (s.percent >= 0 && s.percent / 25 != lastPercent / 25)) {
                        lastStage = s.stage;
                        lastPercent = s.percent;
                        say(std::format("  [{}] {}{}{}", s.percent, s.stage, s.detail.empty() ? "" : ": ", s.detail));
                    }
                }, nullptr));
            }
        }
        mevr::install::Status const s = mevr::install::ReadStatus(*root, source, game);
        say("game: " + detect::Utf8(s.root.wstring()) + " (" + source + ")");
        if (game != mevr::install::GameId::LE1) {
            // Mass Effect 1's output is as it always was; a sequel's says which game it is about.
            say(std::string("title: ") + spec.name + " (" + spec.key + ")" + (s.gameFound ? "" : ": not in this folder"));
        }
        say("version: " + (s.version ? s.version->ToString() : std::string("unknown")) +
            (s.versionCheck == detect::VersionCheck::Supported ? " (supported)" : " (NOT supported)"));
        say(std::string("loader: ") + detect::BinkStateText(s.bink));
        // The launcher's (research/33 section 12): what lets Launch start Mass Effect 1 without the launcher's picker.
        std::string const title = spec.name;
        bool const oursBoots = mevr::install::launch::kOurLauncherBoots[spec.number];
        say(std::string("launcher: ") + (s.launcherBink == detect::BinkState::Ours && oursBoots ? "our loader starts " + title + " for Launch"
                                         : s.launcherBink == detect::BinkState::Ours ? "our loader starts only Mass Effect 1 yet: Launch shows the launcher's game picker for " + title
                                         : s.launcherBink == detect::BinkState::LEBinkProxy ? "ME3Tweaks' LEBinkProxy starts " + title + " for Launch"
                                         : s.launcherBink == detect::BinkState::Original    ? std::string("the launcher's own Bink: Launch shows its game picker")
                                                                                            : std::string("no loader of ours: Launch shows the launcher's game picker")));
        say("installed: " + (s.installed ? "yes, " + s.installedVersion + ", loader " + s.loader : std::string("no")));
        say(std::string("game settings applied: ") + (s.gameSettings ? "yes" : "no"));
        say(std::string("game started once (GamerSettings.ini): ") + (s.hasGamerSettings ? "yes" : "no"));
        if (s.pendingSettings && spec.stereoTarget) {
            say(std::format("game settings waiting for the game's first start: {} x {}", s.pendingSettings->width, s.pendingSettings->height));
        } else if (s.pendingSettings) {
            say("game settings waiting for the game's first start (the renderer sizes the picture itself)");
        }
        if (s.installed) {
            std::string list;
            for (std::string const& f : s.needsRepair) {
                list += (list.empty() ? "" : ", ") + f;
            }
            say("needs repair: " + (list.empty() ? std::string("nothing") : list));
        }
        if (spec.packs) {
            say(std::string("textures marked by MEM: ") + (s.texturesMarked ? "yes" : "no"));
            std::string packList;
            for (mevr::install::PackRecord const& p : s.packs) {
                if (p.method == "mem") {
                    packList += (packList.empty() ? "" : ", ") + p.name + " (" + p.id + ", " + p.method + ", " + p.installedAt + ")";
                }
            }
            say("texture packs installed: " + (packList.empty() ? std::string("none") : packList));
        }
        if (spec.voice) {
            namespace voice = mevr::install::voice;
            voice::State const v = voice::ReadState(layout);
            std::string parts;
            for (std::string const& id : v.parts) {
                parts += (parts.empty() ? "" : ", ") + id;
            }
            say(std::string("voice orders: ") + (v.parts.empty() ? "not installed" : parts) + (v.recorded ? "" : v.parts.empty() ? "" : " (not recorded as complete)") +
                (v.damaged.empty() ? "" : std::format(", {} files missing or changed", v.damaged.size())) +
                (v.dll ? "; MEVR-Voice.dll present" : "; no MEVR-Voice.dll"));
        }
        if (s.installed) {
            say(std::string("DLSS Super Resolution component: ") + (s.dlss ? "installed" : "off"));
            say(std::string("DLSS 5 Neural Rendering component: ") + (s.neuralRendering ? "selected" : "off"));
        }
        if (spec.bodies && s.installed) {
            namespace bodies = mevr::install::bodies;
            bodies::State const b = bodies::ReadState(layout);
            std::string files;
            for (std::string const& f : b.packages) {
                files += (files.empty() ? "" : ", ") + f;
            }
            say(std::string("moving bodies: ") + (b.Built() ? std::format("built ({}; {} bodies)", files, b.bodies) : std::string("not built")) +
                (b.damaged.empty() ? "" : std::format(", {} need repair", b.damaged.size())) + (b.Built() && !b.indexThere ? ", their index is gone" : ""));
        }
        std::error_code memEc;
        if (spec.packs) {
            say(std::string("Mass Effect Modder: ") + (fs::exists(mevr::install::packs::MemExe(), memEc) ? "downloaded" : "not downloaded"));
        }
        detect::XrRuntime const xr = detect::ActiveRuntime();
        say("VR runtime: " + (xr.kind.empty() ? std::string("none") : xr.kind + " (" + xr.manifest + ")"));
        say("before launch: " + mevr::install::launch::runtime_start::PlanFor(xr.kind, xr.manifest).advice);
    }
    if (cli.out) {
        std::ofstream(*cli.out, std::ios::binary) << text;
    }
    return code;
}

// ---- The window ---------------------------------------------------------------------------------------------------
struct Window {
    HWND hwnd = nullptr;
    Rml::Context* rml = nullptr;
    mevr::setup::App* app = nullptr;
    bool quit = false;
    bool tracking = false;
};
Window gWindow;

int Modifiers() {
    int m = 0;
    if (GetKeyState(VK_CONTROL) < 0) {
        m |= Rml::Input::KM_CTRL;
    }
    if (GetKeyState(VK_SHIFT) < 0) {
        m |= Rml::Input::KM_SHIFT;
    }
    if (GetKeyState(VK_MENU) < 0) {
        m |= Rml::Input::KM_ALT;
    }
    return m;
}

Rml::Input::KeyIdentifier KeyFor(WPARAM vk) {
    switch (vk) {
    case VK_UP: return Rml::Input::KI_UP;
    case VK_DOWN: return Rml::Input::KI_DOWN;
    case VK_LEFT: return Rml::Input::KI_LEFT;
    case VK_RIGHT: return Rml::Input::KI_RIGHT;
    case VK_TAB: return Rml::Input::KI_TAB;
    case VK_RETURN: return Rml::Input::KI_RETURN;
    case VK_SPACE: return Rml::Input::KI_SPACE;
    case VK_PRIOR: return Rml::Input::KI_PRIOR;
    case VK_NEXT: return Rml::Input::KI_NEXT;
    case VK_HOME: return Rml::Input::KI_HOME;
    case VK_END: return Rml::Input::KI_END;
    default: return Rml::Input::KI_UNKNOWN;
    }
}

LRESULT CALLBACK WindowProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    Rml::Context* const rml = gWindow.rml;
    switch (message) {
    case WM_CLOSE:
        if (gWindow.app != nullptr && gWindow.app->Busy()) {
            if (MessageBoxW(hwnd, L"A job is still running. Close anyway?", L"MEVR Setup", MB_YESNO | MB_ICONWARNING) != IDYES) {
                return 0;
            }
        }
        gWindow.quit = true;
        DestroyWindow(hwnd);
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    case WM_MOUSEMOVE:
        if (rml != nullptr) {
            if (!gWindow.tracking) {
                TRACKMOUSEEVENT track{sizeof track, TME_LEAVE, hwnd, 0};
                TrackMouseEvent(&track);
                gWindow.tracking = true;
            }
            rml->ProcessMouseMove(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam), Modifiers());
        }
        return 0;
    case WM_MOUSELEAVE:
        gWindow.tracking = false;
        if (rml != nullptr) {
            rml->ProcessMouseLeave();
        }
        return 0;
    case WM_LBUTTONDOWN:
        SetCapture(hwnd);
        if (rml != nullptr) {
            rml->ProcessMouseButtonDown(0, Modifiers());
        }
        return 0;
    case WM_LBUTTONUP:
        ReleaseCapture();
        if (rml != nullptr) {
            rml->ProcessMouseButtonUp(0, Modifiers());
        }
        return 0;
    case WM_MOUSEWHEEL:
        if (rml != nullptr) {
            rml->ProcessMouseWheel(-static_cast<float>(GET_WHEEL_DELTA_WPARAM(wParam)) / WHEEL_DELTA, Modifiers());
        }
        return 0;
    case WM_KEYDOWN:
        if (wParam == VK_ESCAPE) {
            PostMessageW(hwnd, WM_CLOSE, 0, 0);
            return 0;
        }
        if (rml != nullptr) {
            rml->ProcessKeyDown(KeyFor(wParam), Modifiers());
        }
        return 0;
    case WM_KEYUP:
        if (rml != nullptr) {
            rml->ProcessKeyUp(KeyFor(wParam), Modifiers());
        }
        return 0;
    case WM_SETCURSOR:
        if (LOWORD(lParam) == HTCLIENT) {
            SetCursor(LoadCursorW(nullptr, IDC_ARROW));
            return TRUE;
        }
        break;
    default:
        break;
    }
    return DefWindowProcW(hwnd, message, wParam, lParam);
}

std::optional<fs::path> PickWithDialog(HWND owner, std::wstring const& title, bool folder) {
    ComPtr<IFileOpenDialog> dialog;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(dialog.GetAddressOf())))) {
        return std::nullopt;
    }
    DWORD options = 0;
    dialog->GetOptions(&options);
    dialog->SetOptions(options | FOS_FORCEFILESYSTEM | (folder ? FOS_PICKFOLDERS : FOS_FILEMUSTEXIST));
    dialog->SetTitle(title.c_str());
    if (!folder) {
        COMDLG_FILTERSPEC const filters[] = {
            {L"Texture packs (*.7z, *.zip, *.rar, *.mem)", L"*.7z;*.zip;*.rar;*.mem"}, {L"All files", L"*.*"}};
        dialog->SetFileTypes(2, filters);
    }
    if (FAILED(dialog->Show(owner))) {
        return std::nullopt;
    }
    ComPtr<IShellItem> item;
    PWSTR path = nullptr;
    if (FAILED(dialog->GetResult(item.GetAddressOf())) || FAILED(item->GetDisplayName(SIGDN_FILESYSPATH, &path))) {
        return std::nullopt;
    }
    fs::path const result(path);
    CoTaskMemFree(path);
    return result;
}

int RunWindow(mevr::setup::Options options) {
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    fs::path const exeDir = options.exe.parent_path();
    // The size: 1280 x 800 dp at the monitor's scale, smaller if the work area is.
    HMONITOR const monitor = MonitorFromPoint(POINT{0, 0}, MONITOR_DEFAULTTOPRIMARY);
    MONITORINFO info{sizeof info};
    GetMonitorInfoW(monitor, &info);
    UINT const dpi = GetDpiForSystem();
    float scale = static_cast<float>(dpi) / 96.0f;
    int const workW = info.rcWork.right - info.rcWork.left;
    int const workH = info.rcWork.bottom - info.rcWork.top;
    scale = std::min({scale, static_cast<float>(workW - 40) / kWidthDp, static_cast<float>(workH - 80) / kHeightDp});
    int const clientW = static_cast<int>(std::lround(kWidthDp * scale));
    int const clientH = static_cast<int>(std::lround(kHeightDp * scale));

    WNDCLASSEXW wc{sizeof wc};
    wc.lpfnWndProc = &WindowProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
    wc.lpszClassName = L"MEVRSetup";
    // Our icon (Setup.rc, ID 1): the title bar, Alt+Tab and the taskbar; the system's if it is missing.
    wc.hIcon = static_cast<HICON>(LoadImageW(wc.hInstance, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetricsForDpi(SM_CXICON, dpi),
        GetSystemMetricsForDpi(SM_CYICON, dpi), LR_DEFAULTCOLOR));
    wc.hIconSm = static_cast<HICON>(LoadImageW(wc.hInstance, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetricsForDpi(SM_CXSMICON, dpi),
        GetSystemMetricsForDpi(SM_CYSMICON, dpi), LR_DEFAULTCOLOR));
    if (wc.hIcon == nullptr) {
        wc.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
    }
    RegisterClassExW(&wc);
    DWORD const style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    RECT rect{0, 0, clientW, clientH};
    AdjustWindowRectExForDpi(&rect, style, FALSE, 0, dpi);
    int const ww = rect.right - rect.left;
    int const wh = rect.bottom - rect.top;
    HWND const hwnd = CreateWindowExW(0, wc.lpszClassName, L"MEVR Setup - Mass Effect VR", style, info.rcWork.left + (workW - ww) / 2,
        info.rcWork.top + (workH - wh) / 2, ww, wh, nullptr, nullptr, wc.hInstance, nullptr);
    if (hwnd == nullptr) {
        return 1;
    }
    BOOL dark = TRUE;
    DwmSetWindowAttribute(hwnd, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof dark);
    gWindow.hwnd = hwnd;

    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    if (!MakeDevice(false, device, context)) {
        MessageBoxW(hwnd, L"Direct3D 11 isn't available.", L"MEVR Setup", MB_ICONERROR);
        return 1;
    }
    ComPtr<IDXGIDevice> dxgiDevice;
    ComPtr<IDXGIAdapter> adapter;
    ComPtr<IDXGIFactory2> factory;
    device.As(&dxgiDevice);
    dxgiDevice->GetAdapter(adapter.GetAddressOf());
    adapter->GetParent(IID_PPV_ARGS(factory.GetAddressOf()));
    DXGI_SWAP_CHAIN_DESC1 sd{};
    sd.Width = static_cast<UINT>(clientW);
    sd.Height = static_cast<UINT>(clientH);
    sd.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    sd.SampleDesc.Count = 1;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.BufferCount = 2;
    sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    ComPtr<IDXGISwapChain1> swapchain;
    if (FAILED(factory->CreateSwapChainForHwnd(device.Get(), hwnd, &sd, nullptr, nullptr, swapchain.GetAddressOf()))) {
        MessageBoxW(hwnd, L"Couldn't create the window's swap chain.", L"MEVR Setup", MB_ICONERROR);
        return 1;
    }
    factory->MakeWindowAssociation(hwnd, DXGI_MWA_NO_ALT_ENTER);
    ComPtr<ID3D11Texture2D> backbuffer;
    ComPtr<ID3D11RenderTargetView> rtv;
    swapchain->GetBuffer(0, IID_PPV_ARGS(backbuffer.GetAddressOf()));
    device->CreateRenderTargetView(backbuffer.Get(), nullptr, rtv.GetAddressOf());

    Glass glass;
    glass.Init(device.Get(), context.Get());
    mevr::menu::Ui ui;
    mevr::menu::UiSetup setup = MakeUiSetup(device.Get(), exeDir, clientW, clientH);
    if (!ui.Init(setup)) {
        MessageBoxW(hwnd, L"The interface didn't start (its files are missing next to MEVR-Setup.exe).", L"MEVR Setup", MB_ICONERROR);
        return 1;
    }
    ui.Context()->SetDensityIndependentPixelRatio(scale);
    ui.GetRenderer()->SetExternalTexture("backdrop", glass.backdrop.View(), static_cast<int>(mevr::menu::kBackdropWidth),
        static_cast<int>(mevr::menu::kBackdropHeight));

    mevr::setup::Host host;
    host.updateInstaller = [hwnd](fs::path const& exe,fs::path const& game) -> std::string {
        std::wstring const args = mevr::install::updates::HandoffArguments(game,GetCurrentProcessId());
        std::wstring const work = exe.parent_path().wstring();
        SHELLEXECUTEINFOW sei{sizeof sei};
        sei.fMask = SEE_MASK_NOCLOSEPROCESS;
        sei.hwnd = hwnd;
        sei.lpVerb = detect::CanWrite(mevr::install::Layout{game}.Win64()) ? L"open" : L"runas";
        sei.lpFile = exe.c_str();
        sei.lpParameters = args.c_str();
        sei.lpDirectory = work.c_str();
        sei.nShow = SW_SHOWNORMAL;
        if (!ShellExecuteExW(&sei)) return "Couldn't start the downloaded installer (error " + std::to_string(GetLastError()) + ").";
        if (sei.hProcess) CloseHandle(sei.hProcess);
        PostMessageW(hwnd,WM_CLOSE,0,0);
        return {};
    };
    host.pickFolder = [hwnd](std::wstring const& title) { return PickWithDialog(hwnd, title, true); };
    host.pickFile = [hwnd](std::wstring const& title) { return PickWithDialog(hwnd, title, false); };
    host.openUrl = [](std::string const& url) {
        if (url.rfind("https://", 0) == 0) {
            ShellExecuteW(nullptr, L"open", detect::Wide(url).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        }
    };
    host.revealFile = [](fs::path const& file) {
        // Explorer on the folder, the file selected.
        if (PIDLIST_ABSOLUTE pidl = ILCreateFromPathW(file.c_str())) {
            SHOpenFolderAndSelectItems(pidl, 0, nullptr, 0);
            ILFree(pidl);
        }
    };
    host.restartAsAdmin = [hwnd] {
        std::wstring const args = GetCommandLineW();
        // Everything after the exe's own (quoted) path.
        std::wstring rest;
        if (!args.empty() && args.front() == L'"') {
            std::size_t const close = args.find(L'"', 1);
            rest = close == std::wstring::npos ? L"" : args.substr(close + 1);
        } else {
            std::size_t const space = args.find(L' ');
            rest = space == std::wstring::npos ? L"" : args.substr(space);
        }
        fs::path const exe = ExePath();
        SHELLEXECUTEINFOW sei{sizeof sei};
        sei.lpVerb = L"runas";
        sei.lpFile = exe.c_str();
        sei.lpParameters = rest.c_str();
        sei.nShow = SW_SHOWNORMAL;
        if (ShellExecuteExW(&sei)) {
            PostMessageW(hwnd, WM_CLOSE, 0, 0);
        }
    };
    // Only the real window checks for a newer release on opening (never the preview or a command line run).
    options.checkOnStart = CheckOnStartSetting(exeDir);
    mevr::setup::App app(options, host);
    if (!app.Bind(ui.Context()) || !ui.LoadDocument()) {
        MessageBoxW(hwnd, L"The interface's document didn't load.", L"MEVR Setup", MB_ICONERROR);
        return 1;
    }
    app.Start();
    gWindow.rml = ui.Context();
    gWindow.app = &app;
    ShowWindow(hwnd, SW_SHOW);
    UpdateWindow(hwnd);

    MSG msg{};
    while (!gWindow.quit) {
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) {
                gWindow.quit = true;
            }
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        if (gWindow.quit) {
            break;
        }
        if (IsIconic(hwnd)) {
            Sleep(50);
            continue;
        }
        app.Tick();
        ui.Render(context.Get(), rtv.Get());
        swapchain->Present(1, 0);
    }
    gWindow.rml = nullptr;
    gWindow.app = nullptr;
    ui.Shutdown();
    CoUninitialize();
    return 0;
}

} // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    // DLLs only from System32 (and those loaded by full path): never one planted next to the setup in a Downloads
    // folder. The link flag /DEPENDENTLOADFLAG does the same for the static imports.
    SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32);
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    int argc = 0;
    wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    std::vector<std::wstring> args(argv + 1, argv + argc);
    LocalFree(argv);

    // This command needs no game detection, UI, COM or OpenXR. Preserve a redirected stdout pipe from the host.
    if (std::find(args.begin(), args.end(), L"--steamvr-smoothing") != args.end()) {
        namespace smoothing = mevr::install::steamvr;
        std::string command, app = smoothing::kApp;
        bool valid = true;
        bool seenCommand = false, seenApp = false;
        for (std::size_t i = 0; i < args.size(); ++i) {
            if (args[i] == L"--steamvr-smoothing" && !seenCommand && i + 1 < args.size()) {
                seenCommand = true;
                command = detect::Utf8(args[++i]);
            } else if (args[i] == L"--app" && !seenApp && i + 1 < args.size()) {
                seenApp = true;
                app = detect::Utf8(args[++i]);
            } else valid = false;
        }
        smoothing::Result result{2, "Usage: --steamvr-smoothing get|off|default [--app <key>]"};
        try {
            if (valid && seenCommand) result = smoothing::Smoothing(command, app);
        } catch (...) { result = {3, "SteamVR smoothing failed; the change was not confirmed."}; }
        HANDLE output = GetStdHandle(STD_OUTPUT_HANDLE);
        if (output == nullptr || output == INVALID_HANDLE_VALUE) {
            AttachConsole(ATTACH_PARENT_PROCESS);
            output = GetStdHandle(STD_OUTPUT_HANDLE);
        }
        std::string const line = result.line + "\n";
        DWORD written = 0;
        WriteFile(output, line.data(), static_cast<DWORD>(line.size()), &written, nullptr);
        return result.code;
    }

    Cli cli;
    mevr::setup::Options options;
    options.exe = ExePath();
    options.repo = RepoSetting(options.exe.parent_path());
    std::optional<fs::path> preview;
    bool warp = false;
    for (std::size_t i = 0; i < args.size(); ++i) {
        std::wstring const& a = args[i];
        auto next = [&]() -> std::wstring { return i + 1 < args.size() ? args[++i] : std::wstring(); };
        if (a == L"--preview") {
            preview = fs::path(next());
        } else if (a == L"--warp") {
            warp = true;
        } else if (a == L"--game") {
            cli.game = fs::path(next());
            options.gameRoot = cli.game;
        } else if (a == L"--for") {
            cli.forGame = mevr::install::ParseGame(detect::Utf8(next()));
            options.game = cli.forGame;
            if (!cli.forGame) {
                if (AttachConsole(ATTACH_PARENT_PROCESS)) {
                    FILE* f = nullptr;
                    freopen_s(&f, "CONOUT$", "w", stderr);
                }
                std::fprintf(stderr, "--for: LE1, LE2 or LE3\n");
                return 2;
            }
        } else if (a == L"--payload") {
            cli.payload = fs::path(next());
        } else if (a == L"--out") {
            cli.out = fs::path(next());
        } else if (a == L"--quality") {
            cli.quality = detect::Utf8(next());
        } else if (a == L"--source") {
            cli.source = detect::Utf8(next());
        } else if (a == L"--no-settings") {
            cli.noSettings = true;
        } else if (a == L"--ignore-version") {
            cli.ignoreVersion = true;
        } else if (a == L"--keep-settings") {
            cli.keepSettings = true;
        } else if (a == L"--remove-local-data") {
            cli.removeLocalData = true;
        } else if (a == L"--keep-upstream") {
            cli.keepUpstream = true;
        } else if (a == L"--request") {
            options.request = true;
        } else if (a == L"--finish-update") {
            options.finishUpdate = true;
        } else if (a == L"--wait-pid") {
            options.waitPid = std::wcstoul(next().c_str(), nullptr, 10);
            cli.restartPid = options.waitPid;
        } else if (a == L"--game-window") {
            cli.gameWindow = reinterpret_cast<HWND>(std::wcstoull(next().c_str(), nullptr, 10));
        } else if (a == L"--snapshot") {
            cli.snapshot = true;
        } else if (a == L"--perf") {
            cli.perf = true;
        } else if (a == L"--from-game") {
            cli.fromGame = true;
        } else if (a == L"--report-dir") {
            cli.reportDir = fs::path(next());
        } else if (a == L"--local") {
            cli.localData = fs::path(next());
        } else if (a == L"--repo") {
            cli.repo = detect::Utf8(next());
            cli.repoGiven = true;
        } else if (a == L"--voice-small") {
            cli.voice.smallModels = true;
        } else if (a == L"--voice-medium") {
            cli.voice.mediumModels = true;
        } else if (a == L"--no-voice-llm") {
            cli.voice.llm = false;
        } else if (a == L"--deep") {
            cli.deep = true;
        } else if (a == L"--dlss" || a == L"--no-dlss") {
            cli.dlss = a == L"--dlss";
        } else if (a == L"--neural-rendering" || a == L"--no-neural-rendering") {
            cli.neuralRendering = a == L"--neural-rendering";
        } else if (a == L"--no-bodies") {
            cli.noBodies = true;
        } else if (a == L"--install-pack") {
            cli.command = "install-pack";
            cli.packId = detect::Utf8(next());
        } else if (a == L"--apply-character-textures") {
            cli.command = "apply-character-textures";
            cli.characterManifest = fs::path(next());
        } else if (a == L"--file") {
            cli.packFile = fs::path(next());
        } else if (a == L"--test-server") {
            // Tests only: every web request to a local server (install/Http). Refused for anything else.
            std::string const server = detect::Utf8(next());
            if (!mevr::install::http::SetTestServer(server)) {
                if (AttachConsole(ATTACH_PARENT_PROCESS)) {
                    FILE* f = nullptr;
                    freopen_s(&f, "CONOUT$", "w", stderr);
                }
                std::fprintf(stderr, "--test-server: only http://127.0.0.1[:port] or an https:// URL, not '%s'\n", server.c_str());
                return 2;
            }
        } else if (a.rfind(L"--", 0) == 0) {
            std::wstring const name = a.substr(2);
            if (name == L"status" || name == L"install" || name == L"install-dlss-component" || name == L"uninstall" || name == L"repair" || name == L"launch" || name == L"restart-game" || name == L"restart-le1" || name == L"apply-settings" ||
                name == L"restore-settings" || name == L"report" || name == L"check-update" || name == L"get-mem" || name == L"install-voice" ||
                name == L"remove-voice" || name == L"check-voice" || name == L"download-update" || name == L"apply-update" ||
                name == L"build-bodies" || name == L"remove-bodies" ||
                name == L"character-textures-status" || name == L"restore-character-textures" || name == L"enable-enhanced-squadmates" ||
                name == L"download-enhanced-squadmates") {
                cli.command = detect::Utf8(name);
            }
        }
    }
    if (cli.repo.empty()) {
        cli.repo = options.repo;
    } else {
        options.repo = cli.repo;
    }
    if (preview || !cli.command.empty()) {
        // Output to the console we were started from, if any.
        if (AttachConsole(ATTACH_PARENT_PROCESS)) {
            FILE* f = nullptr;
            freopen_s(&f, "CONOUT$", "w", stdout);
            freopen_s(&f, "CONOUT$", "w", stderr);
        }
        CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        int const code = preview ? Preview(*preview, warp, options, cli.out) : RunCli(cli);
        if (code && (cli.command == "restart-le1" || cli.command == "restart-game") && !cli.out) {
            MessageBoxW(nullptr, L"MEVR couldn't complete the restart. Save any open game, close Mass Effect and its launcher, then launch the game again. Your saved DLSS choice applies on the next launch.",
                L"MEVR Setup", MB_OK | MB_ICONINFORMATION);
        }
        std::fflush(stdout);
        return code;
    }
    return RunWindow(options);
}
