// SPDX-License-Identifier: MIT
#include "game/BodyBase.hpp"

#include "core/Ini.hpp"
#include "core/Json.hpp"
#include "core/Log.hpp"
#include "core/ik/BasePose.hpp"
#include "core/ik/Clip.hpp"
#include "core/ik/PoseGraft.hpp"
#include "core/vr/TestRequest.hpp"
#include "engine/BonePose.hpp"
#include "engine/GameAdapter.hpp"
#include "engine/SettingsFile.hpp"
#include "ue3/Handles.hpp"
#include "ue3/Runtime.hpp"

#include <Windows.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <format>
#include <fstream>
#include <limits>
#include <map>
#include <sstream>
#include <string>
#include <vector>

namespace mevr::game::body_base {
namespace {

namespace bp = ik::base_pose;

// The pawn's speed (engine/ReflectCheck's row: Engine.Actor.Velocity, every game; game/BodyFollow reads the same).
ue3::FieldRef gVelocity{"Engine.Actor", "Velocity", ue3::kEveryGame};

constexpr bool kDefaultOn = true;  // [Body] basePose without the key: on, the owner's rule, measured on all three games (research/76 9.6)
constexpr double kStillSpeed = 5.0;  // units a second: learning only standing still
// A learned frame: 10 calls in a row within 0.3 units and 1.5 degrees of the one before (StillPose), within 3 s.
constexpr ik::StillPose::Limits kLearn{0.3, 1.5, 10, 3.0};

enum class Override { None, On, Off };

struct Grip {
    bool known = false;
    bp::Base base;
};

struct Entry {
    std::string key;  // the mesh's name ("" for a mesh the game builds at run time: learned, never saved)
    std::vector<bp::Group> groups;
    std::vector<int> feed;  // the bones a learning compares (spine, collars, arms, legs and the body's root)
    bool known = false;
    bool fileTried = false;
    std::string source;  // "learned", "saved", "+ clip <name>"
    bp::Base base;
    ik::StillPose learner{kLearn};
    std::uint64_t lastSerial = 0;
    std::map<std::uintptr_t, Grip> grips;  // per weapon key
    ik::StillPose gripLearner{kLearn};
    std::uintptr_t gripLearning = 0;
    std::vector<int> gripFeed;
    int tries = 0;
};

struct State {
    bool fileOn = kDefaultOn;
    bp::MovingLegs moving = bp::MovingLegs::Animation;
    std::string clip;
    std::uint64_t settingsMs = 0;
    Override console = Override::None;
    std::map<std::uintptr_t, Entry> entries;
    double legs = std::numeric_limits<double>::quiet_NaN();
    double lastSpeed = 0.0;
    std::uintptr_t lastAsset = 0;
    std::string lastWhy = "not driving";
    bool lastApplied = false;
    bp::Weights lastWeights;
    std::uint64_t fills = 0;
    std::uint64_t applied = 0;
    bool loggedOn = false;
} g;

std::filesystem::path Folder() {
    return engine::SettingsFile().parent_path() / "body-base";
}

std::string MeshKey(std::uintptr_t asset) {
    std::string name = ue3::runtime::FullName(reinterpret_cast<ue3::Object const*>(asset));
    if (auto const space = name.find(' '); space != std::string::npos) name.erase(0, space + 1);
    if (name.empty() || name == "None" || name.starts_with("Transient.")) return {};
    for (char& c : name) {
        bool const ok = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '.';
        if (!ok) c = '_';
    }
    return name;
}

std::filesystem::path FileFor(std::string const& key) {
    return Folder() / (std::string(MEVR_GAME_NAME_A) + "-" + key + ".pose");
}

void ReadSettings() {
    std::uint64_t const now = GetTickCount64();
    if (g.settingsMs != 0 && now - g.settingsMs < 2000) return;
    g.settingsMs = now;
    ini::Loaded const loaded = vr::settings_file::Load(engine::SettingsFile());
    bool on = kDefaultOn;
    if (auto const v = ini::Get(loaded.file, "Body", "basePose")) {
        std::string const t = ini::Lower(ini::Trim(*v));
        on = !(t == "0" || t == "off" || t == "false");
    }
    bp::MovingLegs moving = bp::MovingLegs::Animation;
    if (auto const v = ini::Get(loaded.file, "Body", "baseMovingLegs")) {
        if (ini::Lower(ini::Trim(*v)) == "base") moving = bp::MovingLegs::Base;
    }
    std::string clip;
    if (auto const v = ini::Get(loaded.file, "Body", "baseClip")) clip = ini::Trim(*v);
    if (on != g.fileOn || moving != g.moving || clip != g.clip || !g.loggedOn) {
        log::Info("body base: [Body] basePose = {}, baseMovingLegs = {}{}", on ? 1 : 0, bp::MovingLegsName(moving),
            clip.empty() ? std::string() : ", baseClip = " + clip);
        g.loggedOn = true;
        if (clip != g.clip) {
            for (auto& [asset, e] : g.entries) {
                e.known = false;  // the clip goes over the base again
                e.fileTried = false;
            }
        }
    }
    g.fileOn = on;
    g.moving = moving;
    g.clip = clip;
}

// The bones a learning compares: the spine and collars (the arms' ancestors up to the body's root), the arm and leg chains,
// the hips' ancestors, the body's root. Fingers, the face and twist bones may move in a still idle (a blink).
std::vector<int> FeedBones(Skeleton const& s) {
    std::vector<int> out;
    auto add = [&](int b) {
        if (b >= 0 && std::find(out.begin(), out.end(), b) == out.end()) out.push_back(b);
    };
    auto path = [&](int b) {
        for (int guard = 0; b >= 0 && guard < 64; b = (*s.parents)[static_cast<std::size_t>(b)], ++guard) {
            add(b);
            if (b == s.body) break;
        }
    };
    for (auto const& c : s.arms) {
        if (c) { path(c->upper); add(c->fore); add(c->hand); }
    }
    for (auto const& c : s.legs) {
        if (c) { path(c->upper); add(c->fore); add(c->hand); }
    }
    std::sort(out.begin(), out.end());
    return out;
}

std::vector<ik::Transform> Subset(bp::Base const& base, std::vector<int> const& bones) {
    std::vector<ik::Transform> out;
    out.reserve(bones.size());
    for (int b : bones) {
        out.push_back(base.relative[static_cast<std::size_t>(b)]);
    }
    return out;
}

// The clip's first frame's rotations over the mapped bones (tools/motion's generated stand for this skeleton).
std::string ApplyClip(Entry& e, Skeleton const& s) {
    if (g.clip.empty()) return {};
    char buffer[MAX_PATH] = {};
    std::filesystem::path root;
    if (GetEnvironmentVariableA("MEVR_MOTION_DIR", buffer, MAX_PATH) > 0) {
        root = buffer;
    } else {
        root = engine::SettingsFile().parent_path() / "motion";
    }
    std::filesystem::path const file = g.clip.ends_with(".json") ? std::filesystem::path(g.clip) : root / g.clip / (g.clip + ".mevrclip.json");
    std::ifstream in(file, std::ios::binary);
    if (!in) return std::format(" (no clip file {})", ini::Utf8(file));
    std::string const text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    std::string error;
    auto const parsed = json::Parse(text, &error);
    auto const clip = parsed ? ik::clip::Load(*parsed, &error) : std::nullopt;
    if (!clip || clip->clip.empty()) return " (the clip didn't load: " + error + ")";
    int found = 0;
    for (std::size_t k = 0; k < clip->bones.size() && k < clip->clip.front().locals.size(); ++k) {
        for (std::size_t i = 0; i < s.names->size(); ++i) {
            if (_stricmp((*s.names)[i].c_str(), clip->bones[k].c_str()) == 0 && e.base.valid[i] != 0 && (*s.parents)[i] >= 0) {
                e.base.relative[i].rotation = ik::Normalize(clip->clip.front().locals[k]);
                ++found;
                break;
            }
        }
    }
    return std::format(" + clip {} ({} of {} bones)", clip->name, found, clip->bones.size());
}

void Known(Entry& e, Skeleton const& s, std::string const& source) {
    e.known = true;
    e.source = source + ApplyClip(e, s);
    log::Info("body base: Shepard's body posed from its base pose ({}: {})", e.source, e.key.empty() ? "a mesh built at run time" : e.key);
}

void TryFile(Entry& e, Skeleton const& s) {
    if (e.fileTried) return;
    e.fileTried = true;
    if (e.key.empty()) return;
    std::ifstream in(FileFor(e.key), std::ios::binary);
    if (!in) return;
    std::string const text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (auto const base = bp::Parse(text, *s.names, *s.parents)) {
        e.base = *base;
        Known(e, s, "saved " + ini::Utf8(FileFor(e.key)));
    } else {
        log::Warn("body base: {} doesn't fit this skeleton: learning it again", ini::Utf8(FileFor(e.key)));
    }
}

void Save(Entry& e, Skeleton const& s) {
    if (e.key.empty()) return;
    std::error_code ec;
    std::filesystem::create_directories(Folder(), ec);
    std::filesystem::path const file = FileFor(e.key);
    std::filesystem::path tmp = file;
    tmp += ".tmp";
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        out << bp::Format(e.base, *s.names);
        if (!out) {
            log::Warn("body base: couldn't write {}", ini::Utf8(tmp));
            return;
        }
    }
    if (!MoveFileExW(tmp.c_str(), file.c_str(), MOVEFILE_REPLACE_EXISTING)) {
        log::Warn("body base: couldn't save {} (error {})", ini::Utf8(file), GetLastError());
    }
}

double Speed(ue3::Object* pawn) {
    if (pawn != nullptr) {
        if (auto const v = gVelocity.Read<ue3::Vector>(pawn)) {
            double const speed = std::hypot(static_cast<double>(v->x), static_cast<double>(v->y));
            if (std::isfinite(speed)) return speed;
        }
    }
    return std::numeric_limits<double>::quiet_NaN();
}

} // namespace

bool On() {
    ReadSettings();
    return g.console == Override::On || (g.console == Override::None && g.fileOn);
}

void Idle() {
    g.legs = std::numeric_limits<double>::quiet_NaN();
    g.lastApplied = false;
    g.lastWhy = "not driving";
}

void Fill(engine::bone_pose::Request& request, Skeleton const& s, Inputs const& in) {
    ++g.fills;
    g.lastApplied = false;
    if (!On()) {
        g.lastWhy = "off";
        return;
    }
    if (s.asset == 0 || s.names == nullptr || s.parents == nullptr || s.body < 0) {
        g.lastWhy = "no body bone";
        return;
    }
    Entry& e = g.entries[s.asset];
    if (e.groups.empty()) {
        bp::Skeleton sk;
        sk.names = *s.names;
        sk.parents = *s.parents;
        sk.body = s.body;
        sk.arms = s.arms;
        sk.legs = s.legs;
        sk.keep = s.keep;
        e.groups = bp::Classify(sk);
        e.feed = FeedBones(s);
        for (std::size_t i = 0; i < e.groups.size(); ++i) {
            if (e.groups[i] == bp::Group::Grip) e.gripFeed.push_back(static_cast<int>(i));
        }
        e.key = MeshKey(s.asset);
        if (e.groups.empty()) {
            log::Warn("body base: the skeleton couldn't be grouped: no base pose");
        } else {
            int counts[7] = {};
            for (bp::Group grp : e.groups) ++counts[static_cast<int>(grp)];
            log::Info("body base: skeleton {}: {} bones: root {}, hips {}, legs {}, upper {}, arms {}, grip {}, untouched {}",
                e.key.empty() ? "(built at run time)" : e.key, e.groups.size(), counts[1], counts[2], counts[3], counts[4], counts[5],
                counts[6], counts[0]);
        }
    }
    if (e.groups.size() != s.parents->size()) {
        g.lastWhy = "skeleton not grouped";
        return;
    }
    g.lastAsset = s.asset;
    TryFile(e, s);
    double const speed = Speed(in.pawn);
    g.lastSpeed = speed;
    bool const still = std::isfinite(speed) && speed < kStillSpeed;
    engine::bone_pose::BaseCapture const capture = engine::bone_pose::LatestBaseCapture();
    bool const fresh = capture.serial != e.lastSerial && capture.mesh == request.mesh && capture.base.relative.size() == e.groups.size();
    if (fresh) e.lastSerial = capture.serial;
    // Learning the standing frame: standing still, holstered, not crouched, first person, nothing held.
    bool const learnable = in.learnable && in.firstPerson && still && !in.crouched && in.weaponKey == 0 && !in.scene;
    if (!e.known) {
        if (!learnable) {
            e.learner.Reset();
            g.lastWhy = "learning: waiting for the player to stand still, holstered, not crouched";
            request.basePose.capture = false;
            return;
        }
        request.basePose.capture = true;
        g.lastWhy = "learning the standing frame";
        if (fresh) {
            ik::StillPose::State const st = e.learner.Feed(Subset(capture.base, e.feed), in.deltaSeconds);
            if (st == ik::StillPose::State::Still) {
                e.base = capture.base;
                Save(e, s);
                Known(e, s, std::format("learned from the idle, {} frames still", e.learner.StillFrames()));
                e.learner.Reset();
            } else if (st == ik::StillPose::State::TimedOut) {
                ++e.tries;
                log::Info("body base: the idle didn't hold still for {} s (try {}): learning again", kLearn.maxSeconds, e.tries);
                e.learner.Reset();
            }
        }
        if (!e.known) return;
    }
    // The grip with a weapon drawn: learned per weapon type standing still with it drawn.
    bool gripKnown = false;
    bp::Base const* gripBase = nullptr;
    if (in.weaponKey != 0) {
        Grip& grip = e.grips[in.weaponKey];
        if (!grip.known) {
            bool const gripLearnable = in.learnable && in.firstPerson && still && !in.crouched && !in.scene;
            if (e.gripLearning != in.weaponKey || !gripLearnable) {
                e.gripLearner.Reset();
                e.gripLearning = in.weaponKey;
            }
            if (gripLearnable) {
                request.basePose.capture = true;
                if (fresh && !e.gripFeed.empty()) {
                    ik::StillPose::State const st = e.gripLearner.Feed(Subset(capture.base, e.gripFeed), in.deltaSeconds);
                    if (st == ik::StillPose::State::Still) {
                        grip.known = true;
                        grip.base = capture.base;
                        log::Info("body base: the grip for weapon {:#x} learned ({} bones held in the hand)", in.weaponKey, e.gripFeed.size());
                        e.gripLearner.Reset();
                    } else if (st == ik::StillPose::State::TimedOut) {
                        e.gripLearner.Reset();
                    }
                }
            }
        }
        gripKnown = grip.known;
        gripBase = gripKnown ? &grip.base : nullptr;
    }
    bp::Weights w;
    w.upper = 1.0;
    w.grip = in.weaponKey == 0 || gripKnown ? 1.0 : 0.0;  // drawn without a learned grip: the animation's in the hand
    g.legs = bp::StepWeight(g.legs, bp::LegsWeight(std::isfinite(speed) ? speed : 0.0, g.moving), in.deltaSeconds);
    w.legs = g.legs;
    engine::bone_pose::BasePose& out = request.basePose;
    out.enabled = true;
    out.groups = e.groups;
    out.base = e.base;
    if (gripBase != nullptr) {
        for (int b : e.gripFeed) {
            std::size_t const i = static_cast<std::size_t>(b);
            out.base.relative[i] = gripBase->relative[i];
            out.base.valid[i] = gripBase->valid[i];
        }
    }
    out.weights = w;
    g.lastWeights = w;
    g.lastApplied = true;
    ++g.applied;
    g.lastWhy = in.weaponKey == 0 ? "applied" : gripKnown ? "applied (the learned grip)" : "applied (the animation's grip: not learned yet)";
}

std::string Command(std::string const& args) {
    std::istringstream words(args);
    std::string sub;
    words >> sub;
    if (sub == "on" || sub == "off" || sub == "auto") {
        g.console = sub == "on" ? Override::On : sub == "off" ? Override::Off : Override::None;
        return std::format("body base: {} for this session ({})", sub, On() ? "applied when known" : "off: the animation's pose");
    }
    if (sub == "legs") {
        std::string v;
        words >> v;
        if (v == "animation" || v == "base") {
            g.moving = v == "base" ? bp::MovingLegs::Base : bp::MovingLegs::Animation;
            g.settingsMs = GetTickCount64() + 3600 * 1000;  // the console's until the next launch (the file isn't read again)
            return std::string("body base: the legs while moving: ") + bp::MovingLegsName(g.moving);
        }
        return "mevr body base legs animation|base";
    }
    if (sub == "relearn") {
        for (auto& [asset, e] : g.entries) {
            e.known = false;
            e.fileTried = true;  // not the saved one
            e.grips.clear();
            e.learner.Reset();
        }
        return "body base: learning again (stand still, holstered)";
    }
    if (sub.empty() || sub == "status") {
        return "body base: " + StatusJson();
    }
    return "mevr body base [on|off|auto|status|relearn|legs animation|base]";
}

std::string StatusJson() {
    namespace tr = vr::test_request;
    std::string entries;
    for (auto const& [asset, e] : g.entries) {
        if (!entries.empty()) entries += ", ";
        entries += std::format("{{\"mesh\": {}, \"known\": {}, \"source\": {}, \"grips\": {}}}", tr::JsonString(e.key), e.known ? "true" : "false",
            tr::JsonString(e.source), e.grips.size());
    }
    auto const sample = engine::bone_pose::LatestBase();
    return std::format("{{\"on\": {}, \"movingLegs\": {}, \"clip\": {}, \"applied\": {}, \"why\": {}, \"speed\": {}, \"weights\": "
                       "{{\"upper\": {:.3f}, \"legs\": {:.3f}, \"grip\": {:.3f}}}, \"written\": {}, \"floorShift\": {}, \"bones\": {}, "
                       "\"meshes\": [{}]}}",
        On() ? "true" : "false", tr::JsonString(bp::MovingLegsName(g.moving)), tr::JsonString(g.clip), g.lastApplied ? "true" : "false",
        tr::JsonString(g.lastWhy), std::isfinite(g.lastSpeed) ? std::format("{:.1f}", g.lastSpeed) : std::string("null"), g.lastWeights.upper,
        g.lastWeights.legs, g.lastWeights.grip, sample ? sample->writes : 0, sample ? std::format("{:.2f}", sample->result.floorShift) : std::string("null"),
        sample ? sample->result.bones : 0, entries);
}

void LogStats() {
    if (g.fills == 0) return;
    auto const sample = engine::bone_pose::LatestBase();
    log::Info("body base: {} ({} of {} ticks applied), legs weight {:.2f}, speed {}, written {}{}", g.lastWhy, g.applied, g.fills,
        g.lastWeights.legs, std::isfinite(g.lastSpeed) ? std::format("{:.0f} u/s", g.lastSpeed) : std::string("unreadable"),
        sample ? sample->writes : 0, sample ? std::format(", {} bones, floor shift {:.1f} units", sample->result.bones, sample->result.floorShift) : std::string());
    g.fills = g.applied = 0;
}

void Shutdown() {
    g.entries.clear();
}

} // namespace mevr::game::body_base
