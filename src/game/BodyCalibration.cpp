// SPDX-License-Identifier: MIT
#include "game/BodyCalibration.hpp"

#include "core/Ini.hpp"
#include "core/Log.hpp"
#include "core/vr/CalibrationFile.hpp"
#include "core/vr/Controllers.hpp"
#include "core/vr/TestRequest.hpp"

#include "engine/GameAdapter.hpp"
#include "engine/SettingsFile.hpp"
#include "game/HandCalibration.hpp"
#include "game/SupportGrip.hpp"

#include <Windows.h>

#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <string>

namespace mevr::game::body_calibration {
namespace {

namespace fs = std::filesystem;
namespace cal = vr::calibration;

struct Values {
    bool loaded = false;        // a section with a time
    std::string key;
    std::string when;
    std::string label;
    cal::PlayPosition position = cal::PlayPosition::Standing;
    std::optional<double> standEye;
    std::optional<double> crouchEye;
    std::optional<double> armLength;
    std::optional<double> shoulderWidth;
    std::optional<XrQuaternionf> handTrim[2];  // the neutral hand trims (0 left, 1 right), research/25 section 10
    std::optional<cal::Stance> pistol;
    std::optional<cal::Stance> rifle;
};

bool gUse = true;
Values gValues;
bool gCalibrating = false;
bool gLoggedCalibrating = false;
std::string gHostKey;            // from the host (v15); empty: none
std::uint32_t gHostSaves = 0;
bool gHaveHost = false;
ULONGLONG gLastCheckMs = 0;
std::optional<fs::file_time_type> gStamp;  // the game's file; nullopt: not there
bool gHaveStamp = false;
std::string gLoggedText;
bool gToldNoHost = false;

fs::path FilePath() {
    return engine::SettingsFile();  // <exe dir>\ASI\<GAME>MEVR.ini, the host's file too: [Calibration] use
}

// The player's measurements: one file for the three games, which the host writes (research/25 section 17).
fs::path const& SharedPath() {
    static fs::path const path = engine::CalibrationFile();  // %LOCALAPPDATA%\MEVR\calibration.ini
    return path;
}
std::optional<fs::file_time_type> gSharedStamp;
bool gToldShared = false;

// One snapshot of the shared file: this game's [<section>.<GAME>] first, then [<section>] (core/vr/CalibrationFile).
struct Shared {
    ini::File file;
    std::string Get(std::string const& section, char const* key) const {
        return vr::calibration_file::Get(file, MEVR_GAME_NAME_A, section, key).value_or("");
    }
};

std::string Read(fs::path const& path, std::string const& section, char const* key) {
    wchar_t text[256]{};
    std::wstring const s(section.begin(), section.end());
    std::string const k(key);
    std::wstring const wk(k.begin(), k.end());
    mevr::vr::settings_file::String(s.c_str(), wk.c_str(), L"", text, 256, path.wstring().c_str());
    std::string out;
    for (wchar_t const* c = text; *c != L'\0'; ++c) {
        out.push_back(*c < 128 ? static_cast<char>(*c) : '?');
    }
    return out;
}

std::optional<double> Number(Shared const& path, std::string const& section, char const* key, double lo, double hi) {
    std::string const text = path.Get(section, key);
    if (text.empty()) {
        return std::nullopt;
    }
    std::optional<double> const value = ini::Number(text);  // locale-independent
    if (!value || *value < lo || *value > hi) {
        return std::nullopt;
    }
    return value;
}

// A stance whose three aims disagreed by more than this isn't used (a half-finished or confused step).
constexpr double kMaxSpreadDeg = 10.0;

// A stance's keys ("pistol" / "rifle" + Trim, Line, ...). Nullopt unless its trim and line read and its aims agreed.
std::optional<cal::Stance> ReadStance(Shared const& path, std::string const& section, std::string const& prefix, int eye) {
    auto const trim = cal::ParseRotation(path.Get(section, (prefix + "Trim").c_str()));
    auto const line = cal::ParseVector(path.Get(section, (prefix + "Line").c_str()));
    if (!trim || !line || std::sqrt(line->x * line->x + line->y * line->y + line->z * line->z) > 0.6f) {
        return std::nullopt;
    }
    if (auto const spread = Number(path, section, (prefix + "SpreadDeg").c_str(), 0.0, 180.0); spread && *spread > kMaxSpreadDeg) {
        log::Warn("calibration: the {} stance in [{}] isn't used: its aims disagreed by {:.1f} degrees (more than {:.0f})", prefix, section,
            *spread, kMaxSpreadDeg);
        return std::nullopt;
    }
    cal::Stance s;
    s.valid = true;
    s.eye = eye;
    s.samples = 3;
    s.trim = *trim;
    s.line = *line;
    s.spreadDeg = static_cast<float>(Number(path, section, (prefix + "SpreadDeg").c_str(), 0.0, 90.0).value_or(0.0));
    s.eyeRelief = static_cast<float>(Number(path, section, (prefix + "EyeReliefM").c_str(), -2.0, 2.0).value_or(0.0));
    auto const foregrip = cal::ParseVector(path.Get(section, (prefix + "Foregrip").c_str()));
    auto const leftTrim = cal::ParseRotation(path.Get(section, (prefix + "LeftTrim").c_str()));
    auto const hands = cal::ParseVector(path.Get(section, (prefix + "HandsLine").c_str()));
    if (foregrip && leftTrim && hands && std::sqrt(foregrip->x * foregrip->x + foregrip->y * foregrip->y + foregrip->z * foregrip->z) < 1.2f) {
        s.hasLeft = true;
        s.foregrip = *foregrip;
        s.leftTrim = *leftTrim;
        s.handsLine = *hands;
        s.handsSpreadDeg = static_cast<float>(Number(path, section, (prefix + "HandsSpreadDeg").c_str(), 0.0, 90.0).value_or(0.0));
    }
    if (auto const stock = cal::ParseVector(path.Get(section, (prefix + "Stock").c_str()))) {
        s.stock = *stock;
    }
    return s;
}

Values ReadValues(Shared const& path, std::string const& key) {
    Values v;
    v.key = key;
    if (key.empty()) {
        return v;
    }
    std::string const section = "Calibration." + key;
    // Position may be selected in the menu before the first full calibration (no time yet).
    v.position = cal::ParsePosition(path.Get(section, "position"));
    v.standEye = Number(path, section, "standEyeM", 0.8, 2.3);
    v.when = path.Get(section, "time");
    if (v.when.empty()) {
        return v;
    }
    v.loaded = true;
    v.label = path.Get(section, "label");
    v.crouchEye = Number(path, section, "crouchEyeM", 0.2, 2.0);
    v.armLength = Number(path, section, "armLengthM", 0.3, 1.2);
    v.shoulderWidth = Number(path, section, "shoulderWidthM", 0.15, 0.75);
    v.handTrim[0] = cal::ParseRotation(path.Get(section, "handTrimLeft"));
    v.handTrim[1] = cal::ParseRotation(path.Get(section, "handTrimRight"));
    int const eye = path.Get(section, "eye") == "left" ? 0 : 1;
    v.pistol = ReadStance(path, section, "pistol", eye);
    v.rifle = ReadStance(path, section, "rifle", eye);
    return v;
}

std::string Describe(Values const& v) {
    if (!gUse) {
        return "not used ([Calibration] use = 0): the guns follow the controller's aim pose";
    }
    if (v.key.empty()) {
        return "no controller type known yet";
    }
    if (!v.loaded) {
        return std::format("none for [Calibration.{}]: the guns follow the controller's aim pose", v.key);
    }
    auto const stance = [](char const* name, std::optional<cal::Stance> const& s) {
        if (!s) {
            return std::format("{} not measured", name);
        }
        return std::format("{} trim ({}), sight line {} m from the grip, spread {:.1f} deg{}", name, cal::FormatRotation(s->trim),
            cal::FormatVector(s->line), s->spreadDeg, s->hasLeft ? std::format(", foregrip {} m", cal::FormatVector(s->foregrip)) : "");
    };
    auto const meters = [](std::optional<double> const& m) { return m ? std::format("{:.2f} m", *m) : std::string("-"); };
    return std::format("[Calibration.{}] ({}), {}: {} eye; {}; {}{}; eyes {} standing, {} crouched; arms {}, shoulders {}; neutral hands {}", v.key,
        v.label.empty() ? "?" : v.label, v.when, v.pistol || v.rifle ? ((v.pistol ? v.pistol : v.rifle)->eye == 0 ? "left" : "right") : "-",
        stance("pistol", v.pistol), stance("rifle", v.rifle),
        !v.rifle && v.pistol ? " (the long guns take the pistol's grip frame, not its sight line)"
            : !v.rifle       ? " (the long guns follow the controller's aim pose)"
                             : "",
        meters(v.standEye), meters(v.crouchEye), meters(v.armLength), meters(v.shoulderWidth),
        v.handTrim[0] && v.handTrim[1] ? "both" : v.handTrim[0] ? "left only" : v.handTrim[1] ? "right only" : "none (the [Hands] hand angle)");
}

void Load(char const* why) {
    fs::path const path = FilePath();
    std::string const use = Read(path, "Calibration", "use");  // a setting: the game's own
    gUse = use.empty() || use != "0";
    Shared const shared{ini::Read(SharedPath()).file};  // the measurements: the three games' one file
    if (!gToldShared) {
        gToldShared = true;
        log::Info("calibration: the measurements are read from {} (one file for the three games; [Calibration] use stays in "
                  "this game's {})", ini::Utf8(SharedPath()), ini::Utf8(path.filename()));
    }
    std::string key = gHostKey;
    if (key.empty() && !gHaveHost) {
        key = shared.Get("Calibration", "last");  // an older host doesn't say which controllers: the last calibrated
    }
    gValues = ReadValues(shared, key);
#if !defined(MEVR_MONOLITHIC)
    // Development builds: [Debug] playPosition = seated | standing in the game's settings stands in for the calibration's play
    // position, so a seated player's L3 is checked on the fake headset without writing the player's calibration.ini (research/23
    // section 10; tools/le2-halcyon-run/cover-crouch.ps1 -Seated).
    if (std::string const debugPosition = Read(path, "Debug", "playPosition"); !debugPosition.empty()) {
        gValues.position = cal::ParsePosition(debugPosition);
    }
#endif
    std::string const text = std::format("position {}; {}",
        gValues.position == cal::PlayPosition::Seated ? "seated (physical crouch off, L3 available)" : "standing", Describe(gValues));
    if (text != gLoggedText) {
        gLoggedText = text;
        log::Info("calibration: {} ({})", text, why);
    }
}

bool Usable() {
    return gUse && gValues.loaded;
}

} // namespace

void Tick(Link const& link) {
    bool reload = false;
    char const* why = "the file changed";
    if (link.state != nullptr) {
        cal::HostState state;
        link.state(&state);
        if (state.size == sizeof(cal::HostState)) {
            gHaveHost = true;
            state.key[sizeof state.key - 1] = '\0';
            std::string const key = state.key;
            if (key != gHostKey) {
                gHostKey = key;
                reload = true;
                why = "the controllers changed";
            }
            if (state.saves != gHostSaves) {
                gHostSaves = state.saves;
                reload = true;
                why = "a calibration was saved";
            }
            gCalibrating = (state.flags & cal::kCalibrating) != 0;
        }
    } else if (!gToldNoHost) {
        gToldNoHost = true;
        log::Info("calibration: the host (services older than v15) doesn't run the guided calibration; [Calibration] last is used "
                  "if there is one");
    }
    if (gCalibrating != gLoggedCalibrating) {
        gLoggedCalibrating = gCalibrating;
        log::Info("calibration: {}", gCalibrating ? "the player is calibrating: holsters, grenades, melee, the squad trigger, the "
                                                    "support grip and the physical crouch stand down"
                                                  : "calibration over: everything back");
    }
    ULONGLONG const now = GetTickCount64();
    if (!reload && gHaveStamp && now - gLastCheckMs < 1000) {
        return;
    }
    gLastCheckMs = now;
    // The game's file ([Calibration] use) and the shared one (the measurements): either changed, or one came or went.
    auto const stampOf = [](fs::path const& p) -> std::optional<fs::file_time_type> {
        std::error_code ec;
        auto const stamp = fs::last_write_time(p, ec);
        return ec ? std::nullopt : std::optional<fs::file_time_type>(stamp);
    };
    std::optional<fs::file_time_type> const stamp = stampOf(FilePath());
    std::optional<fs::file_time_type> const shared = stampOf(SharedPath());
    if (reload || !gHaveStamp || stamp != gStamp || shared != gSharedStamp) {
        gStamp = stamp;
        gSharedStamp = shared;
        gHaveStamp = true;
        Load(why);
    }
}

bool Calibrating() {
    return gCalibrating;
}

cal::PlayPosition Position() {
    return gValues.position;
}

std::optional<cal::Stance> StanceFor(int weaponType) {
    // The gun stances are the right grip's (research/25). With the gun in the left hand (research/89) the runtime's aim pose
    // stands in for them, as it does for an uncalibrated controller.
    if (!Usable() || weaponType < 0 || weaponType > 3 || vr::controllers::Latest().gunInLeft) {
        return std::nullopt;
    }
    if (weaponType == 0) {
        return gValues.pistol;
    }
    // A shotgun one-handed (the owner, 2026-12-02: "necessary for biotic builds"): the pistol's hold, eased onto the rifle's as
    // the left hand takes it (support_grip::Blend). The rifle's was measured shouldered with both hands, its wrist cocked: held
    // out one-handed it pitched the barrel down. [Controls] shotgunOneHanded = 0: the rifle's always.
    if (weaponType == 1 && gValues.rifle && gValues.pistol && hand_calibration::GetControls().shotgunOneHanded) {
        return cal::BlendHold(*gValues.pistol, *gValues.rifle, static_cast<float>(support_grip::Blend()));
    }
    // No rifle stance (the rifle step not finished, 2026-10-22): the pistol's grip frame, so a long gun points where
    // this controller's grip points for the player rather than along the runtime's aim pose (9 degrees apart on the
    // PS VR2 under SteamVR's Touch emulation). StanceBorrowed tells arm IK not to use its sight line.
    return gValues.rifle ? gValues.rifle : gValues.pistol;
}

bool StanceBorrowed(int weaponType) {
    return Usable() && weaponType >= 1 && weaponType <= 3 && !gValues.rifle && gValues.pistol;
}

std::optional<cal::Stance> TwoHanded() {
    if (!Usable() || !gValues.rifle || !gValues.rifle->hasLeft || vr::controllers::Latest().gunInLeft) {
        return std::nullopt;
    }
    return gValues.rifle;
}

std::optional<double> StandingEyeHeight() {
    return gUse ? gValues.standEye : std::nullopt;
}

std::optional<double> ArmLength() {
    return Usable() ? gValues.armLength : std::nullopt;
}

std::optional<XrQuaternionf> HandTrim(int side) {
    return Usable() ? gValues.handTrim[side == 0 ? 0 : 1] : std::nullopt;
}

std::optional<ik::posture::CrouchParams> CrouchParams(ik::posture::CrouchParams const& base) {
    if (!Usable() || !gValues.standEye || !gValues.crouchEye) {
        return std::nullopt;
    }
    auto const fractions = cal::CrouchFromHeights(*gValues.standEye, *gValues.crouchEye, 0.5, 0.35, Position());
    if (!fractions) {
        return std::nullopt;
    }
    ik::posture::CrouchParams out = base;
    out.crouchBelow = fractions->crouchBelow;
    out.standAbove = fractions->standAbove;
    return ik::posture::Sanitize(out);
}

std::optional<double> CrouchedEyeFraction() {
    if (!Usable() || !gValues.standEye || !gValues.crouchEye || !(*gValues.standEye > 0.0) ||
        !vr::calibration::PhysicalCrouch(Position(), true)) {
        return std::nullopt;
    }
    return *gValues.crouchEye / *gValues.standEye;
}

std::optional<ik::ShoulderZone> ShoulderZone() {
    if (!Usable() || !gValues.rifle) {
        return std::nullopt;
    }
    XrVector3f const s = gValues.rifle->stock;
    if (s.x == 0.0f && s.y == 0.0f && s.z == 0.0f) {
        return std::nullopt;
    }
    return ik::ShoulderZoneAround({s.x, s.y, s.z});
}

std::optional<ik::Vec3> StockPoint() {
    if (!Usable() || !gValues.rifle) {
        return std::nullopt;
    }
    XrVector3f const s = gValues.rifle->stock;
    if (s.x == 0.0f && s.y == 0.0f && s.z == 0.0f) {
        return std::nullopt;
    }
    return ik::Vec3{s.x, s.y, s.z};
}

std::string StatusJson() {
    namespace json = vr::test_request;
    return std::format("{{\"calibrating\": {}, \"use\": {}, \"key\": {}, \"position\": \"{}\", \"loaded\": {}, \"time\": {}, \"pistol\": {}, \"rifle\": {}, "
                       "\"twoHanded\": {}, \"standEyeM\": {}, \"crouchEyeM\": {}, \"armLengthM\": {}}}",
        gCalibrating ? "true" : "false", gUse ? "true" : "false", json::JsonString(gValues.key),
        Position() == cal::PlayPosition::Seated ? "seated" : "standing", gValues.loaded ? "true" : "false",
        json::JsonString(gValues.when), gValues.pistol ? "true" : "false", gValues.rifle ? "true" : "false",
        gValues.rifle && gValues.rifle->hasLeft ? "true" : "false", json::JsonNumber(gValues.standEye.value_or(-1.0)),
        json::JsonNumber(gValues.crouchEye.value_or(-1.0)), json::JsonNumber(gValues.armLength.value_or(-1.0)));
}

void LogStats() {
    if (gCalibrating) {
        log::Info("    calibration: the player is calibrating (the mod stands down)");
    }
}

void Shutdown() {
    gUse = true;
    gValues = {};
    gCalibrating = false;
    gLoggedCalibrating = false;
    gHostKey.clear();
    gHostSaves = 0;
    gHaveHost = false;
    gLastCheckMs = 0;
    gHaveStamp = false;
    gStamp.reset();
    gSharedStamp.reset();
    gToldShared = false;
    gLoggedText.clear();
    gToldNoHost = false;
}

} // namespace mevr::game::body_calibration
