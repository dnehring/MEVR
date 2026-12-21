// SPDX-License-Identifier: MIT
// Offline tests for the installer's logic (research/33): JSON, INI editing that never resets a profile, the manifest
// with backup and restore on a fake game folder under the temp directory, version and loader checks, the launch
// arguments, MEM's IPC lines, the update check's parsing. Called from tests/Main.cpp.

#include "core/Json.hpp"
#include "core/UpdateNotice.hpp"
#include "core/vr/MenuSettings.hpp"
#include "install/Bodies.hpp"
#include "install/Detect.hpp"
#include "install/Downloads.hpp"
#include "install/GameSettings.hpp"
#include "install/Http.hpp"
#include "install/Ini.hpp"
#include "install/Installer.hpp"
#include "install/Launch.hpp"
#include "install/Manifest.hpp"
#include "install/Packs.hpp"
#include "install/Report.hpp"
#include "install/Toc.hpp"
#include "install/Updates.hpp"
#include "install/Voice.hpp"
#include "install/SteamVrSettings.hpp"
#include "loader/LoaderCore.hpp"
#include "TestTemp.hpp"

#include <Windows.h>
#include <shellapi.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace {

namespace fs = std::filesystem;
namespace ini = mevr::install::ini;
namespace json = mevr::json;

int* gInstallFailures = nullptr;

void Check(bool ok, char const* what, int line) {
    if (!ok) {
        std::printf("FAIL InstallTests.cpp line %d: %s\n", line, what);
        ++*gInstallFailures;
    }
}
#define ICHECK(expr) Check((expr), #expr, __LINE__)

// An Install / Uninstall / Repair... that failed prints its errors, so a failure says which file and why.
bool Ok(mevr::install::Outcome const& outcome) {
    if (!outcome.ok) {
        for (std::string const& e : outcome.errors) {
            std::printf("  its error: %s\n", e.c_str());
        }
    }
    return outcome.ok;
}

void Write(fs::path const& file, std::string const& text) {
    fs::create_directories(file.parent_path());
    std::ofstream out(file, std::ios::binary | std::ios::trunc);
    out << text;
}

std::string Read(fs::path const& file) {
    return mevr::install::ReadFile(file).value_or("<missing>");
}

// The machine's processes never reach these tests (detect::SetGameRunningProbeForTests, set for the whole run): another
// session's game on this machine, starting or closing, can't be read for a moment and counted as the fake folder's, so an
// install refused "close it first" mid-test (TestBodies' uninstall, 2026-11-29 and 11-30). A test that needs a running game
// names its folder and game here (TestGameRunningRefuses).
struct FakeRunningGame {
    fs::path root;
    mevr::install::GameId game = mevr::install::GameId::LE1;
} gFakeRunning;

bool FakeGameRunningIn(fs::path const& root, mevr::install::GameId game) {
    return !gFakeRunning.root.empty() && game == gFakeRunning.game && root.lexically_normal() == gFakeRunning.root.lexically_normal();
}

void TestJson() {
    auto const v = json::Parse(R"({"a": [1, 2.5, -3e2], "s": "x\"y\\z\u00e9\ud83d\ude00", "t": true, "n": null, "o": {"k": "v"}})");
    ICHECK(v.has_value());
    if (!v) {
        return;
    }
    ICHECK(v->Get("a").Items().size() == 3);
    ICHECK(v->Get("a").Items()[1].AsNumber() == 2.5);
    ICHECK(v->Get("a").Items()[2].AsNumber() == -300.0);
    ICHECK(v->String("s") == "x\"y\\z\xC3\xA9\xF0\x9F\x98\x80");
    ICHECK(v->Bool("t"));
    ICHECK(v->Get("n").IsNull());
    ICHECK(v->Get("o").String("k") == "v");
    ICHECK(v->Get("missing").IsNull());
    // Round trip.
    auto const again = json::Parse(json::Write(*v));
    ICHECK(again.has_value() && json::Write(*again) == json::Write(*v));
    ICHECK(json::Write(json::Value(42)) == "42\n");
    // Errors.
    std::string error;
    ICHECK(!json::Parse("{\"a\": }", &error) && !error.empty());
    ICHECK(!json::Parse("[1, 2"));
    ICHECK(!json::Parse("{} x"));
    ICHECK(json::Parse("\xEF\xBB\xBF{}").has_value());  // a byte order mark

    json::ParseOptions const strict{true, true};
    // Legacy/default callers retain last-key-wins and floating-point tokens.
    auto const legacy = json::Parse(R"({"a":1,"a":2.5,"nested":{"x":1e2}})");
    auto const defaults = json::Parse(R"({"a":1,"a":2.5,"nested":{"x":1e2}})", json::ParseOptions{});
    ICHECK(legacy && defaults && legacy->Number("a") == 2.5 &&
           legacy->Get("nested").Number("x") == 100.0 && json::Write(*legacy) == json::Write(*defaults));
    for (auto text : {R"({"a":1,"a":2})", R"({"o":{"a":1,"\u0061":2}})",
                      R"([{"o":{"x":null,"x":false}}])", R"({"\ud83d\ude00":1,"\ud83d\ude00":2})"}) {
        error.clear();
        ICHECK(!json::Parse(text, strict, &error));
        ICHECK(error.find("duplicate object key") != std::string::npos);
        ICHECK(error.find("offset") != std::string::npos);
    }
    // Key uniqueness is per object, not global. Formatting/order is unrestricted.
    ICHECK(json::Parse(" {\n\"b\": {\"x\":1}, \"a\": {\"x\":2}\n} ", strict).has_value());
    ICHECK(json::Parse(R"({"a":1.0})", json::ParseOptions{true, false}).has_value());
    ICHECK(!json::Parse(R"({"a":1.0})", json::ParseOptions{false, true}));
    auto const duplicatesAllowed = json::Parse(R"({"a":1,"a":2})", json::ParseOptions{false, true});
    ICHECK(duplicatesAllowed && duplicatesAllowed->Number("a") == 2.0);
    for (auto token : {"0", "-0", "1", "-32768", "32767", "65535", "1000"}) {
        auto const integer = json::Parse(token, strict);
        ICHECK(integer && integer->GetKind() == json::Value::Kind::Number);
    }
    for (auto token : {"1.0", "0.0", "-0.0", "1e0", "1E+2", "-2e-1", "01", "-01", "+1", "1.", ".1", "--1"}) {
        ICHECK(!json::Parse(token, strict));
        ICHECK(!json::Parse(std::string("[{\"n\":") + token + "}]", strict));
    }
    auto const typed = json::Parse(R"({"t":true,"f":false,"n":null,"s":"1e0"})", strict);
    ICHECK(typed && typed->Get("t").GetKind() == json::Value::Kind::Bool && typed->Get("t").AsBool());
    ICHECK(typed && typed->Get("f").GetKind() == json::Value::Kind::Bool && !typed->Get("f").AsBool());
    ICHECK(typed && typed->Get("n").IsNull() && typed->String("s") == "1e0");
    ICHECK(json::Parse("\xEF\xBB\xBF{}", strict).has_value());
    ICHECK(!json::Parse(std::string(66, '[') + "0" + std::string(66, ']'), strict));
    // Non-finite numbers serialize as JSON null rather than non-standard NaN/inf tokens.
    ICHECK(json::Write(json::Value(std::numeric_limits<double>::quiet_NaN())) == "null\n");
    ICHECK(json::Write(json::Value(std::numeric_limits<double>::infinity())) == "null\n");
    ICHECK(json::Write(json::Value(-std::numeric_limits<double>::infinity())) == "null\n");
    ICHECK(json::Write(json::Value(-0.0)) == "0\n");
    // Manifest traversal rejection: path escapes, drive letters, and UNC paths must be refused.
    {
        using namespace mevr::install;
        auto badManifest = [](std::string_view text) {
            auto const parsed = json::Parse(text);
            return parsed.has_value() && !Manifest::FromJson(*parsed).has_value();
        };
        ICHECK(badManifest(R"({"schema":1,"files":[{"path":"../escape.dll","action":"added"}]})"));
        ICHECK(badManifest(R"({"schema":1,"files":[{"path":"C:/Windows/win.ini","action":"added"}]})"));
        ICHECK(badManifest(R"({"schema":1,"files":[{"path":"\\\\server\\share\\x.dll","action":"added"}]})"));
        ICHECK(badManifest(R"({"schema":1,"files":[{"path":"Game/ME1/a.dll","action":"renamed","from":"../../evil.dll"}]})"));
        ICHECK(badManifest(R"({"schema":1,"files":[{"path":"Game/ME1/a.dll","action":"replaced","backup":"../evil.bak"}]})"));
        ICHECK(badManifest(R"({"schema":1,"dirs":["../outside"]})"));
        ICHECK(badManifest(R"({"schema":1,"files":[{"path":".","action":"added"}]})"));
        ICHECK(badManifest(R"({"schema":1,"files":[{"path":"./","action":"added"}]})"));
        ICHECK(badManifest(R"({"schema":1,"dirs":["."]})"));
        ICHECK(badManifest(R"({"schema":1,"files":[{"path":"Game/ME1//a.dll","action":"added"}]})"));
        ICHECK(badManifest(R"({"schema":1,"files":[{"path":"Game/dir./a.dll","action":"added"}]})"));
        ICHECK(badManifest(R"({"schema":1,"files":[{"path":"Game/.. /a.dll","action":"added"}]})"));
        Layout const l{fs::path(L"C:\\FakeGame")};
        ICHECK(l.Full("../escape.dll").empty());
        ICHECK(l.Full("C:/Windows/win.ini").empty());
        ICHECK(l.Full(".").empty());
        ICHECK(l.Full("./").empty());
        ICHECK(!l.Full("Game/ME1/Binaries/Win64/ASI/LE1MEVR.asi").empty());
    }
}

void TestSteamVrSettings() {
    namespace sv = mevr::install::steamvr;
    std::string const paths = R"({"runtime":["","relative",42,"C:\\SteamVR"],"config":["D:\\Steam\\config"],"other":true})";
    ICHECK(sv::RuntimePath(paths) == std::optional<fs::path>(L"C:\\SteamVR"));
    ICHECK(sv::ConfigPath(paths) == std::optional<fs::path>(L"D:\\Steam\\config"));
    ICHECK(!sv::RuntimePath("{}"));
    ICHECK(!sv::RuntimePath(R"({"runtime":"C:\\SteamVR"})"));
    ICHECK(!sv::RuntimePath(R"({"runtime":["relative","C:\\bad\u0000path"]})"));
    ICHECK(!sv::RuntimePath("broken"));
    ICHECK(sv::RuntimePath("\xEF\xBB\xBF" R"({"runtime":["C:\\VR-\u00e9"]})") ==
           std::optional<fs::path>(L"C:\\VR-\u00e9"));

    // Byte-exact except for the target value: CRLF, BOM, escaping, nested values and high-precision numbers survive.
    std::string const original = "\xEF\xBB\xBF{\r\n   \"steam.app.1328670\" : {\r\n      \"motionSmoothingOverride\" : 1,\r\n"
        "      \"resolutionScale\" : 1.234567890123456789\r\n   },\r\n"
        "   \"steam.app.other\" : {\"motionSmoothingOverride\": 2},\r\n"
        "   \"steamvr\" : {\"motionSmoothing\":true,\"nested\":[{},[1,2],\"}\\\"{\"]}\r\n}\r\n";
    std::string expected = original;
    expected.replace(expected.find("Override\" : 1") + 12, 1, "2");
    auto const off = sv::EditSmoothing(original, sv::kApp, 2);
    ICHECK(off && *off == expected);
    if (off) {
        ICHECK(sv::EditSmoothing(*off, sv::kApp, 2) == off); // idempotent
        auto const inherit = sv::EditSmoothing(*off, sv::kApp, 0);
        ICHECK(inherit && json::Parse(*inherit)->Get(sv::kApp).Number("motionSmoothingOverride") == 0);
    }
    for (std::string const text : {"{}", "{\r\n}\r\n", "{\"other\": [1, {\"x\": 2}]}",
                                   "{\"steam.app.1328670\":{}}", "{\"steam.app.1328670\":{\n  \"keep\":true\n}}"}) {
        auto const changed = sv::EditSmoothing(text, sv::kApp, 2);
        ICHECK(changed.has_value());
        auto const parsed = changed ? json::Parse(*changed) : std::nullopt;
        ICHECK(parsed && parsed->Get(sv::kApp).Number("motionSmoothingOverride") == 2);
        if (parsed) {
            auto const before = json::Parse(text);
            for (auto const& [key, value] : before->Members()) {
                if (key != sv::kApp) ICHECK(json::Write(parsed->Get(key)) == json::Write(value));
            }
            ICHECK(sv::EditSmoothing(*changed, sv::kApp, 2) == changed);
        }
    }
    ICHECK(!sv::EditSmoothing("{", sv::kApp, 2));
    ICHECK(!sv::EditSmoothing("[]", sv::kApp, 2));
    ICHECK(!sv::EditSmoothing(R"({"steam.app.1328670":false})", sv::kApp, 2));
    ICHECK(!sv::EditSmoothing(R"({"steam.app.1328670":{},"steam.app.1328670":{}})", sv::kApp, 2));
    ICHECK(!sv::EditSmoothing(R"({"steam.app.1328670":{"motionSmoothingOverride":0,"motionSmoothingOverride":2}})", sv::kApp, 2));
    ICHECK(sv::EditSmoothing(R"({"steam.app.1328670":{"keep":"unchanged"}})", sv::kApp, 2) ==
           std::optional<std::string>(R"({"steam.app.1328670":{"keep":"unchanged", "motionSmoothingOverride" : 2}})"));
    ICHECK(!sv::EditSmoothing("{}", "bad\nkey", 2));
    ICHECK(!sv::EditSmoothing("{}", "", 2));
    ICHECK(!sv::EditSmoothing("{}", sv::kApp, 1)); // no force-on command
    ICHECK(sv::Smoothing("bad-command").code == 2); // usage never loads OpenVR or edits the machine
    ICHECK(sv::Smoothing("off", "bad\nkey").code == 2);
}

void TestIni() {
    std::string const gamer = "[SystemSettings]\r\nResX=1920\r\nResY=1080\r\nUseVSync=True\r\n; a comment\r\n\r\n[HDR]\r\nDesiredRange=DynamicRange_HDR\r\n";
    ICHECK(ini::Get(gamer, "SystemSettings", "ResX") == std::optional<std::string>("1920"));
    ICHECK(ini::Get(gamer, "systemsettings", "usevsync") == std::optional<std::string>("True"));
    ICHECK(!ini::Get(gamer, "SystemSettings", "Missing"));
    ICHECK(!ini::Get(gamer, "Nope", "ResX"));
    std::vector<ini::Edit> edits;
    std::string t = ini::Set(gamer, "SystemSettings", "UseVSync", "False", &edits);
    ICHECK(t.find("UseVSync=False\r\n") != std::string::npos);
    ICHECK(t.find("; a comment") != std::string::npos);
    t = ini::Set(t, "SystemSettings", "MotionBlur", "False", &edits);  // a new key: after the section's last line
    ICHECK(t.find("; a comment\r\nMotionBlur=False\r\n\r\n[HDR]") != std::string::npos);
    t = ini::Set(t, "Brand New", "Key", "1", &edits);  // a new section at the end
    ICHECK(t.find("\r\n\r\n[Brand New]\r\nKey=1\r\n") != std::string::npos);
    ICHECK(edits.size() == 3);
    ICHECK(edits[0].before == std::optional<std::string>("True") && edits[0].after == "False");
    ICHECK(!edits[1].before);
    // Setting the same value again records nothing; changing it again keeps the first "before".
    std::size_t const n = edits.size();
    t = ini::Set(t, "SystemSettings", "UseVSync", "False", &edits);
    ICHECK(edits.size() == n);
    t = ini::Set(t, "SystemSettings", "UseVSync", "0", &edits);
    ICHECK(edits.size() == n && edits[0].before == std::optional<std::string>("True") && edits[0].after == "0");
    // Revert puts back exactly the original.
    ICHECK(ini::Revert(t, edits) == gamer);
    // ...except a value the player changed since.
    std::string changed = ini::Set(t, "SystemSettings", "MotionBlur", "True");
    std::string const reverted = ini::Revert(changed, edits);
    ICHECK(ini::Get(reverted, "SystemSettings", "MotionBlur") == std::optional<std::string>("True"));
    ICHECK(ini::Get(reverted, "SystemSettings", "UseVSync") == std::optional<std::string>("True"));
    // Spaced style ("key = value") is kept for new keys in such a section; a file without a final line break.
    std::string const spaced = "[profile:Default]\nmenuKey = 45\nfpEnabled = 1";
    std::string s2 = ini::Set(spaced, "profile:Default", "menuKey", "220");
    ICHECK(s2 == "[profile:Default]\nmenuKey = 220\nfpEnabled = 1");
    s2 = ini::Set(s2, "profile:Default", "sfr2Metric", "1");
    ICHECK(s2 == "[profile:Default]\nmenuKey = 220\nfpEnabled = 1\nsfr2Metric = 1\n");
    ICHECK(ini::Sections("[a]\nx=1\n[b]\n").size() == 2);
    // A key the player's file repeats (in one section, and in a repeated section): every line is set, and each one's
    // own value comes back on revert (QA 2026-10-26: the second value was lost).
    std::string const dup = "[SystemSettings]\r\nUseVSync=True\r\nResX=1920\r\nUseVSync=Maybe\r\n\r\n[SystemSettings]\r\nUseVSync=1\r\n";
    std::vector<ini::Edit> dupEdits;
    std::string const dupSet = ini::Set(dup, "SystemSettings", "UseVSync", "False", &dupEdits);
    ICHECK(dupEdits.size() == 3 && dupEdits[1].occurrence == 1 && dupEdits[1].before == std::optional<std::string>("Maybe"));
    ICHECK(dupSet.find("UseVSync=True") == std::string::npos && dupSet.find("UseVSync=Maybe") == std::string::npos);
    ICHECK(ini::Revert(dupSet, dupEdits) == dup);
    // The player changes only the second line since: it stays theirs, the others come back.
    std::string const dupMine = ini::Revert(std::string(dupSet).replace(dupSet.find("UseVSync=False", dupSet.find("ResX")), 14, "UseVSync=Mine"), dupEdits);
    ICHECK(dupMine == "[SystemSettings]\r\nUseVSync=True\r\nResX=1920\r\nUseVSync=Mine\r\n\r\n[SystemSettings]\r\nUseVSync=1\r\n");
    // Recorded edits survive the manifest's JSON with their occurrence.
    mevr::install::Manifest m;
    mevr::install::FileEntry f;
    f.path = "x.ini";
    f.action = "edited";
    f.edits = dupEdits;
    m.files.push_back(f);
    auto const back = mevr::install::Manifest::FromJson(m.ToJson());
    ICHECK(back && back->files.size() == 1 && back->files[0].edits == dupEdits);
}

void TestHalcyonIni() {
    std::string const release = ini::HalcyonReleaseIni();
    ICHECK(ini::Sections(release).size() == 6);  // active, hotkeys, four slots
    for (char const* slot : {"profile:Default", "profile:Custom 1", "profile:Custom 2", "profile:Custom 3"}) {
        ICHECK(ini::Get(release, slot, "menuKey") == std::optional<std::string>("220"));
        ICHECK(ini::Get(release, slot, "combatHeadAim") == std::optional<std::string>("0"));
        ICHECK(ini::Get(release, slot, "sfr2Metric") == std::optional<std::string>("1"));
    }
    ICHECK(ini::Get(release, "hotkeys", "enabled") == std::optional<std::string>("0"));
    // The fixes change nothing on our own file.
    ICHECK(ini::FixHalcyonIni(release) == release);
    // A player's file: only the fixed keys change; every other value (a tuned eye distance, a profile's resolution,
    // their sfr2Metric = 0) stays.
    std::string const player =
        "[active]\r\nprofile=Custom 1\r\n\r\n[hotkeys]\r\nenabled=1\r\nprofile0=112\r\n\r\n[profile:Default]\r\nmenuKey = 45\r\n"
        "combatHeadAim = 1\r\nsfr2HalfEyeUU = 2.9\r\nhudPanelFollowDeg = 50.0\r\n\r\n[profile:Custom 1]\r\nmenuKey = 220\r\nsfr2Metric = 0\r\n"
        "sfr2ResX = 2824\r\n";
    std::vector<ini::Edit> edits;
    std::string const fixed = ini::FixHalcyonIni(player, &edits);
    ICHECK(ini::Get(fixed, "hotkeys", "enabled") == std::optional<std::string>("0"));
    ICHECK(ini::Get(fixed, "profile:Default", "menuKey") == std::optional<std::string>("220"));
    ICHECK(ini::Get(fixed, "profile:Default", "combatHeadAim") == std::optional<std::string>("0"));
    ICHECK(ini::Get(fixed, "profile:Default", "hudPanelFollowDeg") == std::optional<std::string>("70.0"));
    ICHECK(ini::Get(fixed, "profile:Default", "sfr2Metric") == std::optional<std::string>("1"));
    ICHECK(ini::Get(fixed, "profile:Default", "sfr2HalfEyeUU") == std::optional<std::string>("2.9"));
    ICHECK(ini::Get(fixed, "profile:Custom 1", "sfr2Metric") == std::optional<std::string>("0"));
    ICHECK(ini::Get(fixed, "profile:Custom 1", "sfr2ResX") == std::optional<std::string>("2824"));
    ICHECK(ini::Get(fixed, "active", "profile") == std::optional<std::string>("Custom 1"));
    // Default: hotkeys, menuKey, combatHeadAim, makoHeadAim (missing: added as 0), the follow, sfr2Metric, and as a slot
    // without sfr2Metric (never written by this mod) firstRunDone, vrMode, fpEnabled, mirrorPresentEvery, depthPopKeyEnabled;
    // Custom 1 (sparse, but ours: it has sfr2Metric): combatHeadAim and makoHeadAim added as 0, firstRunDone, and the three
    // keys whose code default isn't a fresh install's (fpEnabled, mirrorPresentEvery, depthPopKeyEnabled), not vrMode.
    ICHECK(ini::Get(fixed, "profile:Default", "makoHeadAim") == std::optional<std::string>("0"));
    ICHECK(ini::Get(fixed, "profile:Custom 1", "combatHeadAim") == std::optional<std::string>("0"));
    ICHECK(ini::Get(fixed, "profile:Custom 1", "makoHeadAim") == std::optional<std::string>("0"));
    ICHECK(ini::Get(fixed, "profile:Custom 1", "fpEnabled") == std::optional<std::string>("1"));
    ICHECK(!ini::Get(fixed, "profile:Custom 1", "vrMode"));
    ICHECK(edits.size() == 17);
    ICHECK(ini::Revert(fixed, edits) == player);
    // A slot with nothing but a resolution gets the menu key and no head aim (else Halcyon's defaults: Insert, head aim).
    std::string const sparse = "[profile:Custom 2]\r\nsfr2ResX = 2824\r\n";
    std::string const sparseFixed = ini::FixHalcyonIni(sparse);
    ICHECK(ini::Get(sparseFixed, "profile:Custom 2", "menuKey") == std::optional<std::string>("220"));
    ICHECK(ini::Get(sparseFixed, "profile:Custom 2", "combatHeadAim") == std::optional<std::string>("0"));
    ICHECK(ini::Get(sparseFixed, "profile:Custom 2", "makoHeadAim") == std::optional<std::string>("0"));
    ICHECK(sparseFixed.find("sfr2ResX = 2824\r\nmenuKey = 220\r\n") != std::string::npos);  // the slot's own spacing
    // The resolution in every slot that has the keys.
    std::string const res = ini::SetHalcyonResolution(release, 2824, 2880);
    ICHECK(ini::Get(res, "profile:Custom 3", "sfr2ResY") == std::optional<std::string>("2880"));
    ICHECK(ini::Get(res, "profile:Default", "expectedResX") == std::optional<std::string>("2824"));
    ICHECK(ini::Get(res, "profile:Default", "monoResX") == std::optional<std::string>("3840"));
}

// Upgrading from Halcyon's upstream MELE-VR (research/33 section 9): a MELEVR.ini this mod never wrote (no sfr2Metric in a
// slot) gets a fresh install's mode, first person, welcome, mirror rate and depth-pop key in every slot; everything else
// stays; a slot this mod wrote keeps the player's own choices; the edits revert to the file exactly.
void TestUpstreamHalcyonIni() {
    // Upstream's file, in the shape of its release MELEVR.ini after its MELE-VR.bat (AER in one slot, DIBR in another,
    // third person, its welcome not seen, Insert, head aim on, the mirror every frame, the depth-pop key on), with values a
    // player tuned there, LF line endings as Halcyon's own save writes them.
    std::string const upstream =
        "; MELE VR config - written by the in-headset menu.\n\n[active]\nprofile=Custom 1\n\n[hotkeys]\nenabled=1\nprofile0=112\n\n"
        "[profile:Default]\nvrMode = 1\nsfr2ResX = 4096\nsfr2ResY = 4250\nexpectedResX = 3072\nexpectedResY = 3188\nfirstRunDone = 0\n"
        "menuKey = 45\nfpEnabled = 0\ncombatHeadAim = 1\nmakoHeadAim = 1\nmirrorPresentEvery = 1\ndepthPopKeyEnabled = 1\nsfr2HalfEyeUU = 3.4\n"
        "hudPanelWidthM = 1.15\n\n"
        "[profile:Custom 1]\nvrMode = 3\nfirstRunDone = 1\nfpEnabled = 0\nmirrorPresentEvery = 4\nleanGain = 1.5\n";
    std::vector<ini::Edit> edits;
    std::string const fixed = ini::FixHalcyonIni(upstream, &edits);
    std::string const fresh = ini::HalcyonReleaseIni();
    for (char const* slot : {"profile:Default", "profile:Custom 1"}) {
        // What a fresh install writes, key for key.
        for (char const* key : {"vrMode", "firstRunDone", "menuKey", "fpEnabled", "combatHeadAim", "makoHeadAim", "mirrorPresentEvery",
                 "depthPopKeyEnabled", "sfr2Metric"}) {
            ICHECK(ini::Get(fixed, slot, key) == ini::Get(fresh, "profile:Default", key));
        }
    }
    // The player's own values stay: tuning, the resolution, the active profile.
    ICHECK(ini::Get(fixed, "profile:Default", "sfr2HalfEyeUU") == std::optional<std::string>("3.4"));
    ICHECK(ini::Get(fixed, "profile:Default", "hudPanelWidthM") == std::optional<std::string>("1.15"));
    ICHECK(ini::Get(fixed, "profile:Default", "sfr2ResX") == std::optional<std::string>("4096"));
    ICHECK(ini::Get(fixed, "profile:Custom 1", "leanGain") == std::optional<std::string>("1.5"));
    ICHECK(ini::Get(fixed, "active", "profile") == std::optional<std::string>("Custom 1"));
    ICHECK(fixed.find("\r") == std::string::npos);  // the file's own line endings
    // Every edit recorded; reverted, the file is upstream's again byte for byte.
    ICHECK(ini::Revert(fixed, edits) == upstream);
    // Once fixed, the slots are ours (sfr2Metric): a second pass changes nothing.
    std::vector<ini::Edit> again;
    ICHECK(ini::FixHalcyonIni(fixed, &again) == fixed && again.empty());
    // A slot this mod wrote (it has sfr2Metric): Depth (DIBR), third person and the mirror every frame chosen in our menu
    // stay; only the welcome is marked seen.
    std::string const ours = "[profile:Default]\r\nvrMode = 3\r\nfirstRunDone = 0\r\nmenuKey = 220\r\nfpEnabled = 0\r\ncombatHeadAim = 0\r\n"
                             "makoHeadAim = 0\r\nmirrorPresentEvery = 1\r\ndepthPopKeyEnabled = 1\r\nsfr2Metric = 1\r\n";
    std::vector<ini::Edit> oursEdits;
    std::string const oursFixed = ini::FixHalcyonIni(ours, &oursEdits);
    ICHECK(ini::Get(oursFixed, "profile:Default", "vrMode") == std::optional<std::string>("3"));
    ICHECK(ini::Get(oursFixed, "profile:Default", "fpEnabled") == std::optional<std::string>("0"));
    ICHECK(ini::Get(oursFixed, "profile:Default", "mirrorPresentEvery") == std::optional<std::string>("1"));
    ICHECK(ini::Get(oursFixed, "profile:Default", "depthPopKeyEnabled") == std::optional<std::string>("1"));
    ICHECK(ini::Get(oursFixed, "profile:Default", "firstRunDone") == std::optional<std::string>("1"));
    ICHECK(oursEdits.size() == 1);
    // src/halcyon/le1/runtime/MELEVR.ini's shape (the old starting file: no sfr2Metric, Insert, third person): normalised too.
    std::string const old = "[profile:Default]\r\nvrMode = 2\r\nmenuKey = 45\r\nfirstRunDone = 0\r\nfpEnabled = 0\r\ndepthPopKeyEnabled = 1\r\n";
    std::string const oldFixed = ini::FixHalcyonIni(old);
    ICHECK(ini::Get(oldFixed, "profile:Default", "fpEnabled") == std::optional<std::string>("1"));
    ICHECK(ini::Get(oldFixed, "profile:Default", "depthPopKeyEnabled") == std::optional<std::string>("0"));
    ICHECK(ini::Get(oldFixed, "profile:Default", "mirrorPresentEvery") == std::optional<std::string>("2"));
    ICHECK(ini::Get(oldFixed, "profile:Default", "vrMode") == std::optional<std::string>("2"));
}

// The setup's launch decisions (research/33 section 9): the game's first start, the VR runtime before the game.
void TestFirstStartAndRuntime() {
    namespace fst = mevr::install::launch::first_start;
    namespace rs = mevr::install::launch::runtime_start;
    auto next = [](double since, bool running, bool file, double seen) {
        fst::Observation o;
        o.sinceLaunchS = since;
        o.gameRunning = running;
        o.fileExists = file;
        o.sinceSeenS = seen;
        return fst::Next(o);
    };
    ICHECK(next(1, false, false, -1) == fst::Phase::Starting);                           // just launched
    ICHECK(next(fst::kStartGraceS + 1, false, false, -1) == fst::Phase::Closed);         // it never came
    ICHECK(next(30, true, false, 0) == fst::Phase::WaitingForFile);                     // at its intro, no file yet
    ICHECK(next(31, false, false, 1) == fst::Phase::WaitingForFile);                    // gone a moment (a restart through the EA app)
    ICHECK(next(60, false, false, fst::kGoneGraceS + 1) == fst::Phase::Closed);          // gone for good without the file
    ICHECK(next(90, true, true, 0) == fst::Phase::WaitingForQuit);                      // the file is there: the player quits
    ICHECK(next(95, false, true, 2) == fst::Phase::Apply);                              // quit: apply
    ICHECK(next(0, false, true, -1) == fst::Phase::Apply);                              // the file was already there
    ICHECK(next(fst::kFileTimeoutS + 1, true, false, 0) == fst::Phase::TimedOut);
    ICHECK(next(fst::kQuitTimeoutS + 1, true, true, 0) == fst::Phase::TimedOut);
    ICHECK(fst::Finished(fst::Phase::Apply) && fst::Finished(fst::Phase::Closed) && fst::Finished(fst::Phase::TimedOut));
    ICHECK(!fst::Finished(fst::Phase::Starting) && !fst::Finished(fst::Phase::WaitingForFile) && !fst::Finished(fst::Phase::WaitingForQuit));
    for (fst::Phase p : {fst::Phase::Starting, fst::Phase::WaitingForFile, fst::Phase::WaitingForQuit, fst::Phase::Apply, fst::Phase::Closed,
             fst::Phase::TimedOut}) {
        ICHECK(std::string(fst::PhaseText(p)).size() > 10);
    }
    // SteamVR: started and waited for; its starter from the OpenXR manifest's folder.
    std::string const steamManifest = "C:\\Program Files (x86)\\Steam\\steamapps\\common\\SteamVR\\steamxr_win64.json";
    rs::Plan const steam = rs::PlanFor("SteamVR", steamManifest);
    ICHECK(steam.action == rs::Action::StartSteamVr);
    ICHECK(steam.exe == fs::path(L"C:\\Program Files (x86)\\Steam\\steamapps\\common\\SteamVR\\bin\\win64\\vrstartup.exe"));
    ICHECK(steam.advice.find("SteamVR") != std::string::npos);
    ICHECK(rs::SteamVrStartup("").empty());
    // The others: the player starts them; the advice names what.
    rs::Plan const meta = rs::PlanFor("Meta", "C:\\Program Files\\Oculus\\Support\\oculus-runtime\\oculus_openxr_64.json");
    ICHECK(meta.action == rs::Action::AskPlayer && meta.exe.empty() && meta.advice.find("Meta Quest Link") != std::string::npos);
    ICHECK(rs::PlanFor("Virtual Desktop", "x").advice.find("Virtual Desktop") != std::string::npos);
    ICHECK(rs::PlanFor("Other", "x").action == rs::Action::AskPlayer);
    ICHECK(rs::PlanFor("", "").action == rs::Action::None && !rs::PlanFor("", "").advice.empty());
    // Up = server and compositor; the wait is bounded and never blocks the launch.
    ICHECK(rs::SteamVrUp(true, true) && !rs::SteamVrUp(true, false) && !rs::SteamVrUp(false, true));
    ICHECK(rs::Step(false, 0) == rs::Gate::Wait);
    ICHECK(rs::Step(false, rs::kSteamVrWaitS - 0.5) == rs::Gate::Wait);
    ICHECK(rs::Step(true, 3) == rs::Gate::Go);
    ICHECK(rs::Step(false, rs::kSteamVrWaitS) == rs::Gate::GoTimedOut);
    ICHECK(rs::Step(false, 5, 4) == rs::Gate::GoTimedOut);
    // Whose game is running: a path under the root (any case, either slash), not a sibling folder with the same prefix.
    namespace d = mevr::install::detect;
    fs::path const root = L"C:\\Games\\Mass Effect Legendary Edition";
    ICHECK(d::PathUnder(L"C:\\Games\\Mass Effect Legendary Edition\\Game\\ME1\\Binaries\\Win64\\MassEffect1.exe", root));
    ICHECK(d::PathUnder(L"c:/games/mass effect legendary edition/Game/Launcher/MassEffectLauncher.exe", root));
    ICHECK(d::PathUnder(L"\\\\?\\C:\\Games\\Mass Effect Legendary Edition\\Game\\ME1\\Binaries\\Win64\\MassEffect1.exe", root));
    ICHECK(d::PathUnder(L"C:\\Games\\Mass Effect Legendary Edition\\x.exe", L"C:\\Games\\Mass Effect Legendary Edition\\"));
    ICHECK(!d::PathUnder(L"C:\\Games\\Mass Effect Legendary Edition 2\\Game\\ME1\\Binaries\\Win64\\MassEffect1.exe", root));
    ICHECK(!d::PathUnder(L"D:\\Other\\MassEffect1.exe", root));
    ICHECK(!d::PathUnder(root, root));
    ICHECK(!d::PathUnder(L"", root));
}

void TestGameSettings() {
    namespace st = mevr::install::settings;
    namespace ms = mevr::vr::menu_settings;
    // The ladder matches the in-game menu's.
    for (char const* tier : {"low", "performance", "balanced", "sharp", "max"}) {
        st::Target const t = st::TargetFor(tier, 0, 0);
        ICHECK(t.width == ms::QualityWidth(tier) && t.height == ms::EyeHeight(t.width));
    }
    ICHECK(st::TargetFor("performance", 0, 0).height == 3188);
    st::Target const automatic = st::TargetFor("auto", 0, 0);
    ICHECK(automatic.width == 2048 && automatic.height == 2124);
    ICHECK(st::TargetFor("auto", 4096, 4096).width == automatic.width);  // Automatic waits for the active runtime
    st::Target const vdxr = st::TargetFor("headset", 2688, 2880);
    ICHECK(vdxr.width == 2284 && vdxr.height == 2448);
    ICHECK((ms::FirstStartSize(true, false, {automatic.width, automatic.height}, 2688, 2880) == ms::Size{vdxr.width, vdxr.height}));
    ICHECK(st::TargetFor("headset", 2824, 2880).width == 2400 && st::TargetFor("headset", 2824, 2880).height == 2448);  // 0.85, FSR
    ICHECK(st::TargetFor("headset", 2064, 2208).width == 1754 && st::TargetFor("headset", 2064, 2208).height == 1876);
    ICHECK(st::TargetFor("headset", 0, 0).width == 0);
    ICHECK(st::TargetFor("keep", 1, 1).width == 0);
    std::string const original = "[SystemSettings]\r\nResX=2560\r\nResY=1440\r\nFullscreen=True\r\nUseVSync=True\r\nMotionBlur=True\r\n"
                                 "FilmGrain=True\r\n\r\n[HDR]\r\nDesiredRange=DynamicRange_HDR\r\n";
    st::Choices choices;
    choices.target = st::TargetFor("performance", 0, 0);
    std::vector<ini::Edit> edits;
    std::string const applied = st::ApplyGamerSettings(original, choices, &edits);
    st::Current const now = st::Read(applied);
    ICHECK(now.resX == 3072 && now.resY == 3188);
    ICHECK(now.borderless && !now.vsync && !now.motionBlur && !now.filmGrain && !now.hdr);
    ICHECK(ini::Get(applied, "SystemSettings", "Fullscreen") == std::optional<std::string>("False"));
    ICHECK(ini::Revert(applied, edits) == original);
    // "keep": the resolution stays.
    st::Choices keep;
    ICHECK(st::Read(st::ApplyGamerSettings(original, keep, nullptr)).resX == 2560);
    std::string const engine = "[Engine.Engine]\r\nbSmoothFrameRate=TRUE\r\n[Engine.GameEngine]\r\nSmoothFrameRate=TRUE\r\nMaxSmoothedFrameRate=62\r\n";
    std::vector<ini::Edit> engineEdits;
    std::string const e2 = st::ApplyEngineSettings(engine, choices, &engineEdits);
    ICHECK(ini::Get(e2, "Engine.GameEngine", "SmoothFrameRate") == std::optional<std::string>("FALSE"));
    ICHECK(ini::Get(e2, "Engine.Engine", "bSmoothFrameRate") == std::optional<std::string>("TRUE"));
    ICHECK(ini::Sections(e2).size() == 2);  // no [SystemSettings] of ours in a file that has none
    ICHECK(ini::Revert(e2, engineEdits) == engine);
    // BIOEngine.ini's [SystemSettings]: the game's copy of its live settings, which it rewrites during play with the VR values
    // (research/33 section 13: Uninstall left ResX/ResY there). Setup records those keys in the game's spelling, so after the
    // game's rewrite (the same text) Revert gives the player's file back; UseVsync and [HDR], which the game doesn't copy, stay.
    std::string const bioEngine =
        "[Engine.GameEngine]\r\nSmoothFrameRate=TRUE\r\n\r\n[SystemSettings]\r\nDynamicShadows=True\r\nMotionBlur=True\r\nUseVsync=True\r\n"
        "Fullscreen=False\r\nMaxAnisotropy=4\r\nResX=2118\r\nResY=2160\r\nFoliageDrawRadiusMultiplier=1.000000\r\n\r\n[HDR]\r\n"
        "DesiredRange=DynamicRange_Auto\r\n";
    std::vector<ini::Edit> bioEdits;
    std::string const played = st::ApplyEngineSettings(bioEngine, choices, &bioEdits);
    ICHECK(ini::Get(played, "SystemSettings", "ResX") == std::optional<std::string>("3072"));
    ICHECK(ini::Get(played, "SystemSettings", "ResY") == std::optional<std::string>("3188"));
    ICHECK(ini::Get(played, "SystemSettings", "DynamicShadows") == std::optional<std::string>("False"));
    ICHECK(ini::Get(played, "SystemSettings", "MotionBlur") == std::optional<std::string>("False"));
    ICHECK(ini::Get(played, "SystemSettings", "MaxAnisotropy") == std::optional<std::string>("16"));
    ICHECK(ini::Get(played, "SystemSettings", "FoliageDrawRadiusMultiplier") == std::optional<std::string>("0.500000"));
    ICHECK(ini::Get(played, "SystemSettings", "UseVsync") == std::optional<std::string>("True"));
    ICHECK(ini::Get(played, "HDR", "DesiredRange") == std::optional<std::string>("DynamicRange_Auto"));
    ICHECK(ini::Get(played, "Engine.GameEngine", "SmoothFrameRate") == std::optional<std::string>("FALSE"));
    ICHECK(ini::Revert(played, bioEdits) == bioEngine);
    // Motion blur stays recorded when the player keeps it in GamerSettings: the mod's `scale set` turns it off anyway, and the
    // game copies that. "keep" leaves the resolution alone; the player changing a value since keeps theirs.
    st::Choices keepBlur;
    keepBlur.motionBlurOff = false;
    std::vector<ini::Edit> keepEdits;
    std::string const kept = st::ApplyEngineSettings(bioEngine, keepBlur, &keepEdits);
    ICHECK(ini::Get(kept, "SystemSettings", "MotionBlur") == std::optional<std::string>("False"));
    ICHECK(ini::Get(kept, "SystemSettings", "ResX") == std::optional<std::string>("2118"));
    std::string const changed = ini::Set(kept, "SystemSettings", "FoliageDrawRadiusMultiplier", "0.750000");
    ICHECK(ini::Get(ini::Revert(changed, keepEdits), "SystemSettings", "FoliageDrawRadiusMultiplier") == std::optional<std::string>("0.750000"));
    ICHECK(ini::Get(ini::Revert(changed, keepEdits), "SystemSettings", "DynamicShadows") == std::optional<std::string>("True"));

    // What the mod writes after the install (research/33 section 13): the first VR start's eye size and our menu's resolution
    // go through Halcyon's profile into GamerSettings.ini (the game copies them into BIOEngine.ini), Halcyon's depth of field
    // at every launch. Uninstall puts the player's values back over those (ModWrites), never over the player's own.
    std::string const halcyon = "[profile:Default]\nsfr2ResX = 2824\nsfr2ResY = 2880\nmonoResX = 3840\nmonoResY = 2160\nexpectedResX = 0\n";
    ini::Ours const mod = st::ModWrites(halcyon);
    st::Choices autoChoice;
    autoChoice.target = st::TargetFor("auto", 0, 0);
    autoChoice.eyeSizeAtFirstStart = true;
    std::vector<ini::Edit> autoEdits;
    std::string const installed = st::ApplyGamerSettings(original, autoChoice, &autoEdits);
    std::string afterPlay = ini::Set(ini::Set(installed, "SystemSettings", "ResX", "2824"), "SystemSettings", "ResY", "2880");
    afterPlay = ini::Set(afterPlay, "SystemSettings", "DepthOfField", "True");  // Halcyon adds the line when it's missing
    ICHECK(ini::Revert(afterPlay, autoEdits) != original);  // the gap: the eye size and the line stayed
    ICHECK(ini::Revert(afterPlay, autoEdits, mod) == original);
    // A resolution the player chose in the game's own options (none of Halcyon's) stays theirs.
    std::string const own = ini::Set(installed, "SystemSettings", "ResX", "1920");
    ICHECK(ini::Get(ini::Revert(own, autoEdits, mod), "SystemSettings", "ResX") == std::optional<std::string>("1920"));
    // "keep": ResX/ResY and DepthOfField recorded as they are, nothing changed for them; the mod's later values put back.
    std::string const withDof = "[SystemSettings]\r\nResX=2560\r\nResY=1440\r\nDepthOfField=False\r\n\r\n[HDR]\r\nDesiredRange=DynamicRange_SDR\r\n";
    std::vector<ini::Edit> keepResEdits;
    std::string const keptInstall = st::ApplyGamerSettings(withDof, keep, &keepResEdits);
    ICHECK(ini::Get(keptInstall, "SystemSettings", "ResX") == std::optional<std::string>("2560"));
    ICHECK(ini::Get(keptInstall, "SystemSettings", "DepthOfField") == std::optional<std::string>("False"));
    std::string modded = ini::Set(ini::Set(keptInstall, "SystemSettings", "ResX", "3840"), "SystemSettings", "ResY", "2160");
    modded = ini::Set(modded, "SystemSettings", "DepthOfField", "True");
    ICHECK(ini::Revert(modded, keepResEdits, mod) == withDof);
    ICHECK(ini::Revert(keptInstall, keepResEdits, mod) == withDof);  // nothing written since: the same file
    // Only [SystemSettings]; a value never in Halcyon's profiles isn't the mod's; "0" (expectedResX unset) never is.
    ICHECK(!mod(ini::Edit{"Other", "ResX", std::string("1"), "1", 0}, "2824"));
    ICHECK(!mod(ini::Edit{"SystemSettings", "ResX", std::string("1"), "1", 0}, "0"));
    ICHECK(mod(ini::Edit{"SystemSettings", "resy", std::string("1"), "1", 0}, "2160"));
    ICHECK(!st::ModWrites("")(ini::Edit{"SystemSettings", "ResX", std::string("1"), "1", 0}, "2824"));
    // ini::Record: once per key, an earlier edit wins.
    std::vector<ini::Edit> recorded;
    ini::Record(withDof, "SystemSettings", "ResX", &recorded);
    ini::Record(withDof, "SystemSettings", "ResX", &recorded);
    ini::Record(withDof, "SystemSettings", "Missing", &recorded);
    ICHECK(recorded.size() == 2 && recorded[0].before == std::optional<std::string>("2560") && recorded[0].after == "2560" &&
           !recorded[1].before && recorded[1].after.empty());
}

void TestDetect() {
    namespace d = mevr::install::detect;
    using mevr::install::GameId;
    std::string const vdf = "\"libraryfolders\"\n{\n\t\"0\"\n\t{\n\t\t\"path\"\t\t\"C:\\\\Program Files (x86)\\\\Steam\"\n\t\t\"apps\"\n\t\t{\n"
                            "\t\t\t\"1328670\"\t\t\"123\"\n\t\t}\n\t}\n\t\"1\"\n\t{\n\t\t\"path\"\t\t\"D:\\\\SteamLibrary\"\n\t}\n}\n";
    auto const libs = d::SteamLibraries(vdf);
    ICHECK(libs.size() == 2);
    if (libs.size() == 2) {
        ICHECK(libs[0] == fs::path(L"C:\\Program Files (x86)\\Steam"));
        ICHECK(libs[1] == fs::path(L"D:\\SteamLibrary"));
    }
    ICHECK(d::AppManifestInstallDir("\"AppState\"\n{\n\t\"appid\"\t\t\"1328670\"\n\t\"installdir\"\t\t\"Mass Effect Legendary Edition\"\n}\n") ==
        std::optional<std::string>("Mass Effect Legendary Edition"));
    ICHECK(!d::AppManifestInstallDir("{}"));
    // Versions.
    ICHECK(d::ParseVersion("2.0.0.48602") == std::optional<mevr::ModuleVersion>(mevr::kSupportedGameVersion));
    ICHECK(!d::ParseVersion("2.0.0"));
    ICHECK(!d::ParseVersion("2.0.0.x"));
    ICHECK(d::CheckVersion({}, GameId::LE1, d::ParseVersion("2.0.0.48602")) == d::VersionCheck::Supported);
    ICHECK(d::CheckVersion({}, GameId::LE1, d::ParseVersion("2.0.0.48603")) == d::VersionCheck::Different);
    ICHECK(d::CheckVersion({}, GameId::LE1, std::nullopt) == d::VersionCheck::Missing);
    // The loader in front of the game.
    d::DllIdentity rad{true, "RAD Game Tools, Inc.", "Bink and Smacker", "RAD Video Tools"};
    d::DllIdentity lebp{true, "ME3Tweaks", "LEBinkProxy (RELEASE)", "A multifunctional proxy DLL"};
    d::DllIdentity ours{true, "MEVR", "MEVR ASI loader", "bink2w64.dll proxy"};  // up to 2026-11-05
    d::DllIdentity oursSigned{true, "MEVR", "MEVR", "MEVR ASI loader (bink2w64.dll proxy)"};  // one product name (code signing)
    d::DllIdentity other{true, "Someone", "Some proxy", ""};
    ICHECK(d::ClassifyBink(rad, false) == d::BinkState::Original);
    ICHECK(d::ClassifyBink(rad, true) == d::BinkState::Original);
    ICHECK(d::ClassifyBink(lebp, true) == d::BinkState::LEBinkProxy);
    ICHECK(d::ClassifyBink(lebp, false) == d::BinkState::Broken);
    ICHECK(d::ClassifyBink(ours, true) == d::BinkState::Ours);
    ICHECK(d::ClassifyBink(oursSigned, true) == d::BinkState::Ours);
    ICHECK(d::ClassifyBink(other, true) == d::BinkState::OtherProxy);
    ICHECK(d::ClassifyBink(d::DllIdentity{}, true) == d::BinkState::Missing);
    // OpenXR runtimes.
    ICHECK(d::ClassifyRuntime("C:\\Program Files (x86)\\Steam\\steamapps\\common\\SteamVR\\steamxr_win64.json", "") == "SteamVR");
    ICHECK(d::ClassifyRuntime("C:\\Program Files\\Oculus\\Support\\oculus-runtime\\oculus_openxr_64.json", "") == "Meta");
    ICHECK(d::ClassifyRuntime("C:\\Program Files\\VirtualDesktopXR\\virtualdesktop-openxr.json", "") == "Virtual Desktop");
    ICHECK(d::ClassifyRuntime("C:\\WINDOWS\\system32\\MixedRealityRuntime.json", "") == "Windows Mixed Reality");
    ICHECK(d::ClassifyRuntime("C:\\x\\runtime.json", "SteamVR") == "SteamVR");
    ICHECK(d::ClassifyRuntime("C:\\x\\something.json", "") == "Other");
    ICHECK(d::ClassifyRuntime("", "") == "");
    // The headset's size from Halcyon's log: the last session's line.
    std::string const log = "2026-10-22 | [XR] recommended eye image 2064x2096; game render source ...\r\n"
                            "2026-10-23 00:16:39.327 | [XR] recommended eye image 2824x2880; game render source 3072x3188; using eye\r\n";
    ICHECK(d::EyeSizeFromHalcyonLog(log) == std::optional<d::EyeSize>(d::EyeSize{2824, 2880}));
    ICHECK(!d::EyeSizeFromHalcyonLog("nothing here"));
    ICHECK(!d::EyeSizeFromHalcyonLog("recommended eye image 0x0"));
}

void TestLaunch() {
    namespace l = mevr::install::launch;
    l::LauncherConfig const c = l::ParseLauncherConfig("EnglishVOEnabled=true\r\nLanguage=de_DE\r\nSubtitleSize=26\r\n");
    ICHECK(c.language == "de_DE" && c.englishVoices && c.subtitleSize == 26);
    ICHECK(l::Le1Language(c) == "GE");
    ICHECK(l::Le1Language(l::ParseLauncherConfig("Language=de_DE\n")) == "DE");
    ICHECK(l::Le1Language(l::ParseLauncherConfig("")) == "INT");
    ICHECK(l::Le1Language(l::ParseLauncherConfig("Language=xx_XX")) == "INT");
    ICHECK(l::Le1Arguments(l::LauncherConfig{}) == L"-NoHomeDir -SeekFreeLoadingPCConsole -locale {locale} -Subtitles 20 -OVERRIDELANGUAGE=INT");
    ICHECK(l::Le1Arguments(c) == L"-NoHomeDir -SeekFreeLoadingPCConsole -locale {locale} -Subtitles 26 -OVERRIDELANGUAGE=GE");
    ICHECK(c.languageSet && !l::ParseLauncherConfig("SubtitleSize=26\n").languageSet);
    // Steam's language for the game when the launcher's file names none (an Italian player got English, 2026-12).
    std::string_view const manifest =
        "\"AppState\"\n{\n\t\"appid\"\t\t\"1328670\"\n\t\"UserConfig\"\n\t{\n\t\t\"language\"\t\t\"italian\"\n\t}\n"
        "\t\"MountedConfig\"\n\t{\n\t\t\"language\"\t\t\"english\"\n\t}\n}\n";
    ICHECK(l::SteamLanguageLocale(manifest) == std::optional<std::string>("it_IT"));
    ICHECK(l::SteamLanguageLocale("\"UserConfig\"\n{\n}\n\"MountedConfig\"\n{\n\"language\" \"German\"\n}\n") ==
           std::optional<std::string>("de_DE"));
    ICHECK(!l::SteamLanguageLocale("\"UserConfig\" { \"language\" \"klingon\" }"));
    ICHECK(!l::SteamLanguageLocale(""));
    ICHECK(l::SteamManifestPath(L"D:\\SteamLibrary\\steamapps\\common\\Mass Effect Legendary Edition") ==
           std::filesystem::path(L"D:\\SteamLibrary\\steamapps\\appmanifest_1328670.acf"));
    {
        // ReadLauncherConfig with a game root: a temp library whose manifest says Italian. Only when the player's own
        // LauncherConfig.cfg names no language (this machine's may), so the check is on the manifest path alone.
        std::filesystem::path const library = mevr::tests::TempRoot() / L"steamlib" / L"steamapps";
        std::filesystem::path const root = library / L"common" / L"Mass Effect Legendary Edition";
        std::filesystem::create_directories(root);
        { std::ofstream(library / L"appmanifest_1328670.acf", std::ios::binary) << manifest; }
        l::LauncherConfig const fromSteam = l::ReadLauncherConfig(root);
        ICHECK(fromSteam.languageSet || fromSteam.language == "it_IT");
        ICHECK(l::GameLanguage(2, l::LauncherConfig{.language = "it_IT"}) == "ITA");
        ICHECK(l::GameLanguage(1, l::LauncherConfig{.language = "it_IT"}) == "IT");
    }
    // The launcher's command line as our loader's autoboot reads it (research/33 section 12): what Steam passes for
    // `-applaunch 1328670 -game 1 -autoterminate`, and what the EA app or a player's shortcut might add around it.
    l::LauncherBoot const boot = l::ParseLauncherArgs({L"-game", L"1", L"-autoterminate"});
    ICHECK(boot.game == 1 && boot.autoTerminate);
    ICHECK(l::ParseLauncherArgs({L"-GAME", L"1"}).game == 1 && !l::ParseLauncherArgs({L"-GAME", L"1"}).autoTerminate);
    ICHECK(l::ParseLauncherArgs({L"-game=2"}).game == 2);
    ICHECK(l::ParseLauncherArgs({L"-x", L"-game", L"3", L"-y"}).game == 3);
    ICHECK(!l::ParseLauncherArgs({}).game && !l::ParseLauncherArgs({}).autoTerminate);   // the player's own start: the picker
    ICHECK(!l::ParseLauncherArgs({L"-game"}).game);                                       // no number
    ICHECK(!l::ParseLauncherArgs({L"-game", L"4"}).game);                                 // not a Legendary Edition game
    ICHECK(!l::ParseLauncherArgs({L"-game", L"12"}).game && !l::ParseLauncherArgs({L"-game", L"x"}).game);
    ICHECK(l::ParseLauncherArgs({L"-autoterminate"}).autoTerminate && !l::ParseLauncherArgs({L"-autoterminate"}).game);
    ICHECK(std::wstring(l::kSteamBootLe1Args) == L"-applaunch 1328670 -game 1 -autoterminate");

    // Registry paths must resolve independently of Setup's folder, keeping Unicode/case and accepting Steam's slashes.
    ICHECK(l::NormalizeSteamPath(L"c:/program files (x86)/steam/steam.exe").native() == L"c:\\program files (x86)\\steam\\steam.exe");
    ICHECK(l::NormalizeSteamPath(L" \t\"D:/Steam/old/../steam.exe\"\r\n").native() == L"D:\\Steam\\steam.exe");
    ICHECK(l::NormalizeSteamPath(L"C:/Users/Zo\u00eb/\u6e38\u620f/Steam.exe").native() == L"C:\\Users\\Zo\u00eb\\\u6e38\u620f\\Steam.exe");
    ICHECK(l::NormalizeSteamPath(L"//server/games/Steam/steam.exe").native() == L"\\\\server\\games\\Steam\\steam.exe");
    for (auto const* bad : {L"", L" \t", L"steam.exe", L"Steam/steam.exe", L"C:steam.exe", L"/Steam/steam.exe", L"\"C:/Steam/steam.exe"}) {
        ICHECK(l::NormalizeSteamPath(bad).empty());
    }
    std::wstring const longPath = L"C:/" + std::wstring(280, L'x') + L"/steam.exe";
    ICHECK(l::NormalizeSteamPath(longPath).native().size() == longPath.size());  // no MAX_PATH registry buffer
    fs::path const primary = L"C:\\Steam\\steam.exe", moved = L"D:\\Steam\\steam.exe";
    auto bothFiles = [&](fs::path const& p) { return p == primary || p == moved; };
    auto movedOnly = [&](fs::path const& p) { return p == moved; };
    ICHECK(l::ResolveSteamExe(L"C:/Steam/steam.exe", L"D:/Steam", bothFiles) == primary);
    ICHECK(l::ResolveSteamExe(L"C:/Steam/steam.exe", L"D:/Steam", movedOnly) == moved);
    ICHECK(l::ResolveSteamExe(L"", L"\"D:/Steam\"", movedOnly) == moved);
    ICHECK(l::ResolveSteamExe(L"steam.exe", L"D:/Steam", movedOnly) == moved);
    ICHECK(l::ResolveSteamExe(L"C:/Steam", L"D:/Steam", movedOnly) == moved);  // directory isn't an exe
    ICHECK(l::ResolveSteamExe(L"C:/Steam/steam.exe", L"D:/Steam", [](fs::path const&) { return false; }).empty());

    // Every success boundary, both launcher modes; no calls after acceptance (avoids duplicate launch requests).
    using Method = l::SteamLaunchMethod;
    std::vector<Method> const order{Method::Process, Method::Shell, Method::Url};
    fs::path const steam = L"D:\\Steam folder\\steam.exe";
    for (bool const boots : {false, true}) {
        for (std::size_t succeedsAt = 0; succeedsAt <= order.size(); ++succeedsAt) {
            std::vector<Method> calls;
            std::vector<std::string> log;
            l::SteamLaunchHooks hooks;
            hooks.log = [&](std::string const& line) { log.push_back(line); };
            hooks.launch = [&](Method method, std::wstring const& target, std::wstring const& args, fs::path const& directory) -> unsigned long {
                std::size_t const index = calls.size();
                calls.push_back(method);
                ICHECK(index < order.size() && method == order[index]);
                if (method == Method::Url) {
                    ICHECK(target == (boots ? L"steam://run/1328670//-game 1 -autoterminate/" : L"steam://run/1328670"));
                    ICHECK(args.empty() && directory.empty());
                } else {
                    ICHECK(target == steam.native() && directory == steam.parent_path());
                    ICHECK(args == (boots ? L"-applaunch 1328670 -game 1 -autoterminate" : L"-applaunch 1328670"));
                }
                if (index == succeedsAt) {
                    return ERROR_SUCCESS;
                }
                // The likely report, a declined elevation prompt, then a broken Steam URL association.
                return method == Method::Process ? ERROR_ELEVATION_REQUIRED : method == Method::Shell ? ERROR_CANCELLED : ERROR_NO_ASSOCIATION;
            };
            l::Result const result = l::RequestSteamLaunch(steam, boots, hooks);
            ICHECK(result.started == (succeedsAt < order.size()) && result.pid == 0);
            ICHECK(calls.size() == std::min(succeedsAt + 1, order.size()));
            ICHECK(log.size() == calls.size() * 2);  // target/arguments/directory and result for every attempt
            if (!result.started) {
                for (auto const* code : {"740", "1223", "1155"}) {
                    ICHECK(result.message.find(std::string("error ") + code + " (") != std::string::npos);
                }
                ICHECK(result.message.find("Steam's library") != std::string::npos && result.message.find("installation still applies") != std::string::npos);
                ICHECK(result.message.find("Windows supplied no description") == std::string::npos);  // FormatMessage, any Windows language
            }
            ICHECK((result.message.find("confirm the launch options") != std::string::npos) == (boots && succeedsAt == 2));
        }
    }
    for (bool const acceptsUrl : {false, true}) {
        unsigned calls = 0;
        std::vector<std::string> log;
        l::SteamLaunchHooks hooks;
        hooks.log = [&](std::string const& line) { log.push_back(line); };
        hooks.launch = [&](Method method, std::wstring const&, std::wstring const&, fs::path const&) -> unsigned long {
            ++calls;
            ICHECK(method == Method::Url);  // missing/stale registry still reaches the protocol handler
            return acceptsUrl ? ERROR_SUCCESS : ERROR_NO_ASSOCIATION;
        };
        l::Result const result = l::RequestSteamLaunch({}, true, hooks);
        ICHECK(calls == 1 && result.started == acceptsUrl && log.size() == 4);
        if (!acceptsUrl) {
            ICHECK(result.message.find("program wasn't found") != std::string::npos);
        }
    }
    // Is Steam running (research/33 section 19; T52, the 2026-11-21 stale pid)? Fake process queries only: nothing here looks
    // for or starts a real Steam.
    {
        struct Fake {
            unsigned long registry = 0;
            std::map<unsigned long, std::wstring> live;  // pid -> image name
            l::SteamProcessQuery Query() const {
                l::SteamProcessQuery q;
                q.registryPid = [this] { return registry; };
                q.imageName = [this](unsigned long pid) -> std::optional<std::wstring> {
                    auto const it = live.find(pid);
                    return it == live.end() ? std::nullopt : std::optional<std::wstring>(it->second);
                };
                q.steamProcesses = [this] {
                    std::vector<unsigned long> out;
                    for (auto const& [pid, name] : live) {
                        if (_wcsicmp(name.c_str(), L"steam.exe") == 0) out.push_back(pid);
                    }
                    return out;
                };
                return q;
            }
        };
        // The registry's pid is a live Steam: running, that pid.
        Fake f;
        f.registry = 4100;
        f.live = {{4100, L"steam.exe"}, {5000, L"explorer.exe"}};
        l::SteamProcess s = l::FindSteam(f.Query());
        ICHECK(s.running && s.pid == 4100 && !s.stalePid && s.how.find("4100 is steam.exe") != std::string::npos);
        // Any case of the name.
        f.live = {{4100, L"Steam.EXE"}};
        ICHECK(l::FindSteam(f.Query()).running && l::FindSteam(f.Query()).pid == 4100);
        // The 2026-11-21 case: a pid Steam left behind (dead), Steam running under another: running, the other pid.
        f.registry = 4100;
        f.live = {{7300, L"steam.exe"}};
        s = l::FindSteam(f.Query());
        ICHECK(s.running && s.pid == 7300 && s.stalePid);
        ICHECK(s.how.find("4100 isn't running") != std::string::npos && s.how.find("runs as pid 7300") != std::string::npos);
        // The stale pid reused by another program: never taken for Steam (the old check said "running" for any live pid).
        f.live = {{4100, L"notepad.exe"}};
        s = l::FindSteam(f.Query());
        ICHECK(!s.running && s.pid == 0 && s.how.find("is notepad.exe, not Steam") != std::string::npos);
        f.live = {{4100, L"notepad.exe"}, {7300, L"steam.exe"}};
        s = l::FindSteam(f.Query());
        ICHECK(s.running && s.pid == 7300 && s.stalePid);
        // No pid in the registry: a running steam.exe still counts; none: not running (Launch then asks Steam's URL to start it).
        f.registry = 0;
        ICHECK(l::FindSteam(f.Query()).running && l::FindSteam(f.Query()).pid == 7300);
        f.live.clear();
        s = l::FindSteam(f.Query());
        ICHECK(!s.running && s.how == "ActiveProcess has no pid; no steam.exe runs");
        // Missing queries answer "not running", never throw.
        ICHECK(!l::FindSteam({}).running);
    }
}

void TestPacksAndUpdates() {
    namespace p = mevr::install::packs;
    namespace u = mevr::install::updates;
    ICHECK(!p::Catalogue().empty() && p::Find("alot-le1") != nullptr && p::Find("nope") == nullptr);
    for (p::Pack const& pack : p::Catalogue()) {
        ICHECK(std::string(pack.url).rfind("https://", 0) == 0);
    }
    p::IpcLine const a = p::ParseIpc("[IPC]TASK_PROGRESS 42");
    ICHECK(a.command == "TASK_PROGRESS" && a.argument == "42");
    p::IpcLine const b = p::ParseIpc("[IPC]STAGE_CONTEXT STAGE_SCAN");
    ICHECK(b.command == "STAGE_CONTEXT" && p::StageText(b.argument).find("Scanning") == 0);
    ICHECK(p::ParseIpc("plain output").command.empty());
    ICHECK(p::MflFor({fs::path(L"C:\\a\\x.mem"), fs::path(L"C:\\b\\y.mem")}) == "C:\\a\\x.mem\r\nC:\\b\\y.mem\r\n");
    std::string const release = R"({"tag_name": "v534", "assets": [
        {"name": "MassEffectModderNoGui-v534-linux.7z", "browser_download_url": "https://github.com/x/linux.7z", "size": 5},
        {"name": "MassEffectModder-v534.7z", "browser_download_url": "https://github.com/x/gui.7z", "size": 6},
        {"name": "MassEffectModderNoGui-v534.7z", "browser_download_url": "https://github.com/MassEffectModder/MassEffectModder/releases/download/v534/MassEffectModderNoGui-v534.7z", "size": 7234567}]})";
    auto const asset = p::MemAssetFrom(release);
    ICHECK(asset && asset->name == "MassEffectModderNoGui-v534.7z" && asset->size == 7234567 && asset->tag == "v534");
    ICHECK(!p::MemAssetFrom(R"({"assets": [{"name": "MassEffectModderNoGui-v1.7z", "browser_download_url": "https://evil.example/x.7z"}]})"));
    // Updates.
    ICHECK(u::LatestReleaseApi(u::kPlaceholderRepo).empty());
    ICHECK(u::LatestReleaseApi("https://github.com/someone/mevr") == "https://api.github.com/repos/someone/mevr/releases/latest");
    ICHECK(u::LatestReleaseApi("https://github.com/someone/mevr.git/") == "https://api.github.com/repos/someone/mevr/releases/latest");
    ICHECK(u::LatestReleaseApi("http://github.com/a/b").empty());
    ICHECK(u::LatestReleaseApi("https://github.com/a").empty());
    ICHECK(u::LatestReleaseApi("https://github.com/a/b?c").empty());
    auto const r = u::ParseLatestRelease(R"({"tag_name": "v0.2.0", "name": "MEVR 0.2", "html_url": "https://github.com/someone/mevr/releases/tag/v0.2.0"})");
    ICHECK(r && r->tag == "v0.2.0");
    ICHECK(!u::ParseLatestRelease(R"({"tag_name": "v1", "html_url": "https://evil.example/"})"));
    ICHECK(u::CompareVersions("v0.2.0", "0.1.0") > 0);
    ICHECK(u::CompareVersions("0.1", "0.1.0") == 0);
    ICHECK(u::CompareVersions("0.1.0-beta", "0.1.0") == 0);
    ICHECK(u::CompareVersions("0.9.9", "0.10.0") < 0);
    {
        // What Setup's check leaves for the game's menu (core/UpdateNotice): a line only for a release newer than the build.
        namespace un = mevr::update_notice;
        un::Notice n;
        n.checked = 1764900000;
        n.latest = "v0.6.0";
        n.page = "https://github.com/dnehring/MEVR/releases/tag/v0.6.0";
        auto const back = un::Read(un::Write(n));
        ICHECK(back && back->checked == n.checked && back->latest == n.latest && back->page == n.page);
        ICHECK(un::MenuLine(n, "0.5.2") == "MEVR 0.6.0 is out: quit the game and open MEVR Setup to update");
        ICHECK(un::MenuLine(n, "0.6.0").empty());  // updated: the line goes without a new check
        ICHECK(un::MenuLine(n, "0.7.0").empty());  // a build newer than the release (development)
        n.latest.clear();
        ICHECK(un::MenuLine(n, "0.5.2").empty());  // GitHub listed no release
        ICHECK(!un::Read("not json") && !un::Read("[1, 2]"));
        ICHECK(un::CompareVersions("v0.10.0", "0.9.9") > 0 && u::CompareVersions("v0.10.0", "0.9.9") > 0);
    }
    ICHECK(mevr::install::http::SizeText(175500000) == "176 MB");
    ICHECK(mevr::install::http::SizeText(9700000000ull) == "9.7 GB");
    ICHECK(mevr::install::http::TimeText(600000000, 10000000.0) == "about 1 minute");
    ICHECK(mevr::install::http::TimeText(1000, 10000000.0) == "under a minute");
}

// The pure parts of the web and MEM paths (research/33 section 10; the paths themselves run against a local server in
// tools/setup/test-network.py): the update check's verdicts, MEM's asset with its digest, the test server's mapping,
// command-line quoting, and the in-game menu's setup.request.
void TestNetworkPaths() {
    namespace p = mevr::install::packs;
    namespace u = mevr::install::updates;
    namespace http = mevr::install::http;
    using State = u::CheckResult::State;
    std::string const page = "https://github.com/dnehring/MEVR/releases/tag/";
    auto release = [&](char const* tag, char const* extra = "") {
        return std::string(R"({"tag_name": ")") + tag + R"(", "html_url": ")" + page + tag + "\"" + extra + "}";
    };
    // The update check's verdicts.
    ICHECK(u::Interpret(0, "", "the request failed: couldn't connect (error 12029)", false, "0.1.0").state == State::Failed);
    ICHECK(u::Interpret(0, "", "", false, "0.1.0").text == "Couldn't check: no answer.");
    ICHECK(u::Interpret(404, R"({"message": "Not Found"})", "", false, "0.1.0").state == State::NoRelease);
    ICHECK(u::Interpret(403, "", "", true, "0.1.0").state == State::RateLimited);
    ICHECK(u::Interpret(429, "", "", true, "0.1.0").state == State::RateLimited);
    ICHECK(u::Interpret(403, "", "", false, "0.1.0").text == "Couldn't check: GitHub answered HTTP 403.");
    ICHECK(u::Interpret(500, "", "", false, "0.1.0").state == State::Failed);
    ICHECK(u::Interpret(200, "{", "", false, "0.1.0").text == "Couldn't check: GitHub's answer wasn't a release.");
    ICHECK(u::Interpret(200, release("v9.0.0"), "the answer is too large", false, "0.1.0").state == State::Failed);
    u::CheckResult const newer = u::Interpret(200, release("v0.2.0"), "", false, "0.1.0");
    ICHECK(newer.state == State::Newer && newer.page == page + "v0.2.0" && newer.tag == "v0.2.0" && newer.text == "Version v0.2.0 is out.");
    ICHECK(u::Interpret(200, release("v0.1.0"), "", false, "0.1.0").text == "This is the latest version.");
    u::CheckResult const older = u::Interpret(200, release("v0.0.9"), "", false, "0.1.0");
    ICHECK(older.state == State::Latest && older.page.empty() && older.text.find("(v0.0.9)") != std::string::npos);
    ICHECK(u::Interpret(200, release("v0.2.0", R"(, "prerelease": true)"), "", false, "0.1.0").state == State::Latest);
    ICHECK(u::Interpret(200, release("v0.2.0", R"(, "draft": true)"), "", false, "0.1.0").page.empty());
    ICHECK(u::Interpret(200, R"({"tag_name": "v9", "html_url": "https://evil.example/"})", "", false, "0.1.0").state == State::Failed);
    ICHECK(u::Check(u::kPlaceholderRepo).state == State::Off);  // no request
    ICHECK(std::string(u::StateName(State::RateLimited)) == "rate limited");

    ICHECK(u::PackageVersion("v1.2.3") == "1.2.3");
    for (auto const* tag : {"../1.2.3", "v1.2.3-beta", "1..3", "1.2.3/asset", "1.2.3.4", "v999999.1.1"}) {
        ICHECK(u::PackageVersion(tag).empty());
    }
    std::string const sum(64,'a');
    ICHECK(u::PackageChecksum(sum + "  MEVR-1.2.3.zip\r\n", "MEVR-1.2.3.zip") == sum);
    ICHECK(u::PackageChecksum(sum + " *MEVR-1.2.3.zip\n", "MEVR-1.2.3.zip") == sum);
    ICHECK(u::PackageChecksum(sum + "  MEVR-1.2.3-symbols.zip\n", "MEVR-1.2.3.zip").empty());
    ICHECK(u::PackageChecksum(sum + "  MEVR-1.2.3.zip\n" + sum + "  MEVR-1.2.3.zip\n", "MEVR-1.2.3.zip").empty());
    auto package = [&](std::string const& url) {
        return u::ParseLatestRelease(release("v1.2.3", (",\"assets\":[{\"name\":\"MEVR-1.2.3.zip\",\"size\":42,\"digest\":\"sha256:" + sum +
            "\",\"browser_download_url\":\"" + url + "\"}]").c_str()));
    };
    auto goodPackage = package("https://github.com/dnehring/MEVR/releases/download/v1.2.3/MEVR-1.2.3.zip");
    ICHECK(goodPackage && goodPackage->package && goodPackage->package->sha256 == sum);
    auto foreignPackage = package("https://github.com/someone/else/releases/download/v1.2.3/MEVR-1.2.3.zip");
    ICHECK(foreignPackage && !foreignPackage->package);
    ICHECK(u::HandoffArguments(L"C:\\Games\\ME LE",123) == L"--finish-update --game \"C:\\Games\\ME LE\" --wait-pid 123");

    // MEM's asset: GitHub's digest, a plain file name, why not.
    auto memRelease = [](std::string const& asset) {
        return R"({"tag_name": "v534", "assets": [{"name": "MassEffectModderNoGui-v534-linux.7z", "browser_download_url": "https://github.com/l.7z"}, )" +
            asset + "]}";
    };
    std::string const sha(64, 'a');
    auto withDigest = p::MemAssetFrom(memRelease(R"({"name": "MassEffectModderNoGui-v534.7z", "browser_download_url": "https://github.com/m.7z", "size": 9, "digest": "SHA256:)" +
        std::string(64, 'A') + "\"}"));
    ICHECK(withDigest && withDigest->sha256 == sha && withDigest->size == 9);
    auto shortDigest = p::MemAssetFrom(memRelease(R"({"name": "MassEffectModderNoGui-v534.7z", "browser_download_url": "https://github.com/m.7z", "digest": "sha256:abc"})"));
    ICHECK(shortDigest && shortDigest->sha256.empty());
    auto otherDigest = p::MemAssetFrom(memRelease(R"({"name": "MassEffectModderNoGui-v534.7z", "browser_download_url": "https://github.com/m.7z", "digest": "md5:)" + sha + "\"}"));
    ICHECK(otherDigest && otherDigest->sha256.empty());
    std::string why;
    ICHECK(!p::MemAssetFrom(memRelease(R"({"name": "MassEffectModderNoGui\\..\\x.7z", "browser_download_url": "https://github.com/m.7z"})"), &why) &&
           why.find("plain file name") != std::string::npos);
    ICHECK(!p::MemAssetFrom(R"({"tag_name": "v1", "assets": []})", &why) && why.find("(v1) has no Windows command-line build") != std::string::npos);
    ICHECK(!p::MemAssetFrom("[]", &why) && why == "GitHub's answer wasn't a release");
    ICHECK(!p::MemAssetFrom(memRelease(R"({"name": "MassEffectModderNoGui-v534.7z", "browser_download_url": "https://evil.example/m.7z"})"), &why) &&
           why.find("github.com") != std::string::npos);

    // The test server: only 127.0.0.1 or https, every URL mapped under it, off again with "".
    ICHECK(http::EffectiveUrl("https://api.github.com/repos/a/b") == "https://api.github.com/repos/a/b");
    for (char const* bad : {"http://localhost:8080", "http://127.0.0.2", "http://127.0.0.1:", "http://127.0.0.1:80/x", "http://127.0.0.1:1234567",
             "http://127.0.0.1.evil.example", "ftp://127.0.0.1", "127.0.0.1:80", "https://", "https://a b"}) {
        ICHECK(!http::SetTestServer(bad));
    }
    ICHECK(http::EffectiveUrl("https://github.com/x") == "https://github.com/x");  // a refused server changed nothing
    ICHECK(http::SetTestServer("http://127.0.0.1:8123/"));
    ICHECK(http::EffectiveUrl("https://api.github.com/repos/a/b/releases/latest") == "http://127.0.0.1:8123/api.github.com/repos/a/b/releases/latest");
    ICHECK(http::EffectiveUrl("https://github.com/o/r/releases/download/v1/x.7z?y=1") == "http://127.0.0.1:8123/github.com/o/r/releases/download/v1/x.7z?y=1");
    ICHECK(http::EffectiveUrl("http://127.0.0.1:8123/github.com/x") == "http://127.0.0.1:8123/github.com/x");
    ICHECK(http::SetTestServer("http://127.0.0.1"));
    ICHECK(http::SetTestServer("https://mirror.example/test"));
    ICHECK(http::EffectiveUrl("https://github.com/x") == "https://mirror.example/test/github.com/x");
    ICHECK(http::SetTestServer(""));
    ICHECK(http::EffectiveUrl("https://github.com/x") == "https://github.com/x");
    // Without a test server, plain http is refused before anything is sent.
    ICHECK(http::Get("http://127.0.0.1:1/x").error == "not an https URL");
    std::filesystem::path const temp = mevr::tests::TempRoot();
    fs::path const target = fs::path(temp) / L"mevr-http-test" / L"x.bin";
    ICHECK(http::Download("http://127.0.0.1:1/x", target, nullptr, nullptr) == "not an https URL" && !fs::exists(target));
    ICHECK(http::ErrorText(12029).find("couldn't connect") == 0 && http::ErrorText(12002).find("no answer in time") == 0);
    ICHECK(http::ErrorText(5) == "error 5");

    // Command-line arguments (CommandLineToArgvW's rules): a trailing backslash must not eat the closing quote.
    ICHECK(p::QuoteArg(L"C:\\Games\\Mass Effect Legendary Edition") == L"\"C:\\Games\\Mass Effect Legendary Edition\"");
    ICHECK(p::QuoteArg(L"C:\\Games\\Mass Effect Legendary Edition\\") == L"\"C:\\Games\\Mass Effect Legendary Edition\\\\\"");
    ICHECK(p::QuoteArg(L"a\\\"b") == L"\"a\\\\\\\"b\"");
    ICHECK(p::QuoteArg(L"") == L"\"\"");
    for (std::wstring const arg : {std::wstring(L"D:\\x y\\"), std::wstring(L"a\\\\b\\\""), std::wstring(L"plain"), std::wstring(L"\\\\server\\share\\")}) {
        std::wstring const line = L"x.exe " + p::QuoteArg(arg);
        int argc = 0;
        wchar_t** argv = CommandLineToArgvW(line.c_str(), &argc);
        ICHECK(argv != nullptr && argc == 2 && arg == argv[1]);
        LocalFree(argv);
    }

    // The in-game menu's request (plugin/SetupRequest writes page, packs and the game's pid).
    auto const req = mevr::install::ParseSetupRequest("{\n  \"page\": \"content\",\n  \"packs\": [],\n  \"pid\": 4321\n}");
    ICHECK(req && req->page == "content" && req->packs.empty() && req->pid == 4321);
    auto const named = mevr::install::ParseSetupRequest(R"({"page": "settings", "packs": ["alot-le1", "nope", "alot-le1", 7], "pid": -3})");
    ICHECK(named && named->page == "content" && named->packs == std::vector<std::string>{"alot-le1"} && named->pid == 0);
    ICHECK(!mevr::install::ParseSetupRequest("{ not json") && !mevr::install::ParseSetupRequest("[]"));

    // After MEM wrote the game's settings: ours again only where they were in place before it ran; the uninstall still
    // puts the player's own values back.
    {
        using namespace mevr::install;
        fs::path const root = fs::path(temp) / L"mevr-reassert-test" / L"Mass Effect Legendary Edition";
        std::error_code ec;
        fs::remove_all(root.parent_path(), ec);
        Layout const layout{root};
        Write(layout.Win64() / L"MassEffect1.exe", "exe");
        std::string const original = "[SystemSettings]\r\nUseVSync=True\r\nMotionBlur=True\r\nFilmGrain=True\r\nResX=1920\r\n";
        Write(layout.Full(paths::kGamerSettings), original);
        {
            Transaction tx(layout);
            ICHECK(tx.Load() && tx.EditIni(paths::kGamerSettings, [](std::string_view t, std::vector<ini::Edit>* e) {
                settings::Choices c;
                c.target = settings::TargetFor("performance", 0, 0);
                return settings::ApplyGamerSettings(t, c, e);
            }));
        }
        std::string const installed = Read(layout.Full(paths::kGamerSettings));
        std::string beforeMem = ini::Set(installed, "SystemSettings", "FilmGrain", "True");  // the player's, since
        std::string afterMem = ini::Set(beforeMem, "SystemSettings", "MotionBlur", "True");  // MEM's
        afterMem = ini::Set(afterMem, "SystemSettings", "TEXTUREGROUP_World", "(MinLODSize=256)");
        Write(layout.Full(paths::kGamerSettings), afterMem);
        {
            Transaction tx(layout);
            ICHECK(tx.Load() && tx.ReassertIni(paths::kGamerSettings, beforeMem) && tx.Errors().empty());
            ICHECK(tx.ReassertIni(paths::kEngineIni, ""));  // not on record: nothing
        }
        std::string const now = Read(layout.Full(paths::kGamerSettings));
        ICHECK(ini::Get(now, "SystemSettings", "MotionBlur") == std::optional<std::string>("False"));
        ICHECK(ini::Get(now, "SystemSettings", "FilmGrain") == std::optional<std::string>("True"));
        ICHECK(ini::Get(now, "SystemSettings", "ResX") == std::optional<std::string>("3072"));
        ICHECK(ini::Get(now, "SystemSettings", "TEXTUREGROUP_World") == std::optional<std::string>("(MinLODSize=256)"));
        {
            Transaction tx(layout);
            ICHECK(tx.Load() && tx.RevertIni(paths::kGamerSettings));
        }
        std::string const reverted = Read(layout.Full(paths::kGamerSettings));
        ICHECK(ini::Get(reverted, "SystemSettings", "MotionBlur") == std::optional<std::string>("True"));
        ICHECK(ini::Get(reverted, "SystemSettings", "ResX") == std::optional<std::string>("1920"));
        ICHECK(ini::Get(reverted, "SystemSettings", "TEXTUREGROUP_World") == std::optional<std::string>("(MinLODSize=256)"));
        fs::remove_all(root.parent_path(), ec);
    }
}

// A fake game folder under %TEMP% (never the real game): the manifest's add / replace / rename / edit and their
// undo, then the Installer's whole Install, RestoreSettings and Uninstall on it.
void TestTransaction() {
    using namespace mevr::install;
    std::filesystem::path const temp = mevr::tests::TempRoot();
    fs::path const root = fs::path(temp) / L"mevr-install-test" / L"Mass Effect Legendary Edition";
    std::error_code ec;
    fs::remove_all(root.parent_path(), ec);
    Layout const layout{root};
    Write(layout.Win64() / L"MassEffect1.exe", "exe");
    Write(layout.Win64() / L"bink2w64.dll", "RAD original");
    Write(layout.Asi() / L"OtherMod.asi", "another mod");
    std::string const gamer = "[SystemSettings]\r\nResX=1920\r\nResY=1080\r\nUseVSync=True\r\n\r\n[HDR]\r\nDesiredRange=DynamicRange_HDR\r\n";
    Write(layout.Full(paths::kGamerSettings), gamer);
    std::string const engine = "[Engine.GameEngine]\r\nSmoothFrameRate=TRUE\r\n";
    Write(layout.Full(paths::kEngineIni), engine);
    std::string const existingMod = "old ASI";
    Write(layout.Full(paths::kModAsi), existingMod);  // an older copy someone put there by hand

    fs::path const payloadDir = root.parent_path() / L"payload";
    Write(payloadDir / L"LE1MEVR.asi", "new ASI");
    Write(payloadDir / L"bink2w64.dll", "our loader");
    Write(payloadDir / L"fonts" / L"A.ttf", "font");
    Write(payloadDir / L"menu" / L"main.rml", "<rml/>");

    {
        Transaction tx(layout);
        ICHECK(tx.Load() && !tx.Exists());
        ICHECK(tx.Rename(paths::kBink, paths::kBinkOriginal));
        ICHECK(tx.CopyIn(payloadDir / L"bink2w64.dll", paths::kBink));
        ICHECK(tx.CopyIn(payloadDir / L"LE1MEVR.asi", paths::kModAsi));
        ICHECK(tx.CopyIn(payloadDir / L"fonts" / L"A.ttf", "Game/ME1/Binaries/Win64/ASI/fonts/A.ttf"));
        ICHECK(tx.WriteIfMissing(paths::kHalcyonIni, ini::HalcyonReleaseIni(), true));
        ICHECK(tx.WriteIfMissing(paths::kHalcyonIni, "never this", true));  // kept
        ICHECK(tx.EditIni(paths::kGamerSettings, [](std::string_view t, std::vector<ini::Edit>* e) {
            settings::Choices c;
            c.target = settings::TargetFor("low", 0, 0);
            return settings::ApplyGamerSettings(t, c, e);
        }));
        ICHECK(tx.EditIni(paths::kEngineIni, [](std::string_view t, std::vector<ini::Edit>* e) { return settings::ApplyEngineSettings(t, {}, e); }));
        ICHECK(tx.Errors().empty());
    }
    ICHECK(Read(layout.Win64() / L"bink2w64.dll") == "our loader");
    ICHECK(Read(layout.Win64() / L"bink2w64_original.dll") == "RAD original");
    ICHECK(Read(layout.Full(paths::kModAsi)) == "new ASI");
    ICHECK(Read(layout.Full(paths::kHalcyonIni)) == ini::HalcyonReleaseIni());
    ICHECK(ini::Get(Read(layout.Full(paths::kGamerSettings)), "SystemSettings", "ResX") == std::optional<std::string>("2048"));
    {
        // The manifest reads back; Verify sees a changed file.
        Transaction tx(layout);
        ICHECK(tx.Load() && tx.Exists());
        ICHECK(tx.Data().files.size() == 7);
        FileEntry const* asi = tx.Data().Find(paths::kModAsi);
        ICHECK(asi != nullptr && asi->action == "replaced" && !asi->backup.empty());
        ICHECK(tx.Verify().empty());
        Write(layout.Full(paths::kModAsi), "tampered");
        auto const bad = tx.Verify();
        ICHECK(bad.size() == 1 && bad[0] == paths::kModAsi);
        // The player changes a value we set, and one we didn't, while the game runs.
        std::string g = Read(layout.Full(paths::kGamerSettings));
        g = ini::Set(g, "SystemSettings", "UseVSync", "True");  // theirs again: stays
        g = ini::Set(g, "SystemSettings", "Gamma", "2.4");      // not ours: stays
        Write(layout.Full(paths::kGamerSettings), g);
        // The player's own Halcyon settings since.
        Write(layout.Full(paths::kModIni), "[Hands]\r\n");
        // Keep the player's data on uninstall.
        ICHECK(tx.Uninstall(true));
        ICHECK(tx.Errors().empty());
    }
    ICHECK(Read(layout.Win64() / L"bink2w64.dll") == "RAD original");
    ICHECK(!fs::exists(layout.Win64() / L"bink2w64_original.dll"));
    ICHECK(Read(layout.Full(paths::kModAsi)) == existingMod);
    ICHECK(fs::exists(layout.Full(paths::kHalcyonIni)));  // userData, kept
    ICHECK(!fs::exists(layout.Asi() / L"fonts"));          // our folder, removed
    ICHECK(Read(layout.Asi() / L"OtherMod.asi") == "another mod");
    ICHECK(!fs::exists(layout.ManifestFile()));
    ICHECK(!fs::exists(layout.BackupDir()));
    std::string const g = Read(layout.Full(paths::kGamerSettings));
    ICHECK(ini::Get(g, "SystemSettings", "ResX") == std::optional<std::string>("1920"));
    ICHECK(ini::Get(g, "SystemSettings", "UseVSync") == std::optional<std::string>("True"));
    ICHECK(!ini::Get(g, "SystemSettings", "BorderlessWindow"));
    ICHECK(ini::Get(g, "SystemSettings", "Gamma") == std::optional<std::string>("2.4"));
    ICHECK(ini::Get(g, "HDR", "DesiredRange") == std::optional<std::string>("DynamicRange_HDR"));
    ICHECK(Read(layout.Full(paths::kEngineIni)) == engine);

    // A full install with the Installer on the same folder. The fake exe has no version (ignoreVersion); the fake
    // bink2w64.dll has no version resource, so with an original behind it it's "another proxy", used as it is. The
    // machine's processes never reach these tests (FakeGameRunningIn): no game, real or not, refuses this install.
    Write(layout.Win64() / L"bink2w64_original.dll", "RAD original");
    InstallOptions options;
    options.ignoreVersion = true;
    options.choices.target = settings::TargetFor("performance", 0, 0);
    options.source = "Steam";
    auto const payload = FindPayload(root.parent_path());
    ICHECK(payload.has_value());
    if (payload) {
        Outcome const out = Install(layout, *payload, options);
        ICHECK(out.ok);
        for (std::string const& e : out.errors) {
            std::printf("  install error: %s\n", e.c_str());
        }
        Status const s = ReadStatus(root, "Steam");
        ICHECK(s.installed && s.loader == "other" && s.gameSettings && s.bink == detect::BinkState::OtherProxy);
        ICHECK(Read(layout.Full(paths::kSteamAppId)) == "1328670");
        // The existing MELEVR.ini kept, with the fixes.
        std::string const h = Read(layout.Full(paths::kHalcyonIni));
        ICHECK(ini::Get(h, "profile:Default", "sfr2ResX") == std::optional<std::string>("3072"));
        ICHECK(Ok(RecordPack(layout, "alot-le1", "ALOT for ME1")));
        ICHECK(ReadStatus(root, "Steam").packs.size() == 1);
        Outcome const back = RestoreSettings(layout);
        ICHECK(back.ok);
        ICHECK(ini::Get(Read(layout.Full(paths::kGamerSettings)), "SystemSettings", "ResX") == std::optional<std::string>("1920"));
        Outcome const gone = Uninstall(layout, false, {});
        ICHECK(gone.ok);
        ICHECK(!fs::exists(layout.Full(paths::kModAsi)) || Read(layout.Full(paths::kModAsi)) == existingMod);
        ICHECK(!fs::exists(layout.Full(paths::kSteamAppId)));
    }
    fs::remove_all(root.parent_path(), ec);
}

// The QA pass of 2026-10-26 (research/33): Halcyon's upstream MELE-VR moved aside and back, a loader another tool put in
// place of ours left alone by Uninstall and Repair, the mod's run-time files deleted by a full uninstall only, "installed"
// only with the mod on record, a read-only GamerSettings.ini, the local data box. A fake game under %TEMP%.
void TestQaFixes() {
    using namespace mevr::install;
    ICHECK(detect::HasMelevrMarker(std::string("MZ\0\0 ... MELEVR 1.0", 18)));
    ICHECK(detect::HasMelevrMarker(std::string("M\0E\0L\0E\0V\0R\0", 12)));
    ICHECK(!detect::HasMelevrMarker("ReShade dxgi.dll"));
    std::filesystem::path const temp = mevr::tests::TempRoot();
    fs::path const base = fs::path(temp) / L"mevr-install-qa";
    fs::path const root = base / L"Mass Effect Legendary Edition";
    std::error_code ec;
    fs::remove_all(base, ec);
    Layout const layout{root};
    fs::path const payloadDir = base / L"payload";
    Write(payloadDir / L"LE1MEVR.asi", "new ASI");
    Write(payloadDir / L"bink2w64.dll", "our loader");
    Write(payloadDir / L"fonts" / L"A.ttf", "font");
    Write(payloadDir / L"menu" / L"main.rml", "<rml/>");
    Payload const payload{payloadDir};
    std::string const gamer = "[SystemSettings]\r\nResX=1920\r\nUseVSync=True\r\n";
    auto fresh = [&] {
        fs::remove_all(root, ec);
        Write(layout.Win64() / L"MassEffect1.exe", "exe");
        Write(layout.Win64() / L"bink2w64.dll", "a proxy");  // no version resource: "another proxy" in front of...
        Write(layout.Win64() / L"bink2w64_original.dll", "RAD original");
        Write(layout.Full(paths::kGamerSettings), gamer);
    };
    InstallOptions options;
    options.ignoreVersion = true;
    options.choices.target = settings::TargetFor("performance", 0, 0);

    // 1. Halcyon's upstream MELE-VR in Win64: refused when asked to, else moved aside and back; its MELEVR.ini stays.
    fresh();
    Write(layout.Win64() / L"dxgi.dll", std::string("MZ upstream \0 MELEVR renderer", 30));
    Write(layout.Win64() / L"openxr_loader.dll", "khronos loader");
    Write(layout.Win64() / L"MELEVR.ini", "[profile:Default]\r\nvrMode = 2\r\n");
    ICHECK(ReadStatus(root, "Folder").upstream.Found() && ReadStatus(root, "Folder").upstream.openxrLoader);
    InstallOptions refuse = options;
    refuse.moveUpstreamAside = false;
    Outcome const refused = Install(layout, payload, refuse);
    ICHECK(!refused.ok && !fs::exists(layout.ManifestFile()) && fs::exists(layout.Win64() / L"dxgi.dll"));
    Outcome const in = Install(layout, payload, options);
    ICHECK(in.ok);
    ICHECK(!fs::exists(layout.Win64() / L"dxgi.dll") && !fs::exists(layout.Win64() / L"openxr_loader.dll"));
    ICHECK(fs::exists(layout.Win64() / L"dxgi.dll.mevr-off") && fs::exists(layout.Win64() / L"openxr_loader.dll.mevr-off"));
    ICHECK(fs::exists(layout.Win64() / L"MELEVR.ini"));
    ICHECK(!ReadStatus(root, "Folder").upstream.Found());
    {
        Transaction tx(layout);
        ICHECK(tx.Load() && tx.Verify().empty());  // the files moved aside aren't something Repair must bring back
    }
    ICHECK(Ok(Uninstall(layout, false, {})));
    ICHECK(Read(layout.Win64() / L"dxgi.dll").find("MELEVR") != std::string::npos);
    ICHECK(Read(layout.Win64() / L"openxr_loader.dll") == "khronos loader");
    ICHECK(!fs::exists(layout.Win64() / L"dxgi.dll.mevr-off"));
    ICHECK(Read(layout.Win64() / L"MELEVR.ini") == "[profile:Default]\r\nvrMode = 2\r\n");

    // 2. Our loader (recorded by hash), then another tool's loader in its place: Uninstall and Repair leave both DLLs.
    fresh();
    fs::remove(layout.Win64() / L"bink2w64_original.dll", ec);
    Write(layout.Win64() / L"bink2w64.dll", "RAD original");
    auto ourInstall = [&] {
        Transaction tx(layout);
        ICHECK(tx.Load());
        tx.Data().modVersion = "0.1.0";
        tx.Data().loader = "mevr";
        ICHECK(tx.Rename(paths::kBink, paths::kBinkOriginal));
        ICHECK(tx.CopyIn(payloadDir / L"bink2w64.dll", paths::kBink));
        ICHECK(tx.CopyIn(payloadDir / L"LE1MEVR.asi", paths::kModAsi));
    };
    ourInstall();
    Write(layout.Win64() / L"bink2w64.dll", "ME3Tweaks' loader");  // installed after us
    ICHECK(ReadStatus(root, "Folder").installed && ReadStatus(root, "Folder").needsRepair.empty());  // not something Repair changes
    Outcome const repaired = Repair(layout, payload);
    ICHECK(repaired.ok && Read(layout.Win64() / L"bink2w64.dll") == "ME3Tweaks' loader");
    ICHECK(Ok(Uninstall(layout, false, {})));
    ICHECK(Read(layout.Win64() / L"bink2w64.dll") == "ME3Tweaks' loader");
    ICHECK(Read(layout.Win64() / L"bink2w64_original.dll") == "RAD original");
    ICHECK(!fs::exists(layout.Full(paths::kModAsi)));
    // ...and with our loader still in place, the uninstall puts RAD's DLL back.
    fs::remove(layout.Win64() / L"bink2w64_original.dll", ec);
    Write(layout.Win64() / L"bink2w64.dll", "RAD original");
    ourInstall();
    ICHECK(Ok(Uninstall(layout, false, {})));
    ICHECK(Read(layout.Win64() / L"bink2w64.dll") == "RAD original" && !fs::exists(layout.Win64() / L"bink2w64_original.dll"));
    // ...and an uninstall that fails half way (a locked file) keeps only what's left on record: the retry doesn't
    // remove bink2w64.dll again (by then RAD's DLL, renamed back by the first try).
    ourInstall();
    HANDLE const lock = CreateFileW(layout.Full(paths::kModAsi).c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    ICHECK(lock != INVALID_HANDLE_VALUE);
    ICHECK(!Uninstall(layout, false, {}).ok);
    CloseHandle(lock);
    ICHECK(Read(layout.Win64() / L"bink2w64.dll") == "RAD original" && ReadStatus(root, "Folder").installed);
    ICHECK(Ok(Uninstall(layout, false, {})));
    ICHECK(Read(layout.Win64() / L"bink2w64.dll") == "RAD original" && !fs::exists(layout.Full(paths::kModAsi)));
    ICHECK(!fs::exists(layout.ManifestFile()));

    // 2b. An update keeps the player's game settings (the owner's QA, 2026-11-07: reinstalling put the default render
    // resolution back over the player's own); reapplySettings applies them again.
    fresh();
    if (fs::exists(layout.Full(paths::kGamerSettings))) {
        ICHECK(Ok(Install(layout, payload, options)));
        std::string const applied = Read(layout.Full(paths::kGamerSettings));
        std::string mine = applied;
        if (auto const at = mine.find("ResX="); at != std::string::npos) {
            mine.replace(at, mine.find('', at) - at, "ResX=1456");
        }
        Write(layout.Full(paths::kGamerSettings), mine);
        ICHECK(Ok(Install(layout, payload, options)));  // the update
        ICHECK(ini::Get(Read(layout.Full(paths::kGamerSettings)), "SystemSettings", "ResX") == std::optional<std::string>("1456"));
        InstallOptions again = options;
        again.reapplySettings = true;
        ICHECK(Ok(Install(layout, payload, again)));
        ICHECK(ini::Get(Read(layout.Full(paths::kGamerSettings)), "SystemSettings", "ResX") != std::optional<std::string>("1456"));
        ICHECK(Ok(Uninstall(layout, false, {})));
    }

    // Downloaded updates don't run legacy profile fixes or apply even previously unapplied game settings.
    fresh();
    InstallOptions update = options;
    update.preserveSettings = true;
    ICHECK(!Install(layout,payload,update).ok);  // cannot turn an update into a fresh install
    ICHECK(Ok(Install(layout,payload,options)));
    std::vector<std::pair<std::string,std::string>> const custom{
        {paths::kModIni,"; calibration and unknown future keys\r\n[Calibration]\r\nheight=1.77\r\n[MyPlugin]\r\nvalue=mine\r\n"},
        {paths::kHalcyonIni,"[active]\r\nprofile=Mine\r\n[hotkeys]\r\nenabled=1\r\n[profile:Mine]\r\nmenuKey=121\r\nvrMode=3\r\nsfr2ResX=4321\r\n"},
        {paths::kGamerSettings,"[SystemSettings]\r\nResX=4321\r\nAntiAliasing=True\r\n"},
        {paths::kEngineIni,"[SystemSettings]\r\nMotionBlur=True\r\n"}};
    for (auto const& [path,text] : custom) Write(layout.Full(path),text);
    {
        Transaction tx(layout);
        ICHECK(tx.Load());
        tx.Data().gameSettings = false;
        ICHECK(tx.Save());
    }
    update.reapplySettings = true;  // preserve mode still wins
    ICHECK(Ok(Install(layout,payload,update)));
    for (auto const& [path,text] : custom) ICHECK(Read(layout.Full(path)) == text);
    ICHECK(Ok(Uninstall(layout,false,{})));

    // 3. The mod's run-time files: kept by "keep my settings", deleted by a full uninstall (with the Logs folder the
    // game run made, once empty). Not "installed" with only settings or a pack on record.
    fresh();
    ICHECK(Ok(Install(layout, payload, options)));
    ICHECK(ReadStatus(root, "Folder").installed);
    Write(layout.Full(paths::kModIni), "[Calibration]\r\n");
    Write(layout.Win64() / L"Logs" / L"LE1MEVR.log", "log");
    Write(layout.Win64() / L"Logs" / L"LE1MEVR.prev.log", "log");
    ICHECK(Ok(Uninstall(layout, true, {})));
    ICHECK(fs::exists(layout.Full(paths::kModIni)) && fs::exists(layout.Win64() / L"Logs" / L"LE1MEVR.log"));
    ICHECK(fs::exists(layout.Full(paths::kHalcyonIni)));
    ICHECK(Ok(Install(layout, payload, options)));  // the files left by "keep" are on record again
    ICHECK(Ok(Uninstall(layout, false, {})));
    ICHECK(!fs::exists(layout.Full(paths::kModIni)) && !fs::exists(layout.Full(paths::kHalcyonIni)));
    ICHECK(!fs::exists(layout.Win64() / L"Logs") && !fs::exists(layout.Asi()));
    ICHECK(Ok(ApplySettings(layout, options.choices)));
    Status const settingsOnly = ReadStatus(root, "Folder");
    ICHECK(settingsOnly.hasRecord && settingsOnly.gameSettings && !settingsOnly.installed);
    ICHECK(!Repair(layout, payload).ok);  // "Not installed yet"
    ICHECK(Ok(RestoreSettings(layout)) && Read(layout.Full(paths::kGamerSettings)) == gamer);
    ICHECK(Ok(RecordPack(layout, "alot-le1", "ALOT for ME1")) && !ReadStatus(root, "Folder").installed);
    fs::remove(layout.ManifestFile(), ec);

    // 4. A read-only GamerSettings.ini: the install goes on (with a warning), Settings > Apply says why it can't.
    fresh();
    SetFileAttributesW(layout.Full(paths::kGamerSettings).c_str(), FILE_ATTRIBUTE_READONLY);
    ICHECK(ReadStatus(root, "Folder").gamerSettingsReadOnly);
    Outcome const ro = Install(layout, payload, options);
    ICHECK(ro.ok && fs::exists(layout.Full(paths::kModAsi)) && !ReadStatus(root, "Folder").gameSettings);
    bool warned = false;
    for (std::string const& line : ro.log) {
        warned = warned || (line.find("read-only") != std::string::npos && line.find("GamerSettings.ini") != std::string::npos);
    }
    ICHECK(warned);
    Outcome const apply = ApplySettings(layout, options.choices);
    ICHECK(!apply.ok && !apply.errors.empty() && apply.errors.back().find("read-only") != std::string::npos);
    ICHECK(Read(layout.Full(paths::kGamerSettings)) == gamer);
    SetFileAttributesW(layout.Full(paths::kGamerSettings).c_str(), FILE_ATTRIBUTE_NORMAL);

    // 5. The local data box: %LOCALAPPDATA%\MEVR only when asked (here a stand-in LOCALAPPDATA).
    wchar_t realLocal[MAX_PATH]{};
    GetEnvironmentVariableW(L"LOCALAPPDATA", realLocal, MAX_PATH);
    fs::path const fakeLocal = base / L"LocalAppData";
    SetEnvironmentVariableW(L"LOCALAPPDATA", fakeLocal.c_str());
    Write(fakeLocal / L"MEVR" / L"snapshots" / L"a.png", "png");
    ICHECK(Ok(Uninstall(layout, false, {}, false)) && fs::exists(fakeLocal / L"MEVR" / L"snapshots" / L"a.png"));
    ICHECK(Ok(Install(layout, payload, options)));
    ICHECK(Ok(Uninstall(layout, false, {}, true)) && !fs::exists(fakeLocal / L"MEVR"));
    SetEnvironmentVariableW(L"LOCALAPPDATA", realLocal);

    // 6. A lost install record, then a reinstall over our loader (the built bink2w64.dll next to this exe: its version
    // resource says MEVR): adopted, so the uninstall takes it all out and puts the original back.
    wchar_t self[MAX_PATH]{};
    GetModuleFileNameW(nullptr, self, MAX_PATH);
    fs::path const builtLoader = fs::path(self).parent_path() / L"bink2w64.dll";
    if (fs::exists(builtLoader)) {
        fresh();
        fs::copy_file(builtLoader, layout.Win64() / L"bink2w64.dll", fs::copy_options::overwrite_existing, ec);
        Write(payloadDir / L"bink2w64.dll", Read(builtLoader));
        ICHECK(ReadStatus(root, "Folder").bink == detect::BinkState::Ours);
        InstallOptions plain = options;
        plain.gameSettings = false;
        ICHECK(Ok(Install(layout, payload, plain)));
        fs::remove(layout.ManifestFile(), ec);
        Outcome const again = Install(layout, payload, plain);
        ICHECK(again.ok);
        {
            Transaction tx(layout);
            ICHECK(tx.Load());
            FileEntry const* bink = tx.Data().Find(paths::kBink);
            FileEntry const* original = tx.Data().Find(paths::kBinkOriginal);
            FileEntry const* asi = tx.Data().Find(paths::kModAsi);
            ICHECK(bink != nullptr && bink->action == "added" && original != nullptr && original->action == "renamed");
            ICHECK(asi != nullptr && asi->action == "added");
        }
        ICHECK(Ok(Uninstall(layout, false, {})));
        ICHECK(Read(layout.Win64() / L"bink2w64.dll") == "RAD original" && !fs::exists(layout.Win64() / L"bink2w64_original.dll"));
        ICHECK(!fs::exists(layout.Asi()));
        Write(payloadDir / L"bink2w64.dll", "our loader");
    } else {
        std::printf("  (no built bink2w64.dll next to the tests: the lost-record case is skipped)\n");
    }
    fs::remove_all(base, ec);
}

// A small PCConsoleTOC.bin built the game's way (7 buckets, five packages).
std::string SmallToc() {
    namespace toc = mevr::install::toc;
    toc::File file;
    file.buckets.resize(7);
    for (char const* bare : {"A.pcc", "Bb.pcc", "Ccc.pcc", "Dddd.pcc", "Startup.pcc"}) {
        toc::Entry e;
        e.name = std::string("BioGame\\CookedPCConsole\\") + bare;
        e.size = static_cast<std::uint32_t>(e.name.size() * 1000);
        file.buckets[toc::Hash(bare) % 7].push_back(e);
    }
    return toc::Serialize(file);
}

// The first-run problems of research/33 section 9 through the Installer, on a fake game under %TEMP%: a game never
// started (no GamerSettings.ini: the settings wait, Repair applies them once the game has made the file), an upgrade from
// Halcyon's upstream MELE-VR (its MELEVR.ini normalised, each change undone by a "keep my settings" uninstall), and
// Steam's "verify files" (the cockpit's TOC entry back by Repair).
void TestFirstRunInstall() {
    using namespace mevr::install;
    std::filesystem::path const temp = mevr::tests::TempRoot();
    fs::path const base = fs::path(temp) / L"mevr-install-firstrun";
    fs::path const root = base / L"Mass Effect Legendary Edition";
    std::error_code ec;
    fs::remove_all(base, ec);
    Layout const layout{root};
    fs::path const payloadDir = base / L"payload";
    Write(payloadDir / L"LE1MEVR.asi", "new ASI");
    Write(payloadDir / L"bink2w64.dll", "our loader");
    Write(payloadDir / L"fonts" / L"A.ttf", "font");
    Write(payloadDir / L"menu" / L"main.rml", "<rml/>");
    Write(payloadDir / L"cockpit" / L"BIOG_MEVR_Cockpit.pcc", std::string(4321, 'p'));
    Write(payloadDir / L"cockpit" / L"cockpit.txt", "seat 0 0 0\r\n");
    Payload const payload{payloadDir};
    ICHECK(payload.Valid() && payload.HasCockpit());
    std::string const toc = SmallToc();
    auto fresh = [&] {
        fs::remove_all(root, ec);
        Write(layout.Win64() / L"MassEffect1.exe", "exe");
        Write(layout.Win64() / L"bink2w64.dll", "a proxy");  // no version resource: "another proxy" in front of...
        Write(layout.Win64() / L"bink2w64_original.dll", "RAD original");
        Write(layout.Full(paths::kToc), toc);
    };
    InstallOptions options;
    options.ignoreVersion = true;
    options.choices.target = settings::TargetFor("auto", 0, 0);  // the setup's default with no headset size known
    options.choices.eyeSizeAtFirstStart = true;

    // 1. Never started: no GamerSettings.ini. The install goes on, says so, and keeps the choices.
    fresh();
    ICHECK(!ReadStatus(root, "Folder").hasGamerSettings);
    Outcome const in = Install(layout, payload, options);
    ICHECK(in.ok);
    bool said = false;
    for (std::string const& line : in.log) {
        said = said || (line.find("hasn't been started") != std::string::npos && line.find("GamerSettings.ini") != std::string::npos);
    }
    ICHECK(said);
    Status s = ReadStatus(root, "Folder");
    ICHECK(s.installed && !s.gameSettings && s.pendingSettings.has_value());
    ICHECK(s.pendingSettings && s.pendingSettings->width == 2048 && s.pendingSettings->height == 2124 && s.pendingSettings->hdrOff);
    ICHECK(s.eyeSizeAtFirstStart && s.pendingSettings && s.pendingSettings->eyeSizeAtFirstStart);  // the mod's job later
    ICHECK(s.needsRepair.empty());
    ICHECK(ini::Get(Read(layout.Full(paths::kHalcyonIni)), "profile:Default", "sfr2ResX") == std::optional<std::string>("4096"));  // not yet
    // Repair before the first start: nothing to apply yet, and it says why.
    Outcome const early = Repair(layout, payload);
    ICHECK(early.ok && ReadStatus(root, "Folder").pendingSettings.has_value() && !fs::exists(layout.Full(paths::kGamerSettings)));
    // The game's first start makes the file; Repair applies what was chosen at install.
    std::string const gamer = "[SystemSettings]\r\nFullscreen=True\r\nResX=1920\r\nResY=1080\r\nUseVSync=True\r\n\r\n[HDR]\r\nDesiredRange=DynamicRange_HDR\r\n";
    Write(layout.Full(paths::kGamerSettings), gamer);
    ICHECK(ReadStatus(root, "Folder").hasGamerSettings);
    Outcome const later = Repair(layout, payload);
    ICHECK(later.ok);
    std::string const g = Read(layout.Full(paths::kGamerSettings));
    ICHECK(settings::Read(g).resX == 2048 && settings::Read(g).resY == 2124 && settings::Read(g).borderless && !settings::Read(g).hdr);
    ICHECK(ini::Get(Read(layout.Full(paths::kHalcyonIni)), "profile:Default", "sfr2ResX") == std::optional<std::string>("2048"));
    s = ReadStatus(root, "Folder");
    ICHECK(s.gameSettings && !s.pendingSettings && s.eyeSizeAtFirstStart);  // carried through the pending settings
    // An existing Performance install keeps its size on update. Applying Automatic sizes the next VR session again.
    settings::Choices fixed;
    fixed.target = settings::TargetFor("performance", 0, 0);
    ICHECK(Ok(ApplySettings(layout, fixed)) && !ReadStatus(root, "Folder").eyeSizeAtFirstStart);
    std::string const sizedModIni = "[Display]\r\neyeSizeSet=1\r\notherSetting=42\r\n";
    Write(layout.Full(paths::kModIni), sizedModIni);
    // The three games' settings.ini (research/25 section 20; LOCALAPPDATA is the tests' own here): the marker is ME1's own.
    fs::path const sharedSettings = LocalDataDir() / L"settings.ini";
    std::string const sharedText = "[Display]\r\nsteamvrSmoothing=0\r\n[Display.LE1]\r\neyeSizeSet=1\r\n[Display.LE2]\r\neyeSizeSet=1\r\n";
    Write(sharedSettings, sharedText);
    ICHECK(Ok(Install(layout, payload, options)));
    ICHECK(settings::Read(Read(layout.Full(paths::kGamerSettings))).resX == 3072);
    ICHECK(Read(layout.Full(paths::kModIni)) == sizedModIni);  // an update preserves the player's sizing
    ICHECK(Read(sharedSettings) == sharedText);
    ICHECK(Ok(ApplySettings(layout, options.choices)));
    ICHECK(settings::Read(Read(layout.Full(paths::kGamerSettings))).resX == 2048 && ReadStatus(root, "Folder").eyeSizeAtFirstStart);
    ICHECK(Read(layout.Full(paths::kModIni)) == "[Display]\r\neyeSizeSet=0\r\notherSetting=42\r\n");
    ICHECK(ini::Get(Read(sharedSettings), "Display.LE1", "eyeSizeSet") == std::optional<std::string>("0"));
    ICHECK(ini::Get(Read(sharedSettings), "Display.LE2", "eyeSizeSet") == std::optional<std::string>("1"));  // ME2's own stays
    fs::remove(sharedSettings, ec);
    // Restore: the game's own file again; nothing waits.
    ICHECK(Ok(RestoreSettings(layout)) && Read(layout.Full(paths::kGamerSettings)) == gamer && !ReadStatus(root, "Folder").pendingSettings);
    ICHECK(!ReadStatus(root, "Folder").eyeSizeAtFirstStart);
    ICHECK(Ok(Uninstall(layout, false, {})));
    ICHECK(Read(layout.Full(paths::kToc)) == toc && !fs::exists(layout.Asi()));
    // The choices survive the manifest's JSON.
    {
        Manifest m;
        m.pendingSettings = PendingFromChoices(options.choices);
        auto const back = Manifest::FromJson(m.ToJson());
        ICHECK(back && back->pendingSettings == m.pendingSettings);
        ICHECK(ChoicesFromPending(*m.pendingSettings).target.width == 2048);
        ICHECK(Manifest::FromJson(Manifest{}.ToJson()) && !Manifest::FromJson(Manifest{}.ToJson())->pendingSettings);
    }

    // 2. Upgrading from upstream: its MELEVR.ini put in the ASI folder. Normalised on install (every slot), its other
    // values kept; a "keep my settings" uninstall puts back each value still as we set it; a value the player changed since
    // stays theirs.
    fresh();
    Write(layout.Full(paths::kGamerSettings), gamer);
    std::string const upstream = "[active]\r\nprofile=Default\r\n\r\n[profile:Default]\r\nvrMode = 1\r\nsfr2ResX = 4096\r\nsfr2ResY = 4250\r\n"
                                 "firstRunDone = 0\r\nmenuKey = 45\r\nfpEnabled = 0\r\nmirrorPresentEvery = 1\r\nsfr2HalfEyeUU = 3.4\r\n\r\n"
                                 "[profile:Custom 1]\r\nvrMode = 3\r\nfpEnabled = 0\r\n";
    Write(layout.Full(paths::kHalcyonIni), upstream);
    ICHECK(Ok(Install(layout, payload, options)));
    std::string h = Read(layout.Full(paths::kHalcyonIni));
    for (char const* slot : {"profile:Default", "profile:Custom 1"}) {
        ICHECK(ini::Get(h, slot, "vrMode") == std::optional<std::string>("2"));
        ICHECK(ini::Get(h, slot, "fpEnabled") == std::optional<std::string>("1"));
        ICHECK(ini::Get(h, slot, "firstRunDone") == std::optional<std::string>("1"));
        ICHECK(ini::Get(h, slot, "mirrorPresentEvery") == std::optional<std::string>("2"));
        ICHECK(ini::Get(h, slot, "menuKey") == std::optional<std::string>("220"));
    }
    ICHECK(ini::Get(h, "profile:Default", "sfr2HalfEyeUU") == std::optional<std::string>("3.4"));
    ICHECK(ini::Get(h, "profile:Default", "sfr2ResX") == std::optional<std::string>("2048"));  // the Automatic starting size
    {
        Transaction tx(layout);
        ICHECK(tx.Load());
        FileEntry const* entry = tx.Data().Find(paths::kHalcyonIni);
        ICHECK(entry != nullptr && entry->userData && entry->edits.size() >= 10);  // every change on record
    }
    // An update over the top changes nothing more: the slots are this mod's now.
    ICHECK(Ok(Install(layout, payload, options)) && Read(layout.Full(paths::kHalcyonIni)) == h);
    ICHECK(Ok(Uninstall(layout, true, {})));
    ICHECK(Read(layout.Full(paths::kHalcyonIni)) == upstream);  // kept, exactly as it came
    // Again, and this time the player picks Depth (DIBR) in the Custom 1 slot through our menu before uninstalling (the
    // in-game save writes every key, sfr2MetricDepth among them).
    ICHECK(Ok(Install(layout, payload, options)));
    h = ini::Set(Read(layout.Full(paths::kHalcyonIni)), "profile:Custom 1", "vrMode", "3");
    h = ini::Set(h, "profile:Custom 1", "sfr2MetricDepth", "1.00");
    Write(layout.Full(paths::kHalcyonIni), h);
    ICHECK(Ok(Repair(layout, payload)) && ini::Get(Read(layout.Full(paths::kHalcyonIni)), "profile:Custom 1", "vrMode") == std::optional<std::string>("3"));
    ICHECK(Ok(Uninstall(layout, true, {})));
    std::string const kept = Read(layout.Full(paths::kHalcyonIni));
    ICHECK(ini::Get(kept, "profile:Custom 1", "vrMode") == std::optional<std::string>("3"));  // theirs since
    ICHECK(ini::Get(kept, "profile:Default", "vrMode") == std::optional<std::string>("1"));   // ours, put back
    ICHECK(ini::Get(kept, "profile:Default", "menuKey") == std::optional<std::string>("45"));
    // Reinstalled: the slot the player saved in game is still theirs (Depth stays); the untouched one is normalised again.
    ICHECK(Ok(Install(layout, payload, options)));
    h = Read(layout.Full(paths::kHalcyonIni));
    ICHECK(ini::Get(h, "profile:Custom 1", "vrMode") == std::optional<std::string>("3"));
    ICHECK(ini::Get(h, "profile:Default", "vrMode") == std::optional<std::string>("2"));
    // The player deletes it; Repair writes the release file, wholly ours from then on: a "keep" uninstall leaves it as written
    // (the key edits recorded on the old file don't apply to it).
    fs::remove(layout.Full(paths::kHalcyonIni), ec);
    ICHECK(Ok(Repair(layout, payload)) && Read(layout.Full(paths::kHalcyonIni)) == ini::HalcyonReleaseIni());
    ICHECK(Ok(Uninstall(layout, true, {})) && Read(layout.Full(paths::kHalcyonIni)) == ini::HalcyonReleaseIni());
    // A full uninstall deletes it (the player's VR data, as before).
    ICHECK(Ok(Install(layout, payload, options)));
    ICHECK(Ok(Uninstall(layout, false, {})) && !fs::exists(layout.Full(paths::kHalcyonIni)));

    // 3. Steam's "verify files": the game's own TOC back (and the cockpit's package gone): Status says so, Repair puts both back.
    fresh();
    Write(layout.Full(paths::kGamerSettings), gamer);
    ICHECK(Ok(Install(layout, payload, options)));
    std::string const installedToc = Read(layout.Full(paths::kToc));
    ICHECK(installedToc != toc && ReadStatus(root, "Folder").needsRepair.empty());
    Write(layout.Full(paths::kToc), toc);
    fs::remove(layout.Full(paths::kCockpitPackage), ec);
    std::vector<std::string> const bad = ReadStatus(root, "Folder").needsRepair;
    ICHECK(bad.size() == 2 && std::find(bad.begin(), bad.end(), paths::kToc) != bad.end() &&
           std::find(bad.begin(), bad.end(), paths::kCockpitPackage) != bad.end());
    ICHECK(Ok(Repair(layout, payload)));
    ICHECK(Read(layout.Full(paths::kToc)) == installedToc && fs::exists(layout.Full(paths::kCockpitPackage)));
    ICHECK(ReadStatus(root, "Folder").needsRepair.empty());
    ICHECK(Ok(Uninstall(layout, false, {})) && Read(layout.Full(paths::kToc)) == toc);

    // 4. A lost install record, then a reinstall over our loader (the built bink2w64.dll next to this exe): the cockpit's
    // script, package and TOC entry are adopted with the rest, so the uninstall takes them out too.
    wchar_t self[MAX_PATH]{};
    GetModuleFileNameW(nullptr, self, MAX_PATH);
    fs::path const builtLoader = fs::path(self).parent_path() / L"bink2w64.dll";
    if (fs::exists(builtLoader)) {
        fresh();
        fs::copy_file(builtLoader, layout.Win64() / L"bink2w64.dll", fs::copy_options::overwrite_existing, ec);
        Write(payloadDir / L"bink2w64.dll", Read(builtLoader));
        InstallOptions plain = options;
        plain.gameSettings = false;
        ICHECK(Ok(Install(layout, payload, plain)));
        fs::remove(layout.ManifestFile(), ec);
        ICHECK(Ok(Install(layout, payload, plain)));
        {
            Transaction tx(layout);
            ICHECK(tx.Load());
            FileEntry const* pkg = tx.Data().Find(paths::kCockpitPackage);
            FileEntry const* tocEntry = tx.Data().Find(paths::kToc);
            ICHECK(pkg != nullptr && pkg->action == "added");
            ICHECK(tocEntry != nullptr && tocEntry->toc.size() == 1 && !tocEntry->toc[0].before);
        }
        ICHECK(Ok(Uninstall(layout, false, {})));
        ICHECK(Read(layout.Full(paths::kToc)) == toc && !fs::exists(layout.Full(paths::kCockpitPackage)) && !fs::exists(layout.Asi()));
        ICHECK(Read(layout.Win64() / L"bink2w64.dll") == "RAD original");
    } else {
        std::printf("  (no built bink2w64.dll next to the tests: the lost-record cockpit case is skipped)\n");
    }
    fs::remove_all(base, ec);
}

// PCConsoleTOC.bin (install/Toc, research/47 "Players get it").
void TestToc() {
    namespace toc = mevr::install::toc;
    // Where the game's own TOC (5126 buckets) keeps these: the first bucket, the last, and where the packager put ours.
    ICHECK(toc::Hash("BIOA_END80_00_DSG.pcc") % 5126 == 0);
    ICHECK(toc::Hash("BIOA_WAR30_02_PLC.pcc") % 5126 == 5125);
    ICHECK(toc::Hash("BIOG_MEVR_Cockpit.pcc") % 5126 == 1558);
    ICHECK(toc::Hash("biog_mevr_cockpit.PCC") == toc::Hash("BIOG_MEVR_Cockpit.pcc"));
    // A small TOC built the game's way, written, read back, edited.
    toc::File file;
    file.buckets.resize(7);
    for (char const* bare : {"A.pcc", "Bb.pcc", "Ccc.pcc", "Dddd.pcc", "Startup.pcc"}) {
        toc::Entry e;
        e.name = std::string("BioGame\\CookedPCConsole\\") + bare;
        e.size = static_cast<std::uint32_t>(e.name.size() * 1000);
        file.buckets[toc::Hash(bare) % 7].push_back(e);
    }
    ICHECK(toc::Consistent(file));
    std::string const bytes = toc::Serialize(file);
    ICHECK(bytes.size() % 4 == 0);
    auto const back = toc::Parse(bytes);
    ICHECK(back.has_value() && toc::Serialize(*back) == bytes);
    if (!back) {
        return;
    }
    toc::File edited = *back;
    std::string const name = "BioGame\\CookedPCConsole\\BIOG_MEVR_Cockpit.pcc";
    ICHECK(!toc::Find(edited, name));
    ICHECK(!toc::Set(edited, name, 29338932));  // added
    ICHECK(toc::Consistent(edited));
    auto const reread = toc::Parse(toc::Serialize(edited));
    ICHECK(reread && toc::Find(*reread, "biogame\\cookedpcconsole\\biog_mevr_cockpit.pcc") == std::optional<std::uint32_t>(29338932));
    ICHECK(toc::Set(edited, name, 5) == std::optional<std::uint32_t>(29338932));  // updated
    ICHECK(toc::Remove(edited, name) && !toc::Remove(edited, name));
    ICHECK(toc::Serialize(edited) == bytes);  // out again: byte for byte the TOC before
    // An entry in the wrong bucket: not a TOC we edit.
    toc::File wrong = *back;
    toc::Entry stray;
    stray.name = "BioGame\\CookedPCConsole\\A.pcc";
    wrong.buckets[(toc::Hash("A.pcc") + 1) % 7].push_back(stray);
    ICHECK(!toc::Consistent(wrong));
    ICHECK(!toc::Parse("not a toc"));
    // The game's own file, when given (MEVR_TOC_FILE): read and written back byte for byte.
    if (wchar_t real[MAX_PATH]{}; GetEnvironmentVariableW(L"MEVR_TOC_FILE", real, MAX_PATH) > 0) {
        auto const game = mevr::install::ReadFile(fs::path(real));
        auto const parsed = game ? toc::Parse(*game) : std::nullopt;
        ICHECK(parsed && toc::Consistent(*parsed) && toc::Serialize(*parsed) == *game);
        std::printf("  TOC round trip of the game's own file: %s\n", parsed && toc::Serialize(*parsed) == *game ? "identical" : "DIFFERENT");
    }

    // Through the manifest: set, verify, uninstall takes it out again (a fake game folder; no game needed).
    std::filesystem::path const temp = mevr::tests::TempRoot();
    fs::path const base = fs::path(temp) / L"mevr-install-toc";
    std::error_code ec;
    fs::remove_all(base, ec);
    mevr::install::Layout const layout{base / L"Mass Effect Legendary Edition"};
    namespace paths = mevr::install::paths;
    Write(layout.Full(paths::kToc), bytes);
    {
        mevr::install::Transaction tx(layout);
        ICHECK(tx.Load());
        ICHECK(tx.SetTocEntry(paths::kToc, paths::kCockpitTocName, 1234));
        ICHECK(tx.Verify().empty());
    }
    auto const installed = toc::Parse(Read(layout.Full(paths::kToc)));
    ICHECK(installed && toc::Find(*installed, paths::kCockpitTocName) == std::optional<std::uint32_t>(1234));
    {
        // Steam's "verify files" puts the game's TOC back: Verify reports it for Repair.
        Write(layout.Full(paths::kToc), bytes);
        mevr::install::Transaction tx(layout);
        ICHECK(tx.Load());
        auto const bad = tx.Verify();
        ICHECK(bad.size() == 1 && bad[0] == paths::kToc);
        ICHECK(tx.SetTocEntry(paths::kToc, paths::kCockpitTocName, 1234) && tx.Verify().empty());
        // The manifest survives a reload with the entry's record.
        mevr::install::Transaction again(layout);
        ICHECK(again.Load());
        auto const* entry = again.Data().Find(paths::kToc);
        ICHECK(entry != nullptr && entry->action == "toc" && entry->toc.size() == 1 && !entry->toc[0].before && entry->toc[0].after == 1234);
        ICHECK(again.Uninstall(false));
    }
    ICHECK(Read(layout.Full(paths::kToc)) == bytes);
    fs::remove_all(base, ec);
}

void TestLoaderCore() {
    namespace ld = mevr::loader;
    using G = mevr::loader::spi::Game;
    ICHECK(ld::HostFromExeName(L"MassEffect1.exe") == G::LE1);
    ICHECK(ld::HostFromExeName(L"masseffect3.EXE") == G::LE3);
    ICHECK(ld::HostFromExeName(L"MassEffectLauncher.exe") == G::Launcher);
    ICHECK(!ld::HostFromExeName(L"mevr-loader-test.exe"));
    bool tooLong = false;
    auto const p = ld::ParsePattern("48 8B ?? 05 ? C3");
    ICHECK(p && p->bytes.size() == 6 && !p->mask[2] && !p->mask[4] && p->bytes[1] == 0x8B);
    ICHECK(!ld::ParsePattern("48 8G"));
    ICHECK(!ld::ParsePattern("?? 48"));  // a leading wildcard has nothing to anchor on
    ICHECK(!ld::ParsePattern(""));
    std::string longText;
    for (int i = 0; i < 101; ++i) {
        longText += "90 ";
    }
    ICHECK(!ld::ParsePattern(longText, &tooLong) && tooLong);
    std::uint8_t const memory[] = {0x00, 0x48, 0x8B, 0x01, 0x48, 0x8B, 0x77, 0x05, 0x11, 0xC3, 0x00};
    ICHECK(p && ld::FindPattern(memory, *p) == std::optional<std::size_t>(4));
    auto const missing = ld::ParsePattern("C3 C3");
    ICHECK(missing && !ld::FindPattern(memory, *missing));
    // The DRM check: 90% of the samples must differ from the file.
    ICHECK(ld::LooksDecrypted(256, 256));
    ICHECK(ld::LooksDecrypted(231, 256));
    ICHECK(!ld::LooksDecrypted(200, 256));
    ICHECK(!ld::LooksDecrypted(3, 256));  // still encrypted: only relocated windows differ
    ICHECK(!ld::LooksDecrypted(0, 0));
    auto const offsets = ld::SampleOffsets(0xF9BB81, 256, 16);
    ICHECK(offsets.size() == 256 && offsets.front() == 0 && offsets.back() == 0xF9BB81 - 16);
    ICHECK(ld::SampleOffsets(8, 4, 16).empty());
    // Which plugins attach: LE1MEVR.asi declares LE1 only (1 << 1) and SPI 3.
    ICHECK(ld::ShouldAttach(1 << 1, 3, G::LE1));
    ICHECK(!ld::ShouldAttach(1 << 1, 3, G::LE2));
    ICHECK(!ld::ShouldAttach(1 << 1, 4, G::LE1));
    ICHECK(ld::ShouldAttach(0, 3, std::nullopt));
    auto const sorted = ld::SortAsiNames({L"b.asi", L"A.asi", L"LE1MEVR.asi"});
    ICHECK(sorted.size() == 3 && sorted[0] == L"A.asi" && sorted[2] == L"LE1MEVR.asi");
}

// The voice orders as optional content (research/33 section 14, install/Voice): the catalogue's layout matches what
// plugin/Voice and plugin/VoiceModel look for, the model's release lookup, and the manifest's content entries (placed,
// checked by size or SHA-256, left out of Repair's check, removed alone or with the uninstall). No network: Install is
// only run up to its refusals.
void TestVoice() {
    using namespace mevr::install;
    namespace voice = mevr::install::voice;
    auto under = [](std::string_view path, std::string_view dir) { return path.size() > dir.size() + 1 && path.substr(0, dir.size()) == dir && path[dir.size()] == '/'; };
    auto hex64 = [](std::string const& s) { return s.size() == 64 && s.find_first_not_of("0123456789abcdef") == std::string::npos; };

    // ---- The catalogue: tools/fetch-voice.ps1's files, where tools/deploy-asi.ps1 puts them.
    std::vector<voice::Part> const& parts = voice::Catalogue();
    ICHECK(parts.size() == 6 && parts.front().id == "recognizer" && parts.back().id == "llm-model");
    {
        // Each game's own ASI\voice; Mass Effect 1's paths as they were before the sequels had voice orders.
        Layout const le1{fs::path(L"R")};
        Layout const le2{fs::path(L"R"), GameId::LE2};
        Layout const le3{fs::path(L"R"), GameId::LE3};
        ICHECK(voice::Dir(le1) == std::string(paths::kAsi) + "/voice" && voice::Dir(le1) == "Game/ME1/Binaries/Win64/ASI/voice");
        ICHECK(voice::Dll(le1) == "Game/ME1/Binaries/Win64/ASI/voice/MEVR-Voice.dll" && under(voice::Dll(le1), voice::Dir(le1)));
        ICHECK(voice::Dll(le2) == "Game/ME2/Binaries/Win64/ASI/voice/MEVR-Voice.dll");
        ICHECK(voice::Target(le3, voice::kLlmModel) == "Game/ME3/Binaries/Win64/ASI/voice/llm/model.gguf");
    }
    ICHECK(std::string(voice::kLlmModel) == std::string(voice::kLlmDir) + "/model.gguf");  // plugin/VoiceModel's default
    std::vector<std::string> targets;
    for (voice::Part const& p : parts) {
        ICHECK(!p.name.empty() && !p.licence.empty() && !p.origin.empty());
        ICHECK(voice::Find(p.id) == &p);
        ICHECK(voice::ContentTag(p.id) == "voice/" + p.id);
        for (voice::Source const& s : p.sources) {
            ICHECK(s.url.rfind("https://github.com/", 0) == 0 || s.url.rfind("https://huggingface.co/", 0) == 0);
            ICHECK(s.size > 0 && hex64(s.sha256));  // every fixed download pinned
            ICHECK(!s.files.empty());
            ICHECK((s.archive == voice::Archive::None) == (s.files.size() == 1 && s.files[0].member.empty()));
            for (voice::FileSpec const& f : s.files) {
                // Relative to ASI\voice: no game root, no climbing out.
                ICHECK(!f.target.empty() && f.target.rfind("Game/", 0) != 0 && f.target.front() != '/' && f.target.find("..") == std::string::npos);
                ICHECK(f.size > 0);
                ICHECK(f.sha256.empty() || hex64(f.sha256));
                ICHECK(std::find(targets.begin(), targets.end(), f.target) == targets.end());  // one part per file
                targets.push_back(f.target);
            }
        }
    }
    ICHECK(voice::Find("llm-model")->sources.empty() && voice::Find("llm-model")->modelSize > 600'000'000ull);
    ICHECK(voice::Find("nope") == nullptr);
    auto has = [&](std::string const& t) { return std::find(targets.begin(), targets.end(), t) != targets.end(); };
    ICHECK(has(voice::kOnnxRuntime));
    for (char const* size : {"tiny", "small", "medium"}) {
        // plugin/Voice: ASI\voice\models\<model>-streaming-en with its streaming_config.json; Moonshine's eight files.
        std::string const dir = std::string(voice::kModelsDir) + "/" + size + "-streaming-en/";
        for (char const* f : {"streaming_config.json", "frontend.model.ort", "frontend.weights.ort", "encoder.ort", "adapter.ort", "cross_kv.ort",
                 "decoder_kv.ort", "tokenizer.bin"}) {
            ICHECK(has(dir + f));
        }
        voice::Part const* p = voice::Find(std::string("models-") + size);
        ICHECK(p != nullptr && p->sources.size() == 8);
    }
    // plugin/VoiceModel loads llama.dll from ASI\voice\llm; it imports ggml and ggml-base, which imports libomp; ggml loads a CPU backend.
    for (char const* f : {"llama.dll", "ggml.dll", "ggml-base.dll", "libomp.dll", "ggml-cpu-x64.dll", "ggml-cpu-haswell.dll"}) {
        ICHECK(has(std::string(voice::kLlmDir) + "/" + f));
    }
    ICHECK(!has(voice::kDllName));  // ours ships in the release, never downloaded

    // ---- The choices.
    ICHECK((voice::PartsFor({}) == std::vector<std::string>{"recognizer", "models-tiny", "llm-runtime", "llm-model"}));
    voice::Choices bare;
    bare.llm = false;
    ICHECK((voice::PartsFor(bare) == std::vector<std::string>{"recognizer", "models-tiny"}));
    voice::Choices all{true, true, true};
    ICHECK(voice::PartsFor(all).size() == 6);
    voice::Sizes const small = voice::SizesFor(voice::PartsFor(bare));
    ICHECK(small.download > 60'000'000ull && small.download < 80'000'000ull);  // Moonshine's release (26 MB) and the tiny models (45 MB)
    ICHECK(small.disk > 55'000'000ull && small.disk < 65'000'000ull);         // onnxruntime.dll (14 MB) and the models
    ICHECK(voice::SizesFor({"llm-model"}).download == voice::Find("llm-model")->modelSize);
    ICHECK(voice::SizesFor({"llm-model"}, 1234).download == 1234);
    ICHECK(voice::SizesFor({"nope"}).download == 0);

    // ---- The model's release.
    ICHECK(voice::ReleaseByTagApi(updates::kDefaultRepo, voice::kModelTag) ==
        "https://api.github.com/repos/dnehring/MEVR/releases/tags/voice-model-1");
    ICHECK(voice::ReleaseByTagApi("https://github.com/someone/fork.git/", "v1.2") == "https://api.github.com/repos/someone/fork/releases/tags/v1.2");
    ICHECK(voice::ReleaseByTagApi(updates::kDefaultRepo, "a/b").empty());
    ICHECK(voice::ReleaseByTagApi(updates::kDefaultRepo, "").empty());
    ICHECK(voice::ReleaseByTagApi(updates::kPlaceholderRepo, voice::kModelTag).empty());
    ICHECK(voice::ReleaseByTagApi("https://example.com/a/b", voice::kModelTag).empty());
    std::string const sha(64, 'a');
    std::string const release = R"({"tag_name": "voice-model-1", "assets": [
        {"name": "notes.txt", "browser_download_url": "https://github.com/dnehring/MEVR/releases/download/voice-model-1/notes.txt", "size": 5},
        {"name": "model.gguf", "size": 639446880, "digest": "sha256:)" + std::string(64, 'A') + R"(",
         "browser_download_url": "https://github.com/dnehring/MEVR/releases/download/voice-model-1/model.gguf"}]})";
    std::string why;
    auto const model = voice::ModelFromRelease(release, voice::kModelAsset, &why);
    ICHECK(model.has_value());
    if (model) {
        ICHECK(model->size == 639446880ull && model->sha256 == sha && model->archive == voice::Archive::None);
        ICHECK(model->files.size() == 1 && model->files[0].target == voice::kLlmModel && model->files[0].sha256 == sha);
    }
    ICHECK(!voice::ModelFromRelease(release, "other.gguf", &why) && why.find("has no file called other.gguf") != std::string::npos);
    ICHECK(!voice::ModelFromRelease(R"({"assets": [{"name": "m.gguf", "browser_download_url": "https://evil.example/m.gguf", "size": 1}]})", "m.gguf", &why) &&
        why.find("github.com") != std::string::npos);
    ICHECK(!voice::ModelFromRelease("[]", "m.gguf", &why));
    auto const noDigest = voice::ModelFromRelease(R"({"assets": [{"name": "m.gguf", "browser_download_url": "https://github.com/a/b/m.gguf", "size": 7,
        "digest": "md5:abc"}]})", "m.gguf");
    ICHECK(noDigest && noDigest->sha256.empty() && noDigest->size == 7);

    std::filesystem::path const temp = mevr::tests::TempRoot();
    fs::path const base = fs::path(temp) / L"mevr-install-voice";
    std::error_code ec;
    fs::remove_all(base, ec);
    {
        voice::ModelSource const none = voice::ReadModelSource(base / L"missing.ini");
        ICHECK(none.repo == updates::kDefaultRepo && none.tag == voice::kModelTag && none.asset == voice::kModelAsset && none.url.empty());
        Write(base / L"MEVR-Setup.ini", "[Update]\r\nrepo = https://github.com/someone/fork\r\n[Voice]\r\nmodelTag = voice-model-2 \r\n"
                                         "modelSha256 = not-a-sum\r\nmodelSize = 12x\r\n");
        voice::ModelSource const set = voice::ReadModelSource(base / L"MEVR-Setup.ini");
        ICHECK(set.repo == "https://github.com/someone/fork" && set.tag == "voice-model-2" && set.sha256.empty() && set.size == 0);
        Write(base / L"MEVR-Setup.ini", "[Voice]\r\nmodelRepo = https://github.com/a/b\r\nmodelUrl = https://example.org/m.gguf\r\nmodelSha256 = " +
            std::string(64, 'B') + "\r\nmodelSize = 99\r\n");
        voice::ModelSource const direct = voice::ReadModelSource(base / L"MEVR-Setup.ini");
        ICHECK(direct.repo == "https://github.com/a/b" && direct.url == "https://example.org/m.gguf" && direct.sha256 == std::string(64, 'b') &&
            direct.size == 99);
        voice::ModelSource plain = direct;
        plain.url = "http://example.org/m.gguf";
        ICHECK(!voice::FindModel(plain).source);  // only https (no request made)
        voice::ModelLookup const fromUrl = voice::FindModel(direct);
        ICHECK(fromUrl.source && fromUrl.source->files.size() == 1 && fromUrl.source->files[0].target == voice::kLlmModel && fromUrl.source->size == 99);
    }
    {
        auto const req = ParseSetupRequest(R"({"page": "content", "packs": ["voice", "nope", "alot-le1"], "pid": 1})");
        ICHECK(req && (req->packs == std::vector<std::string>{"voice", "alot-le1"}));
    }

    // ---- The manifest's content entries on a fake game.
    fs::path const root = base / L"Mass Effect Legendary Edition";
    Layout const layout{root};
    Write(layout.Win64() / L"MassEffect1.exe", "exe");
    Write(layout.Win64() / L"bink2w64.dll", "RAD original");
    fs::path const downloads = base / L"downloads";
    std::string const tiny = voice::Target(layout, std::string(voice::kModelsDir) + "/tiny-streaming-en/encoder.ort");
    std::string const config = voice::Target(layout, std::string(voice::kModelsDir) + "/tiny-streaming-en/streaming_config.json");
    std::string const gguf = voice::Target(layout, voice::kLlmModel);
    Write(layout.Full(gguf), "a model the player put there");  // replaced, put back by Remove
    {
        Transaction tx(layout);
        ICHECK(tx.Load() && !tx.Exists());
        ICHECK(!voice::ReadState(layout).dll);
        Write(base / L"MEVR-Voice.dll", "our recognizer interface");
        ICHECK(tx.CopyIn(base / L"MEVR-Voice.dll", voice::Dll(layout)));  // the mod's own
        Write(downloads / L"encoder.ort", "encoder bytes");
        Write(downloads / L"streaming_config.json", "{}");
        Write(downloads / L"model.gguf", "fine-tuned");
        ICHECK(tx.PlaceIn(downloads / L"encoder.ort", tiny, Sha256("encoder bytes"), voice::ContentTag("models-tiny")));
        ICHECK(tx.PlaceIn(downloads / L"streaming_config.json", config, Sha256("{}"), voice::ContentTag("models-tiny")));
        ICHECK(tx.PlaceIn(downloads / L"model.gguf", gguf, Sha256("fine-tuned"), voice::ContentTag("llm-model")));
        ICHECK(!fs::exists(downloads / L"encoder.ort"));  // moved, not copied
        ICHECK(!tx.PlaceIn(downloads / L"gone.bin", config, "", voice::ContentTag("models-tiny")));  // a missing download
        ICHECK(tx.Errors().size() == 1);
    }
    ICHECK(Read(layout.Full(tiny)) == "encoder bytes" && Read(layout.Full(gguf)) == "fine-tuned");
    {
        Transaction tx(layout);
        ICHECK(tx.Load() && tx.Exists());
        FileEntry const* e = tx.Data().Find(tiny);
        ICHECK(e != nullptr && e->action == "added" && e->content == "voice/models-tiny" && e->size == 13 && e->sha256 == Sha256("encoder bytes"));
        FileEntry const* m = tx.Data().Find(gguf);
        ICHECK(m != nullptr && m->action == "replaced" && !m->backup.empty() && m->content == "voice/llm-model");
        FileEntry const* dll = tx.Data().Find(voice::Dll(layout));
        ICHECK(dll != nullptr && dll->content.empty());
        // The manifest's JSON keeps them.
        auto const again = Manifest::FromJson(tx.Data().ToJson());
        ICHECK(again && again->Find(tiny) && again->Find(tiny)->content == "voice/models-tiny" && again->Find(tiny)->size == 13);
        ICHECK(again && again->Find(voice::Dll(layout)) && again->Find(voice::Dll(layout))->content.empty());
        ICHECK(tx.VerifyContent("voice", false).empty() && tx.VerifyContent("voice", true).empty());
        ICHECK(tx.VerifyContent("voice/models-tiny", true).empty() && tx.VerifyContent("voi", false).empty());
    }
    voice::State st = voice::ReadState(layout);
    ICHECK(st.dll && st.Has("models-tiny") && st.Has("llm-model") && !st.Has("recognizer") && st.damaged.empty() && !st.recorded);
    ICHECK(!st.Complete("models-tiny") && !st.Reusable("models-tiny") && st.Reusable("llm-model"));
    // Changed files: Repair's check never lists downloads (it can't put them back); the content check does, by size quickly and
    // by SHA-256 when asked.
    Write(layout.Full(tiny), "encoder BYTES");  // the same size
    Write(layout.Full(config), "{ }");          // another size
    {
        Transaction tx(layout);
        ICHECK(tx.Load());
        ICHECK(tx.Verify().empty());
        ICHECK((tx.VerifyContent("voice", false) == std::vector<std::string>{config}));
        auto const deep = tx.VerifyContent("voice", true);
        ICHECK(deep.size() == 2);
    }
    ICHECK(voice::ReadState(layout).damaged.size() == 1);
    Outcome const checked = voice::Check(layout, true);
    ICHECK(!checked.ok && checked.errors.size() == 2);
    Write(layout.Full(voice::Dll(layout)), "tampered");
    {
        Transaction tx(layout);
        ICHECK(tx.Load() && (tx.Verify() == std::vector<std::string>{voice::Dll(layout)}));  // the mod's own file: Repair's
    }
    // Remove: the downloads go (the player's own model back), MEVR-Voice.dll and ASI\voice stay, the folders we made go.
    {
        Transaction tx(layout);
        ICHECK(tx.Load());
        tx.Data().packs.push_back({voice::kContent, voice::kName, "download", "2026-11-05T12:00:00"});
        ICHECK(tx.Save());
    }
    ICHECK(voice::ReadState(layout).recorded);
    Outcome const removed = voice::Remove(layout);
    ICHECK(removed.ok);
    ICHECK(!fs::exists(layout.Full(tiny)) && !fs::exists(layout.Full(voice::Target(layout, voice::kModelsDir))));
    ICHECK(Read(layout.Full(gguf)) == "a model the player put there");
    ICHECK(fs::exists(layout.Full(voice::Dll(layout))) && fs::is_directory(layout.Full(voice::Dir(layout))));
    st = voice::ReadState(layout);
    ICHECK(st.parts.empty() && !st.recorded && st.dll);
    {
        Transaction tx(layout);
        ICHECK(tx.Load() && tx.Data().Find(voice::Dll(layout)) != nullptr && tx.Data().Find(tiny) == nullptr && tx.Data().Find(gguf) == nullptr);
        // Placed again, then the whole uninstall takes the downloads, the DLL and the folders.
        Write(downloads / L"encoder.ort", "encoder bytes");
        ICHECK(tx.PlaceIn(downloads / L"encoder.ort", tiny, Sha256("encoder bytes"), voice::ContentTag("models-tiny")));
        ICHECK(tx.Uninstall(false));
    }
    ICHECK(!fs::exists(layout.Full(tiny)) && !fs::exists(layout.Full(voice::Dll(layout))) && !fs::exists(layout.Full(voice::Target(layout, voice::kModelsDir))));
    ICHECK(Read(layout.Full(gguf)) == "a model the player put there");  // never ours: it and its folders stay

    // Install's refusals before any download: no MEVR-Voice.dll and no payload to take it from.
    Outcome const noDll = voice::Install(layout, std::nullopt, bare, voice::ModelSource{}, {}, nullptr);
    ICHECK(!noDll.ok && !noDll.errors.empty() && noDll.errors[0].find("MEVR-Voice.dll") != std::string::npos);
    Outcome const noGame = voice::Install(Layout{base / L"nowhere"}, std::nullopt, bare, voice::ModelSource{}, {}, nullptr);
    ICHECK(!noGame.ok);
    ICHECK(!voice::Remove(Layout{base / L"nowhere"}).ok);

    // The release's MEVR-Voice.dll goes in with the mod, comes back with Repair, goes with Uninstall.
    fs::path const payloadDir = base / L"payload";
    Write(payloadDir / L"LE1MEVR.asi", "new ASI");
    Write(payloadDir / L"bink2w64.dll", "our loader");
    Write(payloadDir / L"fonts" / L"A.ttf", "font");
    Write(payloadDir / L"menu" / L"main.rml", "<rml/>");
    Write(payloadDir / L"voice" / L"MEVR-Voice.dll", "release recognizer interface");
    Payload const payload{payloadDir};
    ICHECK(payload.Valid() && payload.HasVoice());
    fs::remove_all(root, ec);
    Write(layout.Win64() / L"MassEffect1.exe", "exe");
    Write(layout.Win64() / L"bink2w64.dll", "a proxy");
    Write(layout.Win64() / L"bink2w64_original.dll", "RAD original");
    InstallOptions options;
    options.ignoreVersion = true;
    options.gameSettings = false;
    Outcome const in = Install(layout, payload, options);
    ICHECK(in.ok);
    ICHECK(Read(layout.Full(voice::Dll(layout))) == "release recognizer interface");
    fs::remove(layout.Full(voice::Dll(layout)), ec);
    ICHECK((ReadStatus(root, "Folder").needsRepair == std::vector<std::string>{voice::Dll(layout)}));
    ICHECK(Ok(Repair(layout, payload)) && Read(layout.Full(voice::Dll(layout))) == "release recognizer interface");
    ICHECK(Ok(Uninstall(layout, false, {})) && !fs::exists(layout.Full(voice::Dir(layout))));
    fs::remove_all(base, ec);
}

// A file another process holds for a moment, as antivirus does right after a write (the installer's record failed 3 installs
// in about 80 that way, error 5, 2026-11-06): the write over it waits and goes through once it's let go. A read-only one fails
// at once, with no wait.
// OpenAL Soft (research/69 "Real 3D audio"): payload\audio goes to ASI\audio only (no game file replaced), Repair puts a
// deleted file back, an install from before it gets it, Uninstall takes it and its folder out. A payload without it
// installs as before.
void TestAudio() {
    using namespace mevr::install;
    fs::path const base = mevr::tests::TempRoot() / L"mevr-install-audio";
    fs::path const root = base / L"Mass Effect Legendary Edition";
    std::error_code ec;
    fs::remove_all(base, ec);
    Layout const layout{root};
    fs::path const without = base / L"payload-old";
    fs::path const with = base / L"payload";
    for (fs::path const& dir : {without, with}) {
        Write(dir / L"LE1MEVR.asi", "ASI");
        Write(dir / L"bink2w64.dll", "our loader");
        Write(dir / L"fonts" / L"A.ttf", "font");
        Write(dir / L"menu" / L"main.rml", "<rml/>");
    }
    Write(with / L"audio" / L"soft_oal.dll", "OpenAL Soft");
    Write(with / L"audio" / L"COPYING", "LGPL");
    Write(layout.Win64() / L"MassEffect1.exe", "exe");
    Write(layout.Win64() / L"bink2w64.dll", "a proxy");  // as the other tests: another proxy in front of RAD's
    Write(layout.Win64() / L"bink2w64_original.dll", "RAD original");
    Write(layout.Win64() / L"OpenAL32.dll", "Creative's router");
    ICHECK(!Payload{without}.HasAudio() && Payload{with}.HasAudio());
    InstallOptions options;
    options.ignoreVersion = true;
    options.choices.target = settings::TargetFor("performance", 0, 0);
    fs::path const dll = layout.Asi() / L"audio" / L"soft_oal.dll";
    // An install from before OpenAL Soft: no audio folder; the repair with this release's payload adds it.
    ICHECK(Ok(Install(layout, Payload{without}, options)));
    ICHECK(!fs::exists(layout.Asi() / L"audio"));
    ICHECK(Ok(Repair(layout, Payload{with})));
    ICHECK(Read(dll) == "OpenAL Soft" && Read(layout.Asi() / L"audio" / L"COPYING") == "LGPL");
    // Deleted by hand: Repair brings it back. The game's own OpenAL is never touched.
    fs::remove(dll, ec);
    ICHECK(Ok(Repair(layout, Payload{with})));
    ICHECK(Read(dll) == "OpenAL Soft");
    ICHECK(Read(layout.Win64() / L"OpenAL32.dll") == "Creative's router");
    ICHECK(Ok(Uninstall(layout, false, {})));
    ICHECK(!fs::exists(layout.Asi() / L"audio"));
    ICHECK(Read(layout.Win64() / L"OpenAL32.dll") == "Creative's router");
    // A fresh install with it, then out again.
    ICHECK(Ok(Install(layout, Payload{with}, options)));
    ICHECK(Read(dll) == "OpenAL Soft");
    ICHECK(Ok(Uninstall(layout, false, {})));
    ICHECK(!fs::exists(layout.Asi() / L"audio") && Read(layout.Win64() / L"OpenAL32.dll") == "Creative's router");
    fs::remove_all(base, ec);
}

void TestBusyFile() {
    fs::path const dir = mevr::tests::TempRoot() / L"mevr-busy-file";
    std::error_code ec;
    fs::remove_all(dir, ec);
    fs::path const file = dir / L"MEVR-install.json";
    Write(file, "old");
    // Opened without delete sharing, as the scanner holds it: Windows refuses a replace at once.
    HANDLE const held = CreateFileW(file.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    ICHECK(held != INVALID_HANDLE_VALUE);
    fs::path const other = dir / L"other.json";
    Write(other, "other");
    BOOL const moved = MoveFileExW(other.c_str(), file.c_str(), MOVEFILE_REPLACE_EXISTING);
    DWORD const refused = GetLastError();
    ICHECK(!moved && (refused == ERROR_ACCESS_DENIED || refused == ERROR_SHARING_VIOLATION));
    // Let go after 100 ms: the write waits for it.
    auto const t0 = std::chrono::steady_clock::now();
    std::thread release([held] {
        Sleep(100);
        CloseHandle(held);
    });
    bool const wrote = mevr::install::WriteFileAtomic(file, "new");
    double const ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    release.join();
    // At most the retries' waits (1.27 s in all) with a margin: on a machine busy with a parallel build and another session's
    // game the waits overshoot (1431 ms on 2026-11-29 failed a bound of 1300 ms).
    ICHECK(wrote && Read(file) == "new" && ms >= 90.0 && ms < 5000.0);
    std::printf("install: a write over a file held 100 ms went through after %.0f ms (refused at once with error %lu)\n", ms,
        refused);
    // Read-only: refused at once (no retries), with the error for the message.
    SetFileAttributesW(file.c_str(), FILE_ATTRIBUTE_READONLY);
    auto const t1 = std::chrono::steady_clock::now();
    bool const readOnlyWrote = mevr::install::WriteFileAtomic(file, "newer");
    DWORD const readOnlyError = GetLastError();
    double const readOnlyMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t1).count();
    ICHECK(!readOnlyWrote && readOnlyError == ERROR_ACCESS_DENIED && readOnlyMs < 100.0 && Read(file) == "new");
    ICHECK(!fs::exists(fs::path(file) += L".mevr-writing"));
    SetFileAttributesW(file.c_str(), FILE_ATTRIBUTE_NORMAL);
    fs::remove_all(dir, ec);
}

// Every file under `dir` with its bytes, for "byte for byte what it was".
std::vector<std::pair<std::string, std::string>> Tree(fs::path const& dir) {
    std::vector<std::pair<std::string, std::string>> files;
    std::error_code ec;
    for (auto const& entry : fs::recursive_directory_iterator(dir, ec)) {
        if (entry.is_regular_file(ec)) {
            files.emplace_back(entry.path().lexically_relative(dir).generic_string(), Read(entry.path()));
        }
    }
    std::sort(files.begin(), files.end());
    return files;
}

// The three games (docs/trilogy-plan.md T52): one description per game, the same steps by the same code.
void TestGames() {
    using namespace mevr::install;
    namespace l = mevr::install::launch;

    // ---- The descriptions. Mass Effect 1's paths are the constants every caller has used so far.
    GamePaths const& p1 = PathsFor(GameId::LE1);
    ICHECK(p1.win64 == paths::kWin64 && p1.asi == paths::kAsi && p1.bink == paths::kBink && p1.binkOriginal == paths::kBinkOriginal);
    ICHECK(p1.modAsi == paths::kModAsi && p1.modIni == paths::kModIni && p1.rendererIni == paths::kHalcyonIni && p1.setupExe == paths::kSetupExe);
    ICHECK(p1.gamerSettings == paths::kGamerSettings && p1.engineIni == paths::kEngineIni && p1.steamAppId == paths::kSteamAppId && p1.exe == paths::kExe);
    ICHECK((RuntimeFiles() == std::vector<std::string>{paths::kModIni, "Game/ME1/Binaries/Win64/Logs/LE1MEVR.log",
        "Game/ME1/Binaries/Win64/Logs/LE1MEVR.prev.log", "Game/ME1/Binaries/Win64/Logs/MEVRLoader.log", paths::kLauncherLoaderLog}));
    GamePaths const& p2 = PathsFor(GameId::LE2);
    ICHECK(p2.modAsi == "Game/ME2/Binaries/Win64/ASI/LE2MEVR.asi" && p2.modIni == "Game/ME2/Binaries/Win64/ASI/LE2MEVR.ini");
    ICHECK(p2.rendererIni == "Game/ME2/Binaries/Win64/MELE2VR.ini");  // next to the exe, not in the ASI folder
    ICHECK(p2.gamerSettings == "Game/ME2/BioGame/Config/GamerSettings.ini" && p2.exe == "Game/ME2/Binaries/Win64/MassEffect2.exe");
    GamePaths const& p3 = PathsFor(GameId::LE3);
    ICHECK(p3.rendererIni == "Game/ME3/Binaries/Win64/MELE3VR.ini" && p3.modLog == "Game/ME3/Binaries/Win64/Logs/LE3MEVR.log");
    ICHECK(RuntimeFiles(GameId::LE3).front() == "Game/ME3/Binaries/Win64/ASI/LE3MEVR.ini" && RuntimeFiles(GameId::LE3).back() == paths::kLauncherLoaderLog);
    ICHECK(Spec(GameId::LE1).number == 1 && Spec(GameId::LE2).number == 2 && Spec(GameId::LE3).number == 3);
    ICHECK(std::string(Spec(GameId::LE2).key) == "LE2" && std::string(Spec(GameId::LE3).exe) == "MassEffect3.exe");
    ICHECK(Spec(GameId::LE1).cockpit && Spec(GameId::LE1).voice && Spec(GameId::LE1).audio && Spec(GameId::LE1).packs && Spec(GameId::LE1).stereoTarget);
    ICHECK(!Spec(GameId::LE2).cockpit && !Spec(GameId::LE3).audio && !Spec(GameId::LE3).packs && !Spec(GameId::LE2).stereoTarget);
    ICHECK(Spec(GameId::LE2).voice && Spec(GameId::LE3).voice);  // every game's host loads ASI\voice (plugin/Voice)
    ICHECK(ParseGame("LE2") == GameId::LE2 && ParseGame("le3") == GameId::LE3 && ParseGame("ME1") == GameId::LE1 && ParseGame(" 2 ") == GameId::LE2);
    ICHECK(ParseGame("Mass Effect 3") == GameId::LE3 && !ParseGame("LE4") && !ParseGame("") && !ParseGame("ME"));
    ICHECK((ParseGameList("LE3, le1") == std::array<bool, 3>{true, false, true}) && (ParseGameList("nothing") == std::array<bool, 3>{}));
    // The one switch: MEVR-Setup.ini's [Setup] games. Missing: Mass Effect 1 only, as every release so far.
    ICHECK((OfferedGames("") == std::array<bool, 3>{true, false, false}));
    ICHECK((OfferedGames("[Update]\r\nrepo = https://github.com/dnehring/MEVR\r\n") == std::array<bool, 3>{true, false, false}));
    ICHECK((OfferedGames("[Setup]\r\ngames = LE1, LE2\r\n") == std::array<bool, 3>{true, true, false}));
    ICHECK((OfferedGames("[Setup]\r\ngames = LE2;LE3\r\n") == std::array<bool, 3>{true, true, true}));  // Mass Effect 1 always
    ICHECK((OfferedGames("[Setup]\r\ngames = \r\n") == std::array<bool, 3>{true, false, false}));

    // ---- Starting a game: the arguments per game, Steam's -game <n>.
    l::LauncherConfig config;
    ICHECK(l::GameArguments(1, config) == l::Le1Arguments(config) && l::GameLanguage(1, config) == l::Le1Language(config));
    ICHECK(l::GameArguments(2, config) == L"-NoHomeDir -SeekFreeLoadingPCConsole -locale {locale} -Subtitles 20 -OVERRIDELANGUAGE=INT");
    ICHECK(l::GameArguments(3, config) == L"-NoHomeDir -SeekFreeLoadingPCConsole -locale {locale} -Subtitles 20 -language=INT");
    config.language = "de_DE";
    config.subtitleSize = 26;
    ICHECK(l::GameLanguage(1, config) == "DE" && l::GameLanguage(2, config) == "DEU" && l::GameLanguage(3, config) == "DEU");
    config.englishVoices = true;
    ICHECK(l::GameLanguage(1, config) == "GE" && l::GameLanguage(2, config) == "DEE" && l::GameLanguage(3, config) == "DEE");
    ICHECK(l::GameArguments(3, config) == L"-NoHomeDir -SeekFreeLoadingPCConsole -locale {locale} -Subtitles 26 -language=DEE");
    config.language = "pl_PL";
    ICHECK(l::GameLanguage(1, config) == "PL" && l::GameLanguage(2, config) == "POE" && l::GameLanguage(3, config) == "POL");
    config.language = "xx_XX";
    ICHECK(l::GameLanguage(2, config) == "INT" && l::GameLanguage(3, config) == "INT");
    ICHECK(l::SteamBootArgs(1) == l::kSteamBootLe1Args && l::SteamBootArgs(2) == L"-applaunch 1328670 -game 2 -autoterminate");
    ICHECK(l::SteamBootArgs(3) == L"-applaunch 1328670 -game 3 -autoterminate" && l::SteamBootArgs(7) == l::kSteamBootLe1Args);
    ICHECK(std::wstring(l::GameExeName(2)) == L"MassEffect2.exe" && std::wstring(l::GameFolderName(3)) == L"ME3" && std::wstring(l::GameExeName(0)) == L"MassEffect1.exe");
    for (GameId const game : {GameId::LE1, GameId::LE2, GameId::LE3}) {
        for (bool const boots : {true, false}) {
            std::wstring arguments;
            l::SteamLaunchHooks hooks;
            hooks.launch = [&](l::SteamLaunchMethod, std::wstring const&, std::wstring const& args, fs::path const&) -> unsigned long {
                arguments = args;
                return ERROR_SUCCESS;
            };
            l::Result const r = l::RequestSteamLaunch(L"C:\\Steam\\steam.exe", boots, hooks, game);
            ICHECK(r.started && arguments == (boots ? l::SteamBootArgs(Spec(game).number) : std::wstring(L"-applaunch 1328670")));
            ICHECK(r.message.find(Spec(game).name) != std::string::npos);
            if (game == GameId::LE1) {  // Mass Effect 1's own function says the same
                ICHECK(l::RequestSteamLaunch(L"C:\\Steam\\steam.exe", boots, hooks).message == r.message);
            }
            // Only the registered URL: the game's number is in it.
            std::wstring url;
            hooks.launch = [&](l::SteamLaunchMethod, std::wstring const& target, std::wstring const&, fs::path const&) -> unsigned long {
                url = target;
                return ERROR_SUCCESS;
            };
            ICHECK(l::RequestSteamLaunch({}, boots, hooks, game).started);
            ICHECK(url == (boots ? L"steam://run/1328670//-game " + std::to_wstring(Spec(game).number) + L" -autoterminate/" : std::wstring(L"steam://run/1328670")));
        }
    }
    namespace fst = mevr::install::launch::first_start;
    ICHECK(fst::PhaseText(fst::Phase::Starting, GameId::LE1) == fst::PhaseText(fst::Phase::Starting));
    ICHECK(fst::PhaseText(fst::Phase::WaitingForQuit, GameId::LE2).find("Mass Effect 2 made its settings file") == 0);
    ICHECK(fst::PhaseText(fst::Phase::Closed, GameId::LE3).find("Mass Effect 1") == std::string::npos);

    // ---- The VR game settings per game (tools/vr-game-settings.ps1 -Game).
    std::string const gamer = "[SystemSettings]\r\nFullscreen=True\r\nResX=2560\r\nResY=1440\r\nUseVSync=True\r\nDynamicShadows=True\r\n\r\n[HDR]\r\nDesiredRange=DynamicRange_HDR\r\n";
    settings::Choices choices;
    choices.target = settings::TargetFor("performance", 0, 0);  // ignored by a sequel: its renderer sizes the target
    std::vector<ini::Edit> edits1;
    std::vector<ini::Edit> edits1b;
    ICHECK(settings::ApplyGamerSettings(gamer, choices, &edits1, GameId::LE1) == settings::ApplyGamerSettings(gamer, choices, &edits1b) && edits1 == edits1b);
    std::vector<ini::Edit> edits2;
    std::string const le2 = settings::ApplyGamerSettings(gamer, choices, &edits2, GameId::LE2);
    ICHECK(ini::Get(le2, "SystemSettings", "ResX") == std::optional<std::string>("2560") && ini::Get(le2, "SystemSettings", "ResY") == std::optional<std::string>("1440"));
    ICHECK(ini::Get(le2, "SystemSettings", "BorderlessWindow") == std::optional<std::string>("True") && ini::Get(le2, "SystemSettings", "Fullscreen") == std::optional<std::string>("False"));
    ICHECK(ini::Get(le2, "SystemSettings", "UseVSync") == std::optional<std::string>("False") && ini::Get(le2, "SystemSettings", "MaxAnisotropy") == std::optional<std::string>("16"));
    // The game's own dynamic shadows on a sequel (the owner, 2026-11-17: the mod turns them on there; ME1's cost lever only).
    ICHECK(ini::Get(le2, "SystemSettings", "DynamicShadows") == std::optional<std::string>("True"));
    ICHECK(ini::Get(le2, "SystemSettings", "FoliageDrawRadiusMultiplier") == std::optional<std::string>("0.5"));
    ICHECK(ini::Get(le2, "HDR", "DesiredRange") == std::optional<std::string>("DynamicRange_SDR"));
    ICHECK(ini::Revert(le2, edits2) == gamer);  // every change on record
    std::vector<ini::Edit> edits3;
    std::string const le3 = settings::ApplyGamerSettings(gamer, choices, &edits3, GameId::LE3);
    ICHECK(ini::Get(le3, "SystemSettings", "DynamicShadows") == std::optional<std::string>("True") && !ini::Get(le3, "SystemSettings", "FoliageDrawRadiusMultiplier"));
    ICHECK(ini::Get(le3, "SystemSettings", "BorderlessWindow") == std::optional<std::string>("True") && ini::Revert(le3, edits3) == gamer);
    // What a sequel's renderer writes later (its RenderW x RenderH into ResX/ResY, DepthOfField) goes back too.
    std::string const renderer = "; a comment\r\n[VR]\r\nMode=4\r\nRenderW=4096\r\nRenderH=2304\r\nDisableDof=0\r\n";
    std::string written = ini::Set(ini::Set(le2, "SystemSettings", "ResX", "4096"), "SystemSettings", "ResY", "2304");
    written = ini::Set(written, "SystemSettings", "DepthOfField", "False");
    ICHECK(ini::Revert(written, edits2, settings::ModWrites(renderer, GameId::LE2)) == gamer);
    // A resolution the player set by hand (not the renderer's) stays theirs.
    std::string const byHand = ini::Set(le2, "SystemSettings", "ResX", "3000");
    ICHECK(ini::Get(ini::Revert(byHand, edits2, settings::ModWrites(renderer, GameId::LE2)), "SystemSettings", "ResX") == std::optional<std::string>("3000"));
    // RenderW 0: the renderer leaves GamerSettings.ini alone, so a 0 there is never "the mod's".
    ini::Ours const none = settings::ModWrites("[VR]\r\nRenderW=0\r\nRenderH=0\r\n", GameId::LE3);
    ICHECK(!none(ini::Edit{"SystemSettings", "ResX", std::string("2560"), "2560"}, "0") && none(ini::Edit{"SystemSettings", "DepthOfField", std::nullopt, ""}, "False"));
    // No RenderW/RenderH: the renderer's code default, ME3's 3072x2216 (docs/trilogy-plan.md question 17); ME2's leaves the
    // game alone. The ResX/ResY it wrote are the mod's; a size by hand stays the player's.
    ICHECK(Spec(GameId::LE3).rendererDefaultW == 3072 && Spec(GameId::LE3).rendererDefaultH == 2216 &&
           Spec(GameId::LE2).rendererDefaultW == 0 && Spec(GameId::LE1).rendererDefaultW == 0);
    ini::Ours const me3Default = settings::ModWrites("[VR]\r\nMode=4\r\n", GameId::LE3);
    ICHECK(me3Default(ini::Edit{"SystemSettings", "ResX", std::string("2560"), "2560"}, "3072") &&
           me3Default(ini::Edit{"SystemSettings", "ResY", std::string("1440"), "1440"}, "2216") &&
           !me3Default(ini::Edit{"SystemSettings", "ResX", std::string("2560"), "2560"}, "3000"));
    ini::Ours const me2Default = settings::ModWrites("[VR]\r\nMode=4\r\n", GameId::LE2);
    ICHECK(!me2Default(ini::Edit{"SystemSettings", "ResX", std::string("2560"), "2560"}, "3072"));

    // ---- Upstream's own release: told by the string its installer looks for.
    ICHECK(detect::HasUpstreamMarker("xx MELEVR yy", "MELEVR") == detect::HasMelevrMarker("xx MELEVR yy") && detect::HasUpstreamMarker("..ME2VR..", "ME2VR"));
    ICHECK(!detect::HasUpstreamMarker("..MELEVR..", "ME2VR") && !detect::HasUpstreamMarker("anything", ""));
    static constexpr char kWideMarker[] = {'M', 0, 'E', 0, '2', 0, 'V', 0, 'R', 0};  // as a version resource spells it
    ICHECK(detect::HasUpstreamMarker(std::string_view(kWideMarker, sizeof kWideMarker), "ME2VR"));

    // ---- A fake Legendary Edition with the three games; Mass Effect 2 and 3 installed, repaired, uninstalled.
    fs::path const base = fs::path(mevr::tests::TempRoot()) / L"mevr-install-games";
    fs::path const root = base / L"Mass Effect Legendary Edition";
    std::error_code ec;
    fs::remove_all(base, ec);
    fs::path const payloadDir = base / L"payload";
    Write(payloadDir / L"LE1MEVR.asi", "ASI 1");
    Write(payloadDir / L"LE2MEVR.asi", "ASI 2");
    Write(payloadDir / L"LE3MEVR.asi", "ASI 3");
    Write(payloadDir / L"MELE2VR.ini", renderer);  // ME2's release settings; ME3's release has none
    Write(payloadDir / L"bink2w64.dll", "our loader");
    Write(payloadDir / L"fonts" / L"A.ttf", "font");
    Write(payloadDir / L"menu" / L"main.rml", "<rml/>");
    Write(payloadDir / L"cockpit" / L"BIOG_MEVR_Cockpit.pcc", std::string(100, 'p'));
    Write(payloadDir / L"cockpit" / L"cockpit.txt", "seat\r\n");
    Write(payloadDir / L"audio" / L"soft_oal.dll", "openal");
    Write(payloadDir / L"voice" / L"MEVR-Voice.dll", "voice");
    Payload const payload{payloadDir};
    ICHECK(payload.Valid() && payload.Has(GameId::LE1) && payload.Has(GameId::LE2) && payload.Has(GameId::LE3));
    ICHECK(payload.Asi(GameId::LE1) == payload.Asi() && payload.Asi(GameId::LE3).filename() == L"LE3MEVR.asi");
    {
        // A release without the sequels (every one so far) has only Mass Effect 1's.
        fs::path const only1 = base / L"payload-le1";
        Write(only1 / L"LE1MEVR.asi", "ASI 1");
        Write(only1 / L"bink2w64.dll", "our loader");
        Write(only1 / L"fonts" / L"A.ttf", "font");
        Write(only1 / L"menu" / L"main.rml", "<rml/>");
        ICHECK(Payload{only1}.Valid() && !Payload{only1}.Has(GameId::LE2) && FindPayload(only1).has_value());
    }
    for (GameId const game : kAllGames) {
        Layout const layout{root, game};
        Write(layout.Win64() / detect::Wide(Spec(game).exe), "exe");
        Write(layout.Win64() / L"bink2w64.dll", "a proxy");  // no version resource: "another proxy" in front of...
        Write(layout.Win64() / L"bink2w64_original.dll", "RAD original");
        Write(layout.Full(layout.Paths().gamerSettings), gamer);
    }
    ICHECK(detect::IsGameRoot(root) && detect::IsEditionRoot(root) && detect::HasGame(root, GameId::LE3) && !detect::HasGame(base, GameId::LE2));
    ICHECK(detect::RootFromPicked(root / L"Game" / L"ME2" / L"Binaries" / L"Win64") == std::optional<fs::path>(root));
    ICHECK(detect::GameFromPicked(root / L"Game" / L"ME2" / L"Binaries" / L"Win64", root) == GameId::LE2);
    ICHECK(detect::GameFromPicked(root / L"Game" / L"ME3", root) == GameId::LE3 && !detect::GameFromPicked(root, root) && !detect::GameFromPicked(root / L"Game", root));
    {
        // A folder with only Mass Effect 2 in it is still a game root (for that game).
        fs::path const only2 = base / L"only2";
        Write(only2 / L"Game" / L"ME2" / L"Binaries" / L"Win64" / L"MassEffect2.exe", "exe");
        ICHECK(!detect::IsGameRoot(only2) && detect::IsEditionRoot(only2) && ReadStatus(only2, "Folder", GameId::LE2).gameFound && !ReadStatus(only2, "Folder").gameFound);
    }
    auto const untouched = Tree(root);
    InstallOptions options;
    options.ignoreVersion = true;
    options.choices = choices;
    options.source = "Steam";
    ICHECK(InstalledGames(root).empty());
    for (GameId const game : {GameId::LE2, GameId::LE3}) {
        GameSpec const& spec = Spec(game);
        Layout const layout{root, game};
        GamePaths const& p = layout.Paths();
        Status s = ReadStatus(root, "Folder", game);
        ICHECK(s.game == game && s.gameFound && !s.installed && s.hasGamerSettings && s.bink == detect::BinkState::OtherProxy);
        ICHECK(Ok(Install(layout, payload, options)));
        s = ReadStatus(root, "Folder", game);
        ICHECK(s.installed && s.gameSettings && !s.pendingSettings && !s.eyeSizeAtFirstStart && s.needsRepair.empty() && s.loader == "other");
        ICHECK(Read(layout.Full(p.modAsi)) == std::string("ASI ") + std::to_string(spec.number));
        ICHECK(fs::exists(layout.Asi() / L"fonts" / L"A.ttf") && fs::exists(layout.Asi() / L"menu" / L"main.rml"));
        // Mass Effect 1's extras stay Mass Effect 1's; the voice orders' DLL is every game's, in its own ASI\voice.
        ICHECK(!fs::exists(layout.Asi() / L"cockpit") && !fs::exists(layout.Asi() / L"audio"));
        ICHECK(voice::Dll(layout) == p.asi + "/voice/MEVR-Voice.dll" && Read(layout.Full(voice::Dll(layout))) == "voice");
        ICHECK(voice::ReadState(layout).dll && voice::ReadState(layout).parts.empty());
        ICHECK(!fs::exists(Layout{root}.Asi()) && !fs::exists(root / L"Game" / L"ME1" / L"BioGame" / L"CookedPCConsole"));
        ICHECK(Read(layout.Full(p.steamAppId)) == "1328670");
        Transaction tx(layout);
        ICHECK(tx.Load() && tx.Exists() && tx.Data().game == spec.key);
        ICHECK(tx.Data().Find(p.modIni) != nullptr && tx.Data().Find(p.modLog) != nullptr && tx.Data().Find(p.modIni)->userData);
        std::string const g = Read(layout.Full(p.gamerSettings));
        ICHECK(settings::Read(g).borderless && !settings::Read(g).vsync && !settings::Read(g).hdr && settings::Read(g).resX == 2560);
        if (game == GameId::LE2) {
            ICHECK(Read(layout.Full(p.rendererIni)) == renderer && tx.Data().Find(p.rendererIni) != nullptr && tx.Data().Find(p.rendererIni)->userData);
        } else {
            // No release settings for ME3: nothing made up; the file its renderer will write is on record as the player's.
            ICHECK(!fs::exists(layout.Full(p.rendererIni)) && tx.Data().Find(p.rendererIni) != nullptr && tx.Data().Find(p.rendererIni)->userData);
        }
        // A file goes missing: Repair puts it back; the player's renderer settings are never put back from the release.
        fs::remove(layout.Full(p.modAsi), ec);
        if (game == GameId::LE2) {
            Write(layout.Full(p.rendererIni), renderer + "HalfEyeUU=2.9\r\n");
        }
        ICHECK(!ReadStatus(root, "Folder", game).needsRepair.empty());
        ICHECK(Ok(Repair(layout, payload)) && ReadStatus(root, "Folder", game).needsRepair.empty());
        ICHECK(Read(layout.Full(p.modAsi)) == std::string("ASI ") + std::to_string(spec.number));
        if (game == GameId::LE2) {
            ICHECK(Read(layout.Full(p.rendererIni)) == renderer + "HalfEyeUU=2.9\r\n");
        }
        // The settings back and on again.
        ICHECK(Ok(RestoreSettings(layout)) && Read(layout.Full(p.gamerSettings)) == gamer && !ReadStatus(root, "Folder", game).gameSettings);
        ICHECK(Ok(ApplySettings(layout, choices)) && ReadStatus(root, "Folder", game).gameSettings);
        // The texture packs are Mass Effect 1's: refused for a sequel, nothing written. The voice orders' Remove works on the
        // sequel's own ASI\voice (nothing downloaded yet: the DLL stays, it's the mod's).
        ICHECK(!InstallPack(layout, "alot", payloadDir / L"LE1MEVR.asi", {}, nullptr).ok);
        ICHECK(voice::Remove(layout).ok && fs::exists(layout.Full(voice::Dll(layout))));
        // The DLL goes missing: Repair puts it back from the release.
        fs::remove(layout.Full(voice::Dll(layout)), ec);
        ICHECK((ReadStatus(root, "Folder", game).needsRepair == std::vector<std::string>{voice::Dll(layout)}));
        ICHECK(Ok(Repair(layout, payload)) && Read(layout.Full(voice::Dll(layout))) == "voice");
    }
    ICHECK((InstalledGames(root) == std::vector<GameId>{GameId::LE2, GameId::LE3}) && (InstalledGames(root, GameId::LE2) == std::vector<GameId>{GameId::LE3}));
    ICHECK(!ReadStatus(root, "Folder").installed && !ReadStatus(root, "Folder").hasRecord);  // Mass Effect 1: nothing

    // The problem report for Mass Effect 2: its own log and settings, named so in REPORT.md.
    {
        Layout const layout{root, GameId::LE2};
        Write(layout.Win64() / L"Logs" / L"LE2MEVR.log", "[01:00:00.000] [info] MEVR 0.1.0 (monolithic, commit abc1234) attaching to LE2\r\n"
                                                         "[01:00:01.000] [error] something failed\r\n");
        Write(Layout{root}.Win64() / L"Logs" / L"LE1MEVR.log", "[01:00:00.000] [error] Mass Effect 1's, not this report's\r\n");
        report::Options ro;
        ro.game = GameId::LE2;
        ro.gameRoot = root;
        ro.localData = base / L"local";
        ro.halcyonLog = base / L"local" / L"MELE2VR_Log.txt";
        ro.store = "Steam";
        Write(ro.halcyonLog, "2026-11-16 01:00:00.000 | [XR] session started\r\n2026-11-16 01:00:01.000 | [D3D] present failed\r\n");
        // The calibration the three games share (research/25 section 17): in the zip, redacted as the rest.
        Write(base / L"local" / L"calibration.ini", "[Calibration.touch__quest]\r\nlabel=Touch\r\nnote=C:\\Users\\someone\\x\r\n"
                                                    "time=2026-11-18 10:00\r\n");
        report::Bundle const bundle = report::Collect(ro, report::Redactor({"someone"}, {}, {}));
        auto const has = [&](char const* name) {
            return std::any_of(bundle.files.begin(), bundle.files.end(), [&](report::File const& f) { return f.name == name; });
        };
        ICHECK(bundle.game == GameId::LE2 && has("logs/LE2MEVR.log") && has("logs/MELE2VR_Log.txt") && has("settings/MELE2VR.ini") &&
               has("settings/MEVR-install.json") && has("system/folders.txt") && has("settings/calibration.ini"));
        for (report::File const& f : bundle.files) {
            if (f.name == "settings/calibration.ini") {
                ICHECK(f.bytes.find("[Calibration.touch__quest]") != std::string::npos && f.bytes.find("someone") == std::string::npos);
            }
        }
        fs::remove(base / L"local" / L"calibration.ini", ec);
        ICHECK(!has("logs/LE1MEVR.log") && !has("settings/MELEVR.ini"));
        ICHECK(bundle.problems.errors == 1 && bundle.rendererProblems.errors == 1 && bundle.system.resolution.find("4096x2304") != std::string::npos);
        std::string const md = report::BuildReportMd(bundle);
        ICHECK(md.find("Game (MassEffect2.exe)") != std::string::npos && md.find("### Last session (logs/LE2MEVR.log): 1 errors") != std::string::npos);
        ICHECK(md.find("logs/MELE2VR_Log.txt") != std::string::npos && md.find("LE1MEVR") == std::string::npos && md.find("MassEffect1.exe") == std::string::npos);
        for (report::File const& f : bundle.files) {
            if (f.name == "system/folders.txt") {
                ICHECK(f.bytes.find("Game\\ME2\\Binaries\\Win64\\ASI (everything):") != std::string::npos && f.bytes.find("LE2MEVR.asi") != std::string::npos);
            }
        }
        fs::remove_all(layout.Win64() / L"Logs", ec);
        fs::remove_all(Layout{root}.Win64() / L"Logs", ec);
    }
    ICHECK(report::DiffModIni("[Comfort]\r\nturn = snap\r\n", GameId::LE3).front().file == "LE3MEVR.ini");
    ICHECK(report::DiffModIni("[Comfort]\r\nturn = snap\r\n").front().file == "LE1MEVR.ini");

    // Uninstall both: the folder is byte for byte what it was (the player's renderer value went with ME2's own file).
    for (GameId const game : {GameId::LE2, GameId::LE3}) {
        Layout const layout{root, game};
        Write(layout.Full(layout.Paths().modIni), "[Hands]\r\n");  // what the mod wrote at run time
        ICHECK(Ok(Uninstall(layout, false, {})));
        ICHECK(!fs::exists(layout.Asi()) && !ReadStatus(root, "Folder", game).hasRecord);
    }
    ICHECK(Tree(root) == untouched && InstalledGames(root).empty());

    // Halcyon's own settings file next to the exe before us (its release, or the player's): never written, recorded or deleted.
    {
        Layout const layout{root, GameId::LE2};
        std::string const theirs = "[VR]\r\nMode=4\r\nInstallerRun=1\r\n";
        Write(layout.Full(layout.Paths().rendererIni), theirs);
        auto const withTheirs = Tree(root);
        ICHECK(Ok(Install(layout, payload, options)) && Read(layout.Full(layout.Paths().rendererIni)) == theirs);
        Transaction tx(layout);
        ICHECK(tx.Load() && tx.Data().Find(layout.Paths().rendererIni) == nullptr);
        ICHECK(Ok(Repair(layout, payload)) && Read(layout.Full(layout.Paths().rendererIni)) == theirs);
        ICHECK(Ok(Uninstall(layout, false, {})) && Tree(root) == withTheirs);
        fs::remove(layout.Full(layout.Paths().rendererIni), ec);
    }

    // A sequel never started: no GamerSettings.ini. The choices wait (nothing of the stereo target: its renderer's own).
    {
        Layout const layout{root, GameId::LE3};
        fs::remove(layout.Full(layout.Paths().gamerSettings), ec);
        options.choices.eyeSizeAtFirstStart = true;  // Mass Effect 1's "auto": means nothing for a sequel
        Outcome const in = Install(layout, payload, options);
        ICHECK(in.ok && std::any_of(in.log.begin(), in.log.end(), [](std::string const& line) { return line.find("Mass Effect 3 hasn't been started") != std::string::npos; }));
        Status s = ReadStatus(root, "Folder", GameId::LE3);
        ICHECK(s.installed && !s.gameSettings && s.pendingSettings.has_value() && !s.eyeSizeAtFirstStart && !s.hasGamerSettings);
        // Nothing of Mass Effect 1's stereo target waits for a sequel: its renderer sizes the picture.
        ICHECK(s.pendingSettings && s.pendingSettings->width == 0 && s.pendingSettings->height == 0 && !s.pendingSettings->eyeSizeAtFirstStart &&
               s.pendingSettings->vsyncOff);
        Outcome const early = Repair(layout, payload);
        ICHECK(early.ok && std::any_of(early.log.begin(), early.log.end(), [](std::string const& line) { return line.find("start Mass Effect 3 once") != std::string::npos; }));
        Write(layout.Full(layout.Paths().gamerSettings), gamer);
        ICHECK(Ok(Repair(layout, payload)));
        s = ReadStatus(root, "Folder", GameId::LE3);
        ICHECK(s.gameSettings && !s.pendingSettings && settings::Read(Read(layout.Full(layout.Paths().gamerSettings))).borderless);
        ICHECK(Ok(Uninstall(layout, false, {})) && Tree(root) == untouched);
    }

    // A release that doesn't carry a game's mod can't install it, and says which.
    {
        fs::path const only1 = base / L"payload-le1";
        Outcome const refused = Install(Layout{root, GameId::LE2}, Payload{only1}, options);
        ICHECK(!refused.ok && !refused.errors.empty() && refused.errors.front().find("LE2MEVR.asi") != std::string::npos && Tree(root) == untouched);
    }
}

// The moving bodies and hair (install/Bodies, research/33 section 18): the builder's result and progress lines read, its
// command line, a TOC entry taken out again, errors demoted to warnings; then the whole step on a fake Mass Effect 2 with the
// stand-in builder (tools/setup/FakeRig.cpp, mevr-fake-rig): built and recorded at install, kept by a second install, the TOC
// entries back after "verify files", a deleted package built again by Repair, a failed build that leaves the install and the
// earlier packages as they were, removal, and the uninstall putting the TOC back byte for byte.
void TestBodies() {
    using namespace mevr::install;
    namespace bodies = mevr::install::bodies;
    // ---- What the builder writes.
    std::string const good = R"({"format": "mevr-rig-bodies", "version": 1, "game": "LE2",
        "packages": [{"file": "MEVR_Bodies_LE2.pcc", "size": 14937173}, {"file": "MEVR_Miranda.pcc", "size": 408947}],
        "bodies": 80, "skipped": 21, "failed": 0, "seconds": 22})";
    auto const r = bodies::ParseResult(good, "LE2");
    ICHECK(r && r->packages.size() == 2 && r->packages[0].file == "MEVR_Bodies_LE2.pcc" && r->packages[1].size == 408947 && r->bodies == 80 &&
           r->seconds == 22);
    ICHECK(!bodies::ParseResult(good, "LE3"));  // another game's
    ICHECK(!bodies::ParseResult(R"({"format": "mevr-rig-index", "version": 1, "game": "LE2", "packages": []})", "LE2"));
    ICHECK(!bodies::ParseResult(R"({"format": "mevr-rig-bodies", "version": 2, "game": "LE2", "packages": []})", "LE2"));
    for (char const* bad : {"..\\\\MEVR_X.pcc", "sub/MEVR_X.pcc", "BIOG_HMF_ARM.pcc", "MEVR_X.u", "MEVR_..pcc", "C:MEVR_X.pcc"}) {
        std::string const text = std::string(R"({"format": "mevr-rig-bodies", "version": 1, "game": "LE1", "packages": [{"file": ")") + bad +
            R"(", "size": 5}]})";
        ICHECK(!bodies::ParseResult(text, "LE1"));
    }
    ICHECK(!bodies::ParseResult(R"({"format": "mevr-rig-bodies", "version": 1, "game": "LE1", "packages": [{"file": "MEVR_A.pcc", "size": 0}]})", "LE1"));
    ICHECK(!bodies::ParseResult(R"({"format": "mevr-rig-bodies", "version": 1, "game": "LE1",
        "packages": [{"file": "MEVR_A.pcc", "size": 1}, {"file": "mevr_a.PCC", "size": 1}]})", "LE1"));  // twice
    auto const empty = bodies::ParseResult(R"({"format": "mevr-rig-bodies", "version": 1, "game": "LE1", "packages": []})", "LE1");
    ICHECK(empty && empty->packages.empty());
    auto const p = bodies::ParseProgress("progress 42 body HMF_ARM_NKDa_MDL_MEVR");
    ICHECK(p && p->percent == 42 && p->text == "body HMF_ARM_NKDa_MDL_MEVR");
    ICHECK(bodies::ParseProgress("progress 100") && bodies::ParseProgress("progress 100")->text.empty());
    ICHECK(!bodies::ParseProgress("progress 101 x") && !bodies::ParseProgress("progress x") && !bodies::ParseProgress("  progress 5 x") &&
           !bodies::ParseProgress("progress 5x") && !bodies::ParseProgress("progressing 5 x"));
    ICHECK(bodies::CommandLine(L"C:\\a b\\mevr-rig.exe", GameId::LE2, L"D:\\Mass Effect Legendary Edition", L"C:\\Users\\x\\rig\\LE2.build", {}) ==
           L"\"C:\\a b\\mevr-rig.exe\" bodies --game LE2 --game-root \"D:\\Mass Effect Legendary Edition\" --out \"C:\\Users\\x\\rig\\LE2.build\"");
    ICHECK(bodies::CommandLine(L"r.exe", GameId::LE1, L"G", L"O", L"P\\MEVR_Bodies_LE3.pcc").ends_with(L" --ref \"P\\MEVR_Bodies_LE3.pcc\""));
    ICHECK(bodies::CookedFile(GameId::LE3, "MEVR_Miranda.pcc") == "Game/ME3/BioGame/CookedPCConsole/MEVR_Miranda.pcc");
    ICHECK(bodies::TocName("MEVR_Bodies_LE1.pcc") == "BioGame\\CookedPCConsole\\MEVR_Bodies_LE1.pcc");
    ICHECK(bodies::GameDir(GameId::LE2).filename() == L"LE2" && bodies::GameDir(GameId::LE2).parent_path().filename() == L"rig");
    // ---- The hands' collision shapes (research/104): the command line, the list's place, the file's check.
    ICHECK(bodies::ContactList(L"P\\rig", GameId::LE3) == fs::path(L"P\\rig") / L"contact" / L"contact-packages-LE3.txt");
    ICHECK(bodies::ContactCommandLine(L"C:\\a b\\mevr-rig.exe", GameId::LE3, L"D:\\Mass Effect", L"P\\rig\\contact\\l.txt", L"O\\c.bin.tmp", 4) ==
           L"\"C:\\a b\\mevr-rig.exe\" contact fit-all \"D:\\Mass Effect\\Game\\ME3\\BioGame\" --out \"O\\c.bin.tmp\" --packages \"P\\rig\\contact\\l.txt\" "
           L"--threads 4 --game LE3 --game-root \"D:\\Mass Effect\"");
    {
        fs::path const dir = fs::path(mevr::tests::TempRoot()) / L"mevr-install-contact";
        std::error_code ce;
        fs::remove_all(dir, ce);
        fs::create_directories(dir, ce);
        auto write = [&](char const* name, std::string const& magic, std::uint32_t version, std::uint32_t meshes) {
            std::ofstream out(dir / name, std::ios::binary);
            out.write(magic.data(), static_cast<std::streamsize>(magic.size()));
            std::uint64_t const stamp = 7;
            out.write(reinterpret_cast<char const*>(&version), 4);
            out.write(reinterpret_cast<char const*>(&stamp), 8);
            out.write(reinterpret_cast<char const*>(&meshes), 4);
        };
        write("good.bin", "MEVRCS01", 1, 3);
        write("empty.bin", "MEVRCS01", 1, 0);
        write("oldversion.bin", "MEVRCS01", 2, 3);
        write("wrongmagic.bin", "MEVRCS02", 1, 3);
        int meshes = 0;
        ICHECK(bodies::ContactFileValid(dir / "good.bin", &meshes) && meshes == 3);
        ICHECK(!bodies::ContactFileValid(dir / "empty.bin") && !bodies::ContactFileValid(dir / "oldversion.bin") &&
               !bodies::ContactFileValid(dir / "wrongmagic.bin") && !bodies::ContactFileValid(dir / "missing.bin"));
        {
            std::ofstream shortFile(dir / "short.bin", std::ios::binary);
            shortFile << "MEVRCS01";
        }
        ICHECK(!bodies::ContactFileValid(dir / "short.bin"));
        // The recipe needs the builder's dll and the game's list; either gone, none.
        fs::path const rig = dir / L"rig";
        fs::create_directories(rig / L"contact", ce);
        ICHECK(bodies::ContactRecipe(rig, GameId::LE1).empty());
        { std::ofstream(rig / L"mevr-rig.dll") << "builder"; }
        ICHECK(bodies::ContactRecipe(rig, GameId::LE1).empty());
        { std::ofstream(rig / L"contact" / L"contact-packages-LE1.txt") << "a.pcc\n"; }
        std::string const recipe = bodies::ContactRecipe(rig, GameId::LE1);
        ICHECK(recipe.size() == 64);
        { std::ofstream(rig / L"contact" / L"contact-packages-LE1.txt") << "a.pcc\nb.pcc\n"; }
        ICHECK(bodies::ContactRecipe(rig, GameId::LE1) != recipe);  // another list, another recipe
        // ---- The arm shells (research/106): the command line per arm, the file's check, the count per arm, the recipe.
        ICHECK(bodies::ShellCommandLine(L"C:\\a b\\mevr-rig.exe", GameId::LE2, L"D:\\Mass Effect", L"O\\shells.build", 4) ==
               L"\"C:\\a b\\mevr-rig.exe\" shell-all \"D:\\Mass Effect\\Game\\ME2\\BioGame\" --game LE2 --game-root \"D:\\Mass Effect\" --out \"O\\shells.build\" "
               L"--side both --threads 4");
        fs::path const shells = dir / L"shells";
        fs::create_directories(shells, ce);
        auto shell = [&](wchar_t const* name, std::string const& magic, std::uint32_t version) {
            std::ofstream out(shells / name, std::ios::binary);
            out.write(magic.data(), static_cast<std::streamsize>(magic.size()));
            out.write(reinterpret_cast<char const*>(&version), 4);
            std::uint32_t const vertices = 1234;
            out.write(reinterpret_cast<char const*>(&vertices), 4);
        };
        shell(L"HMM_ARM_A.shell.bin", "MEVRSH01", 4);
        shell(L"HMM_ARM_B.shell.bin", "MEVRSH01", 3);
        shell(L"HMM_ARM_A.right.shell.bin", "MEVRSH01", 4);
        shell(L"HMM_ARM_C.shell.bin", "MEVRSH01", 5);           // a version the mod doesn't read
        shell(L"HMM_ARM_D.right.shell.bin", "MEVRCS01", 1);     // not a shell
        shell(L"HMM_ARM_E.shell.txt", "MEVRSH01", 4);           // not the name
        ICHECK(bodies::ShellFileValid(shells / L"HMM_ARM_A.shell.bin") && !bodies::ShellFileValid(shells / L"HMM_ARM_C.shell.bin") &&
               !bodies::ShellFileValid(shells / L"HMM_ARM_D.right.shell.bin") && !bodies::ShellFileValid(shells / L"missing.shell.bin"));
        bodies::ShellCount const count = bodies::CountShells(shells);
        ICHECK(count.left == 2 && count.right == 1);
        ICHECK(bodies::CountShells(dir / L"nowhere").left == 0);
        std::string const shellRecipe = bodies::ShellRecipe(rig);
        ICHECK(shellRecipe.size() == 64 && shellRecipe != recipe);
        ICHECK(bodies::ShellRecipe(dir / L"norig").empty());
        { std::ofstream(rig / L"mevr-rig.dll") << "another builder"; }
        ICHECK(bodies::ShellRecipe(rig) != shellRecipe);  // another builder, another recipe
        fs::remove_all(dir, ce);
    }

    std::filesystem::path const temp = mevr::tests::TempRoot();
    fs::path const base = fs::path(temp) / L"mevr-install-bodies";
    fs::path const root = base / L"Mass Effect Legendary Edition";
    std::error_code ec;
    fs::remove_all(base, ec);
    fs::remove_all(bodies::RigDir(), ec);
    // ---- A TOC entry out again, and errors made warnings.
    {
        Layout const layout{root};
        std::string const toc = SmallToc();
        Write(layout.Full(paths::kToc), toc);
        Transaction tx(layout);
        ICHECK(tx.Load() && tx.SetTocEntry(paths::kToc, "BioGame\\CookedPCConsole\\MEVR_A.pcc", 10) &&
               tx.SetTocEntry(paths::kToc, "BioGame\\CookedPCConsole\\A.pcc", 99));  // the game's own A.pcc, its size changed
        ICHECK(tx.RemoveTocEntry(paths::kToc, "BioGame\\CookedPCConsole\\MEVR_A.pcc"));
        ICHECK(tx.RemoveTocEntry(paths::kToc, "BioGame\\CookedPCConsole\\Nothing.pcc"));  // not ours: nothing
        ICHECK(tx.Data().Find(paths::kToc) != nullptr && tx.Data().Find(paths::kToc)->toc.size() == 1);
        ICHECK(tx.RemoveTocEntry(paths::kToc, "BioGame\\CookedPCConsole\\A.pcc") && tx.Data().Find(paths::kToc) == nullptr);
        ICHECK(Read(layout.Full(paths::kToc)) == toc);  // both out: the game's own bytes
        tx.Fail("one");
        std::size_t const at = tx.Errors().size();
        tx.Fail("two");
        tx.DemoteErrors(at);
        ICHECK(tx.Errors().size() == 1 && std::find(tx.Log().begin(), tx.Log().end(), "warning: two") != tx.Log().end());
        fs::remove_all(root, ec);
    }

    // ---- The whole step on a fake Mass Effect 2, with the stand-in builder.
    wchar_t self[MAX_PATH]{};
    GetModuleFileNameW(nullptr, self, MAX_PATH);
    fs::path const exeDir = fs::path(self).parent_path();
    fs::path const fakeRig = exeDir.parent_path() / L"fake-rig" / exeDir.filename() / L"mevr-rig.exe";
    if (!fs::exists(fakeRig)) {
        std::printf("  (no stand-in builder at %s: TestBodies' install part is skipped)\n", detect::Utf8(fakeRig.wstring()).c_str());
        return;
    }
    Layout const layout{root, GameId::LE2};
    fs::path const payloadDir = base / L"payload";
    Write(payloadDir / L"LE2MEVR.asi", "LE2 ASI");
    Write(payloadDir / L"bink2w64.dll", "our loader");
    Write(payloadDir / L"fonts" / L"A.ttf", "font");
    Write(payloadDir / L"menu" / L"main.rml", "<rml/>");
    fs::create_directories(payloadDir / L"rig" / L"plans");
    fs::copy_file(fakeRig, payloadDir / L"rig" / L"mevr-rig.exe", fs::copy_options::overwrite_existing, ec);
    Write(payloadDir / L"rig" / L"plans" / L"players.jsonc", "{ \"games\": {} }\n");
    Payload const payload{payloadDir};
    ICHECK(payload.Has(GameId::LE2) && payload.HasRig() && !Payload{base / L"nothing"}.HasRig());
    std::string const toc = SmallToc();
    std::string const tocRel = "Game/ME2/BioGame/PCConsoleTOC.bin";
    Write(layout.Win64() / L"MassEffect2.exe", "exe");
    Write(layout.Win64() / L"bink2w64.dll", "a proxy");
    Write(layout.Win64() / L"bink2w64_original.dll", "RAD original");
    Write(layout.Full(tocRel), toc);
    Write(layout.Full("Game/ME2/BioGame/CookedPCConsole/BioP_Global.pcc"), "the game's own");
    auto calls = [&] {
        std::string const log = Read(payloadDir / L"rig" / L"fake-rig.log");
        return log == "<missing>" ? 0 : static_cast<int>(std::count(log.begin(), log.end(), '\n'));
    };
    InstallOptions options;
    options.ignoreVersion = true;
    options.gameSettings = false;
    int lastPercent = -1;
    options.progress = [&](std::string const&, int percent) { lastPercent = percent; };
    std::string const bodiesRel = bodies::CookedFile(GameId::LE2, "MEVR_Bodies_LE2.pcc");
    std::string const mirandaRel = bodies::CookedFile(GameId::LE2, "MEVR_Miranda.pcc");
    ICHECK(Ok(Install(layout, payload, options)));
    ICHECK(calls() == 1 && lastPercent == 100);
    ICHECK(fs::file_size(layout.Full(bodiesRel), ec) == 4096 && fs::file_size(layout.Full(mirandaRel), ec) == 4096);
    std::string const installedToc = Read(layout.Full(tocRel));
    {
        auto const t = toc::Parse(installedToc);
        ICHECK(t && toc::Find(*t, bodies::TocName("MEVR_Bodies_LE2.pcc")) == std::optional<std::uint32_t>(4096) &&
               toc::Find(*t, bodies::TocName("MEVR_Miranda.pcc")) == std::optional<std::uint32_t>(4096));
    }
    fs::path const dir = bodies::GameDir(GameId::LE2);
    ICHECK(fs::exists(dir / L"MEVR_Bodies_LE2.json") && fs::exists(dir / L"colliders" / L"HMF_ARM_NKDa_MDL_MEVR.json") &&
           fs::exists(dir / L"setup.json") && !fs::exists(bodies::StageDir(GameId::LE2)) && !fs::exists(dir / L"MEVR_Bodies_LE2.pcc"));
    ICHECK(fs::exists(bodies::LogFile(GameId::LE2)) && Read(bodies::LogFile(GameId::LE2)).find("progress 100") != std::string::npos);
    {
        bodies::State const s = bodies::ReadState(layout);
        ICHECK(s.packages.size() == 2 && s.damaged.empty() && s.indexThere && s.bodies == 1 && s.recipe == bodies::Recipe(payload.RigDir()) && !s.recipe.empty());
        Transaction tx(layout);
        ICHECK(tx.Load());
        FileEntry const* e = tx.Data().Find(bodiesRel);
        ICHECK(e != nullptr && e->action == "added" && e->content == "bodies/MEVR_Bodies_LE2.pcc" && e->size == 4096 && !e->sha256.empty());
    }
    ICHECK(ReadStatus(root, "Folder", GameId::LE2).needsRepair.empty());
    // Installed again (an update of the same release): built from this recipe already, so kept.
    Outcome const again = Install(layout, payload, options);
    ICHECK(Ok(again) && calls() == 1 && Read(layout.Full(tocRel)) == installedToc);
    // "Verify files": the game's own TOC back. Status says so; Repair puts the entries back without a build.
    Write(layout.Full(tocRel), toc);
    {
        std::vector<std::string> const bad = ReadStatus(root, "Folder", GameId::LE2).needsRepair;
        ICHECK(std::find(bad.begin(), bad.end(), tocRel) != bad.end() && std::find(bad.begin(), bad.end(), bodiesRel) != bad.end());
    }
    ICHECK(Ok(Repair(layout, payload)) && Read(layout.Full(tocRel)) == installedToc && calls() == 1);
    ICHECK(ReadStatus(root, "Folder", GameId::LE2).needsRepair.empty());
    // A package deleted: Repair builds them again.
    fs::remove(layout.Full(mirandaRel), ec);
    ICHECK(!ReadStatus(root, "Folder", GameId::LE2).needsRepair.empty());
    ICHECK(Ok(Repair(layout, payload)) && fs::exists(layout.Full(mirandaRel)) && calls() == 2 && Read(layout.Full(tocRel)) == installedToc);
    // A build that fails: the explicit Build says so; the earlier packages and their entries stay as they were. An install whose
    // recipe changed tries, fails, and still succeeds (a warning).
    std::string const packageBytes = Read(layout.Full(bodiesRel));
    SetEnvironmentVariableW(L"MEVR_FAKE_RIG_FAIL", L"1");
    Outcome const failed = bodies::Build(layout, payload, {}, nullptr);
    ICHECK(!failed.ok && Read(layout.Full(bodiesRel)) == packageBytes && Read(layout.Full(tocRel)) == installedToc && fs::exists(dir / L"MEVR_Bodies_LE2.json"));
    Write(payloadDir / L"rig" / L"plans" / L"le2-females.jsonc", "{ \"steps\": [] }\n");  // a new recipe
    Outcome const throughFail = Install(layout, payload, options);
    bool warned = false;
    for (std::string const& line : throughFail.log) {
        warned = warned || (line.rfind("warning: the body builder failed", 0) == 0);
    }
    ICHECK(Ok(throughFail) && warned && calls() == 4 && Read(layout.Full(bodiesRel)) == packageBytes);
    SetEnvironmentVariableW(L"MEVR_FAKE_RIG_FAIL", L"nothing");
    ICHECK(!bodies::Build(layout, payload, {}, nullptr).ok && fs::exists(layout.Full(bodiesRel)));
    SetEnvironmentVariableW(L"MEVR_FAKE_RIG_FAIL", nullptr);
    // Removed (Optional content): packages, entries and the index out; built again.
    ICHECK(Ok(bodies::Remove(layout)) && !fs::exists(layout.Full(bodiesRel)) && !fs::exists(layout.Full(mirandaRel)) && Read(layout.Full(tocRel)) == toc &&
           !fs::exists(dir / L"MEVR_Bodies_LE2.json") && !bodies::ReadState(layout).Built());
    ICHECK(Ok(bodies::Build(layout, payload, {}, nullptr)) && Read(layout.Full(tocRel)) == installedToc && bodies::ReadState(layout).Built());
    // A package of ours there without a record (a development install, or a lost record): adopted, so the uninstall removes it.
    {
        Transaction tx(layout);
        ICHECK(tx.Load());
        tx.Forget(bodiesRel);
        ICHECK(tx.Save());
    }
    ICHECK(Ok(bodies::Build(layout, payload, {}, nullptr)));
    {
        Transaction tx(layout);
        ICHECK(tx.Load() && tx.Data().Find(bodiesRel) != nullptr && tx.Data().Find(bodiesRel)->action == "added");
    }
    // Left out at install (the Install page's switch): nothing built, nothing removed.
    InstallOptions without = options;
    without.bodies = false;
    ICHECK(Ok(Install(layout, payload, without)) && calls() == 7 && fs::exists(layout.Full(bodiesRel)));
    // The uninstall: our packages out, the game's TOC and its own package exactly as they were; %LOCALAPPDATA%'s index stays.
    ICHECK(Ok(Uninstall(layout, false, {})));
    ICHECK(Read(layout.Full(tocRel)) == toc && !fs::exists(layout.Full(bodiesRel)) && !fs::exists(layout.Full(mirandaRel)) &&
           Read(layout.Full("Game/ME2/BioGame/CookedPCConsole/BioP_Global.pcc")) == "the game's own" && fs::exists(dir / L"MEVR_Bodies_LE2.json"));
    // Mass Effect 1 with no TOC to edit: the install stands, with a warning, and nothing is built.
    Layout const le1{root, GameId::LE1};
    Write(payloadDir / L"LE1MEVR.asi", "LE1 ASI");
    Write(le1.Win64() / L"MassEffect1.exe", "exe");
    Write(le1.Win64() / L"bink2w64.dll", "a proxy");
    Write(le1.Win64() / L"bink2w64_original.dll", "RAD original");
    Outcome const noToc = Install(le1, payload, options);
    bool tocWarned = false;
    for (std::string const& line : noToc.log) {
        tocWarned = tocWarned || (line.rfind("warning: BioGame\\PCConsoleTOC.bin is missing", 0) == 0);
    }
    ICHECK(Ok(noToc) && tocWarned && calls() == 7 && !bodies::ReadState(le1).Built());
    ICHECK(Ok(Uninstall(le1, false, {})));
    // The arm shells (research/106): a builder with its dll (a payload as package-release.ps1 makes it) cuts both arms after the
    // bodies, into rig\<GAME>\shells; kept by a second install; a failed or empty build keeps the earlier shells; removed with the bodies.
    Write(payloadDir / L"rig" / L"mevr-rig.dll", "the builder");  // a new recipe for the bodies too: built again
    auto logHas = [](Outcome const& o, std::string const& start) {
        return std::any_of(o.log.begin(), o.log.end(), [&](std::string const& line) { return line.rfind(start, 0) == 0; });
    };
    fs::path const shellDir = dir / L"shells";
    ICHECK(Ok(Install(layout, payload, options)) && calls() == 9);  // the bodies, then both arms in one run
    {
        bodies::ShellCount const n = bodies::CountShells(shellDir);
        ICHECK(n.left == 2 && n.right == 2 && fs::exists(dir / L"shells-setup.json") && !fs::exists(dir / L"shells.build") &&
               Read(payloadDir / L"rig" / L"fake-rig.log").find("shell-all | " + detect::Utf8((root / L"Game" / L"ME2" / L"BioGame").wstring()) +
                   " | --game | LE2") != std::string::npos);
    }
    ICHECK(Ok(Install(layout, payload, options)) && calls() == 9);  // kept
    SetEnvironmentVariableW(L"MEVR_FAKE_RIG_SHELL", L"fail");
    Outcome const shellFail = bodies::Build(layout, payload, {}, nullptr);
    ICHECK(Ok(shellFail) && calls() == 11 && logHas(shellFail, "warning: the arm-shell builder failed") &&
           bodies::CountShells(shellDir).right == 2 && !fs::exists(dir / L"shells.build"));
    SetEnvironmentVariableW(L"MEVR_FAKE_RIG_SHELL", L"none");
    Outcome const shellNone = bodies::Build(layout, payload, {}, nullptr);
    ICHECK(Ok(shellNone) && calls() == 13 && logHas(shellNone, "no armour with an arm") && bodies::CountShells(shellDir).left == 2);
    SetEnvironmentVariableW(L"MEVR_FAKE_RIG_SHELL", nullptr);
    // Apart from the bodies (2026-12-06: a fresh install whose bodies weren't built had no shells, and the biotic arm drew its
    // first overlay): removing the bodies keeps them; an install with the bodies left out, or failing, cuts them all the same.
    ICHECK(Ok(bodies::Remove(layout)) && bodies::CountShells(shellDir).left == 2 && fs::exists(dir / L"shells-setup.json"));
    fs::remove_all(shellDir, ec);
    fs::remove(dir / L"shells-setup.json", ec);
    ICHECK(Ok(Install(layout, payload, without)) && calls() == 14 && bodies::CountShells(shellDir).left == 2 && !bodies::ReadState(layout).Built());
    fs::remove_all(shellDir, ec);
    fs::remove(dir / L"shells-setup.json", ec);
    SetEnvironmentVariableW(L"MEVR_FAKE_RIG_FAIL", L"1");
    Outcome const bodiesFail = Install(layout, payload, options);
    SetEnvironmentVariableW(L"MEVR_FAKE_RIG_FAIL", nullptr);
    ICHECK(Ok(bodiesFail) && calls() == 16 && logHas(bodiesFail, "warning: the body builder failed") && bodies::CountShells(shellDir).left == 2 &&
           !bodies::ReadState(layout).Built());
    // Repair cuts them again when they're gone.
    fs::remove_all(shellDir, ec);
    ICHECK(Ok(Repair(layout, payload)) && bodies::CountShells(shellDir).left == 2);
    ICHECK(Ok(Uninstall(layout, false, {})));
    fs::remove_all(base, ec);
    fs::remove_all(bodies::RigDir(), ec);
}

// The release's pinned add-ons (install/Downloads, payload\downloads.json, 0.5.3): every pin or none, the URLs from the pins,
// the Setup copy's file found, the install record's addOns kept through a save and a load.
void TestDownloads() {
    using namespace mevr::install;
    std::string const sha(64, 'a');
    std::string const good = R"({"schema": 1, "version": "0.5.5", "productVersion": "0.5.5+abc",
        "dlss": {"tag": "dlss-1", "name": "MEVR-DLSS.zip", "size": 10, "sha256": ")" + sha + R"("},
        "squadmates": {"tag": "squadmates-v2", "games": {"LE2": {"name": "MEVR-Squadmates-LE2.zip", "size": 12, "sha256": ")" + sha + R"("}}},
        "voiceModel": {"tag": "voice-model-1", "name": "model.gguf", "size": 13, "sha256": ")" + sha + R"("}})";
    auto const m = downloads::Parse(good);
    ICHECK(m && m->dlss && m->dlss->name == "MEVR-DLSS.zip" && m->dlss->tag == "dlss-1" && m->dlss->size == 10 &&
           m->squadmates.at(GameId::LE2).size == 12 && m->squadmatesTag == "squadmates-v2" && m->voiceModel && m->voiceModel->size == 13);
    ICHECK(m && downloads::Url("https://github.com/dnehring/MEVR", *m->dlss) ==
                    "https://github.com/dnehring/MEVR/releases/download/dlss-1/MEVR-DLSS.zip");
    ICHECK(m && downloads::Url("https://example.com/x/y", *m->dlss).empty());
    // One bad pin refuses the whole list: a DLSS release that isn't dlss-<N> (0.5.4's per-version dlss-v<version> among them),
    // another DLSS archive name, a short hash, a squadmate pack for another game, a version that isn't x.y.z, a size of 0,
    // a tag that isn't plain.
    auto bad = [&](std::string const& from, std::string const& to) {
        std::string text = good;
        text.replace(text.find(from), from.size(), to);
        return !downloads::Parse(text).has_value();
    };
    ICHECK(bad("\"dlss-1\"", "\"dlss-v0.5.5\""));
    ICHECK(bad("\"dlss-1\"", "\"dlss-\""));
    ICHECK(bad("\"dlss-1\"", "\"dlss-1x\""));
    ICHECK(bad("\"MEVR-DLSS.zip\"", "\"MEVR-0.5.5-DLSS-LE1.zip\""));
    ICHECK(!bad("\"dlss-1\"", "\"dlss-12\""));
    ICHECK(bad("\"size\": 13, \"sha256\": \"" + sha, "\"size\": 13, \"sha256\": \"" + sha.substr(1)));
    ICHECK(bad("MEVR-Squadmates-LE2.zip", "MEVR-Squadmates-LE3.zip"));
    ICHECK(bad("\"version\": \"0.5.5\"", "\"version\": \"0.5\""));
    ICHECK(bad("\"size\": 12", "\"size\": 0"));
    ICHECK(bad("\"tag\": \"voice-model-1\"", "\"tag\": \"../x\""));
    ICHECK(downloads::Parse(R"({"schema": 1, "version": "0.5.5", "productVersion": "0.5.5+abc"})").has_value());  // no add-ons
    // The Setup copy in ASI reads ASI\downloads.json; the downloaded release payload\downloads.json first.
    fs::path const base = mevr::tests::TempRoot() / L"mevr-downloads";
    std::error_code ec;
    fs::remove_all(base, ec);
    fs::create_directories(base / L"payload", ec);
    Write(base / L"downloads.json", good);
    ICHECK(downloads::SquadmatePin(base, GameId::LE2).has_value() && !downloads::SquadmatePin(base, GameId::LE1).has_value());
    Write(base / L"payload" / L"downloads.json", "{}");  // not a valid list: refused whole, so the copy's is the one read
    ICHECK(downloads::SquadmatePin(base, GameId::LE2).has_value());
    // The voice model's pin: a direct download with its size and SHA-256, unless the ini names its own model.
    voice::ModelSource const pinned = voice::ReadModelSource(base / L"MEVR-Setup.ini");
    ICHECK(pinned.url == "https://github.com/dnehring/MEVR/releases/download/voice-model-1/model.gguf" && pinned.size == 13 && pinned.sha256 == sha);
    Write(base / L"MEVR-Setup.ini", "[Voice]\r\nmodelTag = voice-model-2\r\n");
    ICHECK(voice::ReadModelSource(base / L"MEVR-Setup.ini").url.empty());
    // The install record's addOns: one per id, through JSON and back.
    Manifest record;
    record.RecordAddOn({"dlss-runtime", "dlss-v0.5.2", "a.zip", sha});
    record.RecordAddOn({"dlss-runtime", "dlss-v0.5.3", "b.zip", sha});
    record.RecordAddOn({"squadmates", "squadmates-v2", "MEVR-Squadmates-LE1.zip", sha});
    auto const back = Manifest::FromJson(record.ToJson());
    ICHECK(back && back->addOns.size() == 2 && back->addOns[0].tag == "dlss-v0.5.3" && back->addOns[1].id == "squadmates");
    record.ForgetAddOn("squadmates");
    ICHECK(record.addOns.size() == 1 && Manifest::FromJson(Manifest{}.ToJson())->addOns.empty());
    fs::remove_all(base, ec);
}

// The installer still refuses while the folder's game runs (Preflight asks detect::GameRunningIn): Install, Repair and
// Uninstall, with nothing written. The running game is injected (FakeGameRunningIn); a player's setup asks the machine.
void TestGameRunningRefuses() {
    using namespace mevr::install;
    fs::path const base = mevr::tests::TempRoot() / L"mevr-install-running";
    fs::path const root = base / L"Mass Effect Legendary Edition";
    std::error_code ec;
    fs::remove_all(base, ec);
    fs::path const payloadDir = base / L"payload";
    Write(payloadDir / L"LE1MEVR.asi", "ASI 1");
    Write(payloadDir / L"LE2MEVR.asi", "ASI 2");
    Write(payloadDir / L"bink2w64.dll", "our loader");
    Write(payloadDir / L"fonts" / L"A.ttf", "font");
    Write(payloadDir / L"menu" / L"main.rml", "<rml/>");
    Payload const payload{payloadDir};
    Layout const layout{root, GameId::LE2};
    Write(layout.Win64() / L"MassEffect2.exe", "exe");
    Write(layout.Win64() / L"bink2w64.dll", "a proxy");
    Write(layout.Win64() / L"bink2w64_original.dll", "RAD original");
    InstallOptions options;
    options.ignoreVersion = true;
    options.gameSettings = false;
    auto const refused = [](Outcome const& o) {
        return !o.ok && std::find(o.errors.begin(), o.errors.end(), "Mass Effect (or its launcher) is running: close it first") != o.errors.end();
    };
    // Not installed, the game running: nothing goes in.
    gFakeRunning = {root, GameId::LE2};
    auto const before = Tree(root);
    ICHECK(refused(Install(layout, payload, options)) && Tree(root) == before);
    ICHECK(ReadStatus(root, "Folder", GameId::LE2).gameRunning);
    // Installed with the game closed; running again, every step refuses and every file stays as it was.
    gFakeRunning = {};
    ICHECK(Ok(Install(layout, payload, options)) && !ReadStatus(root, "Folder", GameId::LE2).gameRunning);
    auto const installed = Tree(root);
    gFakeRunning = {root, GameId::LE2};
    ICHECK(refused(Install(layout, payload, options)) && refused(Repair(layout, payload)) && refused(Uninstall(layout, false, {})));
    ICHECK(Tree(root) == installed);
    // Closed again: the uninstall goes through.
    gFakeRunning = {};
    ICHECK(Ok(Uninstall(layout, false, {})) && Tree(root) == before);
    fs::remove_all(base, ec);
}

// GameRunningIn's second look at each listed game (detect::LookAtProcess, the machine's own processes): a process that
// runs has its path; one that has exited is gone, even while a handle still holds it open, as Steam or the launcher holds a
// closing game. Before 2026-11-30 an exited one couldn't be read and counted as running, so a game closing as the player
// clicked Install could refuse it for a moment.
void TestLookAtProcess() {
    namespace d = mevr::install::detect;
    fs::path image;
    ICHECK(d::LookAtProcess(GetCurrentProcessId(), image) == d::ProcessLook::Image);
    wchar_t self[MAX_PATH * 2]{};
    GetModuleFileNameW(nullptr, self, static_cast<DWORD>(std::size(self)));
    std::error_code ec;
    ICHECK(fs::equivalent(image, fs::path(self), ec));
    // No process has this id (ids are multiples of 4 and never reach it).
    ICHECK(d::LookAtProcess(0x7FFFFFF0ul, image) == d::ProcessLook::Gone);
    wchar_t system[MAX_PATH]{};
    GetSystemDirectoryW(system, MAX_PATH);
    std::wstring command = L"\"" + (fs::path(system) / L"cmd.exe").wstring() + L"\" /c exit 3";
    STARTUPINFOW startup{};
    startup.cb = sizeof startup;
    PROCESS_INFORMATION child{};
    bool const started = CreateProcessW(nullptr, command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr,
                                        &startup, &child) != FALSE;
    ICHECK(started);
    if (!started) {
        return;
    }
    CloseHandle(child.hThread);
    ICHECK(WaitForSingleObject(child.hProcess, 30000) == WAIT_OBJECT_0);
    // Exited, our handle still holding it open: gone, not unreadable.
    ICHECK(d::LookAtProcess(child.dwProcessId, image) == d::ProcessLook::Gone);
    CloseHandle(child.hProcess);
}

} // namespace

void RunInstallTests(int& failures) {
    gInstallFailures = &failures;
    // Never the player's own %LOCALAPPDATA%\MEVR (settings.ini, calibration.ini: an install's Automatic resets the shared
    // first-start marker there): the tests' own folder for the whole run, the real one back at the end.
    wchar_t realLocal[MAX_PATH]{};
    DWORD const hadLocal = GetEnvironmentVariableW(L"LOCALAPPDATA", realLocal, MAX_PATH);
    fs::path const testsLocal = mevr::tests::TempRoot() / L"local-appdata";
    fs::create_directories(testsLocal);
    SetEnvironmentVariableW(L"LOCALAPPDATA", testsLocal.c_str());
    struct PutBack {
        wchar_t const* value;
        ~PutBack() { SetEnvironmentVariableW(L"LOCALAPPDATA", value); }
    } const putBack{hadLocal > 0 && hadLocal < MAX_PATH ? realLocal : nullptr};
    // Never the machine's processes either: whether a fake folder's game runs is FakeGameRunningIn's answer.
    struct ProbeBack {
        mevr::install::detect::GameRunningProbe value;
        ~ProbeBack() { mevr::install::detect::SetGameRunningProbeForTests(value); }
    } const probeBack{mevr::install::detect::SetGameRunningProbeForTests(&FakeGameRunningIn)};
    TestJson();
    TestSteamVrSettings();
    TestIni();
    TestHalcyonIni();
    TestUpstreamHalcyonIni();
    TestGameSettings();
    TestDetect();
    TestLaunch();
    TestFirstStartAndRuntime();
    TestPacksAndUpdates();
    TestNetworkPaths();
    TestTransaction();
    TestQaFixes();
    TestLoaderCore();
    TestToc();
    TestFirstRunInstall();
    TestVoice();
    TestAudio();
    TestBusyFile();
    TestGames();
    TestBodies();
    TestDownloads();
    TestGameRunningRefuses();
    TestLookAtProcess();
}
