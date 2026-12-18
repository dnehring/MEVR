// SPDX-License-Identifier: MIT
#include "game/BodyBase.hpp"

#include "core/Ini.hpp"
#include "core/Json.hpp"
#include "core/Log.hpp"
#include "core/ik/BasePose.hpp"
#include "core/ik/Clip.hpp"
#include "core/ik/PoseGraft.hpp"
#include "core/ik/Stepping.hpp"
#include "core/vr/TestRequest.hpp"
#include "engine/BonePose.hpp"
#include "engine/GameAdapter.hpp"
#include "engine/SettingsFile.hpp"
#include "engine/Skeleton.hpp"
#include "game/Traversal.hpp"
#include "ue3/Handles.hpp"
#include "ue3/Runtime.hpp"

#include <Windows.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <format>
#include <fstream>
#include <limits>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

namespace mevr::game::body_base {
namespace {

namespace bp = ik::base_pose;

// The pawn's speed (engine/ReflectCheck's row: Engine.Actor.Velocity, every game; game/BodyFollow reads the same).
ue3::FieldRef gVelocity{"Engine.Actor", "Velocity", ue3::kEveryGame};
// The floor under a stepped foot (engine/ReflectCheck's rows: Engine.Actor.Trace and its parameters, every game; game/SceneAction
// traces the same way): world geometry and actors (a lift, a ship's deck), never a pawn.
ue3::FunctionRef gTrace{"Engine.Actor.Trace", ue3::kEveryGame};
ue3::ClassRef gPawnClass{"Engine.Pawn", ue3::kEveryGame};

constexpr bool kDefaultOn = true;  // [Body] basePose without the key: on, the owner's rule, measured on all three games (research/76 9.6)
constexpr double kStillSpeed = 5.0;  // units a second: learning only standing still
constexpr double kStepDropM = 0.15;  // the stepping legs: how far the body may come down for the feet's reach (research/79)
constexpr char kBuiltAtRunTime[] = "built-at-run-time";  // the saved frame of the last mesh built at run time (ME2's composite body)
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
    // The seat's frame (research/76 section 11): the hips and legs as the game sat him, taken at the cut down, per seat.
    bool seatKnown = false;
    std::uint32_t seatSerial = 0;
    bp::Base seat;
    // Until its own is learned (research/76 section 14): a saved base of this game that fits the skeleton, its rotations over
    // this mesh's own bone offsets (the first capture). ME2 builds Shepard's body at run time (never saved), and in a fight his
    // gun is drawn the whole time, so the idle it learns from may never come.
    bool borrowTried = false;
    bool borrowed = false;          // e.base is a borrowed one (learning goes on)
    std::optional<bp::Base> borrowing;  // parsed, waiting for this mesh's offsets
    std::string borrowFrom;
    // In a scene with no base of its own and none to borrow (a fresh install: ME2's Lazarus and ME3's Earth scenes come before the
    // first holstered stand; the night of 2026-12-05): one still frame of the scene's own pose, frozen as a provisional base (never
    // saved; learning goes on, `borrowed` set), so the game's idle stops playing on the chest (research/76, T55).
    ik::StillPose provisionalLearner{kLearn};
    bool provisional = false;
    // Immutable payload shared with engine/BonePose so steady-state ticks copy a shared_ptr instead of ~8 KB of vectors.
    std::uint64_t baseVersion = 0;
    std::shared_ptr<engine::bone_pose::BasePosePayload const> payload;
    std::uint64_t builtVersion = 0;
    std::uintptr_t payloadWeapon = 0;
    bool payloadGripKnown = false;
    bool payloadSeated = false;
    std::uint32_t payloadSeatSerial = 0;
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
    bool consoleMoving = false;  // the console set the legs while moving: the file isn't read for them again this launch
    std::string lastWhy = "not driving";
    bool lastApplied = false;
    bp::Weights lastWeights;
    std::uint64_t fills = 0;
    std::uint64_t applied = 0;
    bool loggedOn = false;
    bool traversalOn = true;      // `mevr body base traversal on|off` (off: the broken run)
    bool borrowOn = true;         // `mevr body base borrow on|off` (off: the broken run, research/76 section 14)
    bool provisionalOn = false;   // [Body] baseProvisional, or `mevr body base provisional on|off` (off: the scene's idle with no base)
    bool consoleProvisional = false;  // the console set it this session (the file is not read for it again)
    bool learnOn = true;          // `mevr body base learn on|off` (off, a test: a fresh install before its first holstered stand)
    bool lastTraversal = false;   // the last fill was a traversal move's (logged at each change)
    std::uint64_t traversalTicks = 0;
    std::uint64_t seatedTicks = 0;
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
        std::string const t = ini::Lower(ini::Trim(*v));
        if (t == "base") moving = bp::MovingLegs::Base;
        if (t == "steps") moving = bp::MovingLegs::Steps;
    }
    if (g.consoleMoving) moving = g.moving;
    // [Body] baseProvisional (0 without the key: a proposal, the owner's yes needed, research/119 section 5.1); the console's
    // `mevr body base provisional on|off` wins for the session.
    if (!g.consoleProvisional) {
        bool provisional = false;
        if (auto const v = ini::Get(loaded.file, "Body", "baseProvisional")) {
            std::string const t = ini::Lower(ini::Trim(*v));
            provisional = t == "1" || t == "on" || t == "true";
        }
        if (provisional != g.provisionalOn) {
            g.provisionalOn = provisional;
            log::Info("body base: [Body] baseProvisional = {}", provisional ? 1 : 0);
        }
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
    ++e.baseVersion;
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

// A saved base of this game (another mesh of the same skeleton) for a mesh with none: the first file whose bones fit (Parse's
// 90% rule), once per mesh.
void TryBorrow(Entry& e, Skeleton const& s) {
    if (e.borrowTried || !g.borrowOn) return;
    e.borrowTried = true;
    std::error_code ec;
    std::string const prefix = std::string(MEVR_GAME_NAME_A) + "-";
    std::vector<std::filesystem::path> files;
    for (auto const& item : std::filesystem::directory_iterator(Folder(), ec)) {
        std::string const name = ini::Utf8(item.path().filename());
        if (item.is_regular_file(ec) && name.starts_with(prefix) && name.ends_with(".pose")) files.push_back(item.path());
    }
    std::sort(files.begin(), files.end());  // the same choice every run
    if (e.key.empty()) {
        // A mesh built at run time: the last one learned first (ME2's composite body, research/76 section 14).
        std::filesystem::path const own = FileFor(kBuiltAtRunTime);
        auto const at = std::find(files.begin(), files.end(), own);
        if (at != files.end()) std::rotate(files.begin(), at, at + 1);
    }
    for (auto const& file : files) {
        std::ifstream in(file, std::ios::binary);
        if (!in) continue;
        std::string const text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        if (auto base = bp::Parse(text, *s.names, *s.parents)) {
            e.borrowing = std::move(*base);
            e.borrowFrom = ini::Utf8(file.filename());
            log::Info("body base: {} has no base of its own yet: borrowing {} (the same skeleton) until it is learned",
                e.key.empty() ? "a mesh built at run time" : e.key, e.borrowFrom);
            return;
        }
    }
    log::Info("body base: {} has no base of its own yet, and none of the {} saved {} bases in {} fits its skeleton",
        e.key.empty() ? "a mesh built at run time" : e.key, files.size(), MEVR_GAME_NAME_A, ini::Utf8(Folder()));
}

// The borrowed rotations over this mesh's own offsets and scales (a capture of its animated pose, each bone in its parent's frame).
bool TakeBorrowed(Entry& e, bp::Base const& own) {
    if (!e.borrowing || own.relative.size() != e.borrowing->relative.size()) return false;
    bp::Base out = own;
    int taken = 0;
    for (std::size_t i = 0; i < out.relative.size(); ++i) {
        if (e.borrowing->valid[i] != 0 && own.valid[i] != 0) {
            out.relative[i].rotation = e.borrowing->relative[i].rotation;
            ++taken;
        }
    }
    e.base = std::move(out);
    e.known = true;
    e.borrowed = true;
    ++e.baseVersion;
    e.source = std::format("borrowed from {} ({} bones' rotations over this mesh's own offsets) until its own is learned", e.borrowFrom, taken);
    e.borrowing.reset();
    log::Info("body base: Shepard's body posed from its base pose ({}: {})", e.source, e.key.empty() ? "a mesh built at run time" : e.key);
    return true;
}

void Save(Entry& e, Skeleton const& s) {
    std::error_code ec;
    std::filesystem::create_directories(Folder(), ec);
    // A mesh built at run time has another name each load: its frame is kept under one name, read back only as a borrowed base.
    std::filesystem::path const file = FileFor(e.key.empty() ? std::string(kBuiltAtRunTime) : e.key);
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

// The stepping legs (research/79): one stepper for the player's body, its floor traces cached by a 4-unit cell for a second.
namespace st = ik::stepping;
struct Steps {
    st::Stepper stepper;
    std::uint64_t lastMs = 0;  // the last tick it stepped (a gap past 0.3 s: the feet start under the hips again)
    std::uintptr_t mesh = 0;
    struct Cell {
        long long x = 0;
        long long y = 0;
        double fromZ = 0.0;
        std::optional<double> z;
        std::uint64_t ms = 0;
    };
    std::vector<Cell> cells;
    std::uint64_t traces = 0;  // since the last heartbeat
    std::uint64_t hits = 0;
    std::uint64_t misses = 0;
    std::uint64_t cached = 0;
    std::uint64_t inside = 0;  // traces that began inside something (answered at their start): no floor (research/79 6.4)
    int insideLines = 0;       // logged with what was hit, the first few per session
    std::uint64_t ticks = 0;
    std::uint64_t stepsAtBeat = 0;
    bool logged = false;
    std::string why = "off";
    double legLength = 0.0;
    double width = 0.0;
    // `mevr body base steps trace <s>`: each tick's inputs and feet to %LOCALAPPDATA%\MEVR\steps-trace-<stamp>.csv.
    std::FILE* trace = nullptr;
    std::uint64_t traceUntilMs = 0;
    std::uint64_t traceStartMs = 0;
    std::string tracePath;
    // The mesh's LocalToWorld at the last tick: the write comes before the game moves the mesh in the next frame, so the
    // planted feet go to the write in the frame the mesh will be drawn in (one tick's move on: research/79 section 6.4).
    bool havePrevious = false;
    ik::Affine previousToWorld;
    std::uint64_t predicted = 0;  // ticks sent through the predicted frame (since the last heartbeat)
    double reach = 0.0;           // the last tick's (units)
} gSteps;

// `drawn`: each ankle as the last write drew it (the previous tick's feet), in this tick's world; `origin`: the mesh's place.
void TraceRow(st::Inputs const& in, st::Output const& out, ik::Vec3 const& mid, std::array<ik::Vec3, 2> const& drawn, ik::Vec3 const& origin) {
    if (gSteps.trace == nullptr) return;
    std::uint64_t const now = GetTickCount64();
    if (now > gSteps.traceUntilMs) {
        std::fclose(gSteps.trace);
        gSteps.trace = nullptr;
        log::Info("body base: steps trace written: {}", gSteps.tracePath);
        return;
    }
    std::string row = std::format("{:.3f},{:.4f},{:.2f},{:.2f},{:.2f},{:.2f},{:.4f},{},{:.1f},{:.2f},{},{},{:.2f}", (now - gSteps.traceStartMs) / 1000.0,
        in.deltaSeconds, in.body.x, in.body.y, in.body.z, mid.z, in.yaw, st::ModeName(out.mode), out.speed, out.cadence, out.steps, out.resets,
        engine::bone_pose::LatestStepDrop());
    for (st::Foot const& f : out.feet) {
        row += std::format(",{},{:.2f},{:.2f},{:.2f},{:.2f},{:.3f},{:.3f},{:.2f},{:.2f},{:.2f}", st::PhaseName(f.phase), f.at.x, f.at.y, f.at.z,
            f.swing, f.yaw, f.pitch, f.to.x, f.to.y, f.to.z);
    }
    for (int side : {0, 1}) {
        ik::Vec3 const& d = drawn[static_cast<std::size_t>(side)];
        row += std::format(",{:.2f},{:.2f},{:.2f},{:.2f}", out.feet[static_cast<std::size_t>(side)].raise, d.x, d.y, d.z);
    }
    row += std::format(",{:.2f},{:.2f},{:.2f}", origin.x, origin.y, origin.z);
    row += '\n';
    std::fputs(row.c_str(), gSteps.trace);
}

std::string StartTrace(double seconds) {
    if (gSteps.trace != nullptr) std::fclose(gSteps.trace);
    gSteps.trace = nullptr;
    SYSTEMTIME t{};
    GetLocalTime(&t);
    wchar_t local[MAX_PATH] = {};
    std::filesystem::path folder = GetEnvironmentVariableW(L"LOCALAPPDATA", local, MAX_PATH) > 0
        ? std::filesystem::path(local) / L"MEVR" : engine::SettingsFile().parent_path();
    std::filesystem::path const file = folder /
        std::format("steps-trace-{:04}-{:02}-{:02}_{:02}-{:02}-{:02}.csv", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
    if (_wfopen_s(&gSteps.trace, file.c_str(), L"w") != 0 || gSteps.trace == nullptr) {
        gSteps.trace = nullptr;
        return "body base: can't write the steps trace";
    }
    std::fputs("t,dt,bodyX,bodyY,bodyZ,hipsZ,yaw,mode,speed,cadence,steps,resets,drop,"
               "lPhase,lX,lY,lZ,lSwing,lYaw,lPitch,lToX,lToY,lToZ,rPhase,rX,rY,rZ,rSwing,rYaw,rPitch,rToX,rToY,rToZ,"
               "lRaise,lDrawnX,lDrawnY,lDrawnZ,rRaise,rDrawnX,rDrawnY,rDrawnZ,meshX,meshY,meshZ\n",
        gSteps.trace);
    gSteps.traceStartMs = GetTickCount64();
    gSteps.traceUntilMs = gSteps.traceStartMs + static_cast<std::uint64_t>(std::clamp(seconds, 1.0, 600.0) * 1000.0);
    gSteps.tracePath = ini::Utf8(file);
    return "body base: tracing the steps to " + gSteps.tracePath;
}

std::optional<double> TraceFloor(ue3::Object* tracer, ik::Vec3 const& at) {
    ue3::Function* const fn = gTrace.Get();
    if (fn == nullptr || tracer == nullptr) return std::nullopt;
    ue3::Params p(ue3::runtime::Get(), fn);
    if (!p.Valid()) return std::nullopt;
    p.Set("TraceStart", ue3::Vector{static_cast<float>(at.x), static_cast<float>(at.y), static_cast<float>(at.z + 60.0)});
    p.Set("TraceEnd", ue3::Vector{static_cast<float>(at.x), static_cast<float>(at.y), static_cast<float>(at.z - 120.0)});
    p.SetBool("bTraceActors", true);
    if (!ue3::runtime::Call(tracer, fn, p)) return std::nullopt;
    ue3::Object* const hitActor = p.Return<ue3::Object*>().value_or(nullptr);
    if (hitActor == nullptr) return std::nullopt;
    if (ue3::Class* const pawn = gPawnClass.Get(); pawn != nullptr && ue3::runtime::Get().IsA(hitActor, pawn)) return std::nullopt;
    auto const hit = p.Get<ue3::Vector>("HitLocation");
    if (!hit) return std::nullopt;
    // A trace that began inside something answers its start (ME3's Citadel: 60 units over the floor beside the hips, the planted
    // foot kept there and the drawn ankle 70 cm up; research/79 section 6.4): not a floor under the foot.
    if (static_cast<double>(hit->z) >= at.z + 60.0 - 0.5) {
        ++gSteps.inside;
        if (gSteps.insideLines < 5) {
            ++gSteps.insideLines;
            log::Info("body base: steps: a floor trace at ({:.0f}, {:.0f}) began inside {}: no floor there (the body's instead)", at.x, at.y,
                ue3::runtime::FullName(hitActor));
        }
        return std::nullopt;
    }
    return std::optional<double>(hit->z);
}

std::optional<double> CachedFloor(ue3::Object* tracer, ik::Vec3 const& at) {
    std::uint64_t const now = GetTickCount64();
    long long const cx = static_cast<long long>(std::floor(at.x / 4.0));
    long long const cy = static_cast<long long>(std::floor(at.y / 4.0));
    for (Steps::Cell const& c : gSteps.cells) {
        if (c.x == cx && c.y == cy && now - c.ms < 1000 && std::abs(c.fromZ - at.z) < 30.0) {
            ++gSteps.cached;
            return c.z;
        }
    }
    std::optional<double> const z = TraceFloor(tracer, at);
    ++gSteps.traces;
    ++(z ? gSteps.hits : gSteps.misses);
    if (gSteps.cells.size() >= 64) {
        gSteps.cells.erase(std::min_element(gSteps.cells.begin(), gSteps.cells.end(),
            [](Steps::Cell const& a, Steps::Cell const& b) { return a.ms < b.ms; }));
    }
    gSteps.cells.push_back({cx, cy, at.z, z, now});
    return z;
}

double Flat(ik::Vec3 v) {
    return std::hypot(v.x, v.y);
}

std::string StepsJson() {
    namespace tr = vr::test_request;
    st::Output const& out = gSteps.stepper.Last();
    std::string feet;
    for (int side : {0, 1}) {
        st::Foot const& f = out.feet[static_cast<std::size_t>(side)];
        if (!feet.empty()) feet += ", ";
        feet += std::format("{{\"phase\": {}, \"at\": [{:.1f}, {:.1f}, {:.1f}], \"yawDeg\": {:.1f}, \"pitchDeg\": {:.1f}, \"steps\": {}}}",
            tr::JsonString(st::PhaseName(f.phase)), f.at.x, f.at.y, f.at.z, f.yaw * 57.29577951308232, f.pitch * 57.29577951308232,
            out.stepsBy[static_cast<std::size_t>(side)]);
    }
    return std::format("{{\"why\": {}, \"mode\": {}, \"speed\": {:.1f}, \"cadence\": {:.2f}, \"steps\": {}, \"resets\": {}, \"legLength\": "
                       "{:.1f}, \"width\": {:.1f}, \"drop\": {:.2f}, \"floorsRefused\": {}, \"feet\": [{}]}}",
        tr::JsonString(gSteps.why), tr::JsonString(st::ModeName(out.mode)), out.speed, out.cadence, out.steps, out.resets, gSteps.legLength,
        gSteps.width, engine::bone_pose::LatestStepDrop(), out.floorsRefused, feet);
}

} // namespace

bool On() {
    ReadSettings();
    return g.console == Override::On || (g.console == Override::None && g.fileOn);
}

bool TraversalBody() {
    return g.traversalOn && On() && traversal::FloorMoving();  // a vault, a climb, a ladder: not ME3's rolls
}

bool SteppingWanted() {
    return On() && g.moving == bp::MovingLegs::Steps;
}

void FillSteps(engine::bone_pose::Request& request, StepInputs const& in) {
    if (!SteppingWanted()) {
        gSteps.why = On() ? "off ([Body] baseMovingLegs " + std::string(bp::MovingLegsName(g.moving)) + ")" : "off (no base pose)";
        return;
    }
    if (!request.basePose.enabled) {
        gSteps.why = "waiting for the base pose (" + g.lastWhy + ")";
        return;
    }
    if (!in.legs[0] || !in.legs[1] || in.pawn == nullptr) {
        gSteps.why = "no leg chains";
        return;
    }
    for (engine::bone_pose::Leg const& leg : request.legs) {
        if (leg.enabled && (leg.stand || leg.seated)) {
            gSteps.why = leg.seated ? "a seat places the legs" : "a held scene stands the legs";
            return;
        }
    }
    std::uint64_t const now = GetTickCount64();
    std::uintptr_t const mesh = reinterpret_cast<std::uintptr_t>(request.mesh);
    // In the drawn world: the hips' midpoint, the facing across them, each foot's place at rest under its hip.
    ik::Vec3 const hipL = ik::TransformPoint(in.componentToWorld, in.hips[0]);
    ik::Vec3 const hipR = ik::TransformPoint(in.componentToWorld, in.hips[1]);
    ik::Vec3 const across = hipR - hipL;
    double const width = Flat(across);
    if (!(width > 1.0) || !std::isfinite(width)) {
        gSteps.why = "the hips are one point";
        return;
    }
    ik::Vec3 const forward{across.y / width, -across.x / width, 0.0};  // UE3: forward = right x up
    double const yaw = std::atan2(forward.y, forward.x);
    ik::Vec3 const mid = (hipL + hipR) * 0.5;
    double leg = 0.0;
    for (int side : {0, 1}) {
        leg += ik::Length(in.knees[side] - in.hips[side]) + ik::Length(in.ankles[side] - in.knees[side]);
    }
    double const scale = ik::Length(ik::TransformDirection(in.componentToWorld, {0.0, 0.0, 1.0}));
    double const legLength = 0.5 * leg * (std::isfinite(scale) && scale > 0.0 ? scale : 1.0);
    if (!(legLength > 1.0) || !std::isfinite(legLength)) {
        gSteps.why = "the legs have no length";
        return;
    }
    gSteps.legLength = legLength;
    gSteps.width = width;
    ue3::Object* const tracer = in.pawn;
    ik::Vec3 body{mid.x, mid.y, mid.z - legLength};
    body.z = CachedFloor(tracer, {mid.x, mid.y, mid.z - 0.5 * legLength}).value_or(body.z);
    st::Settings settings = gSteps.stepper.GetSettings();
    if (in.unitsPerMeter > 0.0 && std::abs(settings.unitsPerMeter - in.unitsPerMeter) > 1e-6) {
        settings.unitsPerMeter = in.unitsPerMeter;
        gSteps.stepper.SetSettings(settings);
    }
    st::Inputs si;
    si.deltaSeconds = in.deltaSeconds;
    si.body = body;
    si.yaw = yaw;
    si.rest = {ik::Vec3{0.0, -0.5 * width, 0.0}, ik::Vec3{0.0, 0.5 * width, 0.0}};
    si.legLength = legLength;
    si.floor = [tracer](ik::Vec3 at) { return CachedFloor(tracer, at); };
    si.reset = gSteps.mesh != mesh || gSteps.lastMs == 0 || now - gSteps.lastMs > 300;
    // The leg's reach across the floor (Inputs::reach): the base's legs stand straight, the body comes down at most
    // kStepDropM (engine/bone_pose StepDrop), so a foot planted farther out than this from under its hip leaves the ankle
    // in the air. The hips' height over the floor without this write's drop; the ankle about 8 cm over the sole.
    {
        double const dropNow = engine::bone_pose::LatestStepDrop() * (std::isfinite(scale) && scale > 0.0 ? scale : 1.0);
        double const hips = mid.z + (std::isfinite(dropNow) ? dropNow : 0.0) - body.z;
        double const vertical = (std::min)(legLength, hips - 0.08 * in.unitsPerMeter) - kStepDropM * in.unitsPerMeter;
        double const reachSq = 0.99 * legLength * 0.99 * legLength - vertical * vertical;
        si.reach = std::isfinite(reachSq) && reachSq > 0.0 && vertical > 0.0 ? std::sqrt(reachSq) : 0.0;
        gSteps.reach = si.reach;
    }
    st::Output const& out = gSteps.stepper.Step(si);
    gSteps.mesh = mesh;
    gSteps.lastMs = now;
    if (!out.valid) {
        gSteps.why = "the body's place isn't finite";
        return;
    }
    if (gSteps.trace != nullptr) {
        TraceRow(si, out, mid, {ik::TransformPoint(in.componentToWorld, in.ankles[0]), ik::TransformPoint(in.componentToWorld, in.ankles[1])},
            ik::TransformPoint(in.componentToWorld, {}));
    }
    ++gSteps.ticks;
    double const toComponent = ik::Length(ik::TransformDirection(in.worldToComponent, {0.0, 0.0, 1.0}));
    // The feet are fixed in the world, the goals in the mesh's frame: the write comes before the game moves the mesh in the
    // next frame (research/79 section 6.4), so they go through the frame the mesh moves to (its last tick's move repeated).
    bool const predictable = gSteps.havePrevious && !si.reset;
    ik::Affine const previous = gSteps.previousToWorld;
    gSteps.previousToWorld = in.componentToWorld;
    gSteps.havePrevious = true;
    double const maxMove = 0.5 * in.unitsPerMeter;
    constexpr double kMaxTurn = 20.0 * 3.14159265358979323846 / 180.0;
    auto const toMesh = [&](ik::Vec3 v, bool direction) {
        if (predictable) {
            if (auto const next = st::InNextFrame(previous, in.componentToWorld, in.worldToComponent, v, direction, maxMove, kMaxTurn)) {
                return *next;
            }
        }
        return direction ? ik::TransformDirection(in.worldToComponent, v) : ik::TransformPoint(in.worldToComponent, v);
    };
    gSteps.predicted += predictable ? 1 : 0;
    for (int side : {0, 1}) {
        st::Foot const& foot = out.feet[static_cast<std::size_t>(side)];
        engine::bone_pose::Leg& l = request.legs[static_cast<std::size_t>(side)];
        l = engine::bone_pose::Leg{};
        l.enabled = true;
        l.steps = true;
        l.chain = *in.legs[side];
        l.keys[0] = in.keys[side][0];
        l.keys[1] = in.keys[side][1];
        l.keys[2] = in.keys[side][2];
        l.ankle = toMesh(foot.at, false);
        l.footForward = ik::Normalize(toMesh({std::cos(foot.yaw), std::sin(foot.yaw), 0.0}, true), {1.0, 0.0, 0.0});
        l.footPitch = foot.pitch;
        l.stepRaise = foot.raise * (std::isfinite(toComponent) ? toComponent : 1.0);
        // The base's legs are straight: the body may come down this far for a foot ahead or behind (engine/bone_pose).
        l.stepDropMax = kStepDropM * in.unitsPerMeter * (std::isfinite(toComponent) ? toComponent : 1.0);
    }
    // The hips face the body, not the pawn: the body follower's "legs keep the run" (research/29) turns them to the pawn's
    // facing for the game's run animations; stepped feet follow the hips, so backing up became a sideways crab (ME2's explore
    // pawn turns toward the motion: the feet 98 degrees off it on the fake headset).
    request.torso.goal.legsWeight = 0.0;
    gSteps.why = std::string("stepping (") + st::ModeName(out.mode) + ")";
    if (!gSteps.logged) {
        gSteps.logged = true;
        log::Info("body base: the legs step ([Body] baseMovingLegs = steps, research/79): the feet planted where they land, a step when "
                  "the body has moved {:.0f} units from one (leg {:.0f} units, the hips {:.0f} units apart)",
            settings.balanceM * settings.unitsPerMeter, legLength, width);
    }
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
    double speed = Speed(in.pawn);
    if (in.sceneWalkSpeedUps > 0.0 && (!std::isfinite(speed) || in.sceneWalkSpeedUps > speed)) {
        speed = in.sceneWalkSpeedUps;
    }
    g.lastSpeed = speed;
    bool const still = std::isfinite(speed) && speed < kStillSpeed;
    engine::bone_pose::BaseCapture const capture = engine::bone_pose::LatestBaseCapture();
    bool const fresh = capture.serial != e.lastSerial && capture.mesh == request.mesh && capture.base.relative.size() == e.groups.size();
    if (fresh) e.lastSerial = capture.serial;
    // Learning the standing frame: standing still, holstered, not crouched, first person, nothing held.
    bool const learnable = in.learnable && in.firstPerson && still && !in.crouched && in.weaponKey == 0 && !in.scene && g.learnOn;
    // No base of its own yet: a saved one of the same skeleton, over this mesh's own offsets (research/76 section 14).
    if (!e.known) {
        TryBorrow(e, s);
        if (e.borrowing && fresh) TakeBorrowed(e, capture.base);
    }
    if (!e.known || e.borrowed) {
        if (!learnable) {
            e.learner.Reset();
            if (!e.known && !e.borrowing && in.scene && in.firstPerson && g.provisionalOn) {
                // Nothing saved or borrowable, and a scene: its own pose frozen once it holds still (or as it stands after the
                // learner's 3 s), until a base is learned.
                request.basePose.capture = true;
                g.lastWhy = "a scene with no base: freezing the scene's own pose";
                if (fresh) {
                    ik::StillPose::State const st = e.provisionalLearner.Feed(Subset(capture.base, e.feed), in.deltaSeconds);
                    if (st == ik::StillPose::State::Still || st == ik::StillPose::State::TimedOut) {
                        e.base = capture.base;
                        e.known = true;
                        e.borrowed = true;  // learning goes on; a learned base replaces it
                        e.provisional = true;
                        ++e.baseVersion;
                        e.provisionalLearner.Reset();
                        e.source = std::format("provisional: the scene's own pose frozen ({}; nothing saved or borrowable), until a base "
                            "is learned", st == ik::StillPose::State::Still ? "a still frame" : "the frame after 3 s");
                        log::Info("body base: Shepard's body posed from its base pose ({}: {})", e.source,
                            e.key.empty() ? "a mesh built at run time" : e.key);
                    }
                }
                if (!e.known) return;
            } else if (!e.known) {
                e.provisionalLearner.Reset();
                g.lastWhy = e.borrowing ? "borrowing a saved base: waiting for this mesh's offsets"
                                        : "learning: waiting for the player to stand still, holstered, not crouched";
                request.basePose.capture = e.borrowing.has_value();
                return;
            }
        } else {
            request.basePose.capture = true;
            if (!e.known) g.lastWhy = "learning the standing frame";
            if (fresh) {
                ik::StillPose::State const st = e.learner.Feed(Subset(capture.base, e.feed), in.deltaSeconds);
                if (st == ik::StillPose::State::Still) {
                    e.base = capture.base;
                    e.borrowed = false;
                    e.provisional = false;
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
                        ++e.baseVersion;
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
    // Through a traversal move the base's legs whatever the root motion's speed (ArmIk tucks them toward the pawn's floor).
    double const legsTarget = in.traversal ? 1.0 : bp::LegsWeight(std::isfinite(speed) ? speed : 0.0, g.moving);
    g.legs = bp::StepWeight(g.legs, legsTarget, in.deltaSeconds, in.traversal ? 20.0 : 4.0);
    w.legs = g.legs;
    if (in.traversal != g.lastTraversal) {
        g.lastTraversal = in.traversal;
        log::Info("body base: {}", in.traversal ? "a traversal move: the base body through it, the legs tucked toward the pawn's floor"
                                                 : "the traversal move is over");
    }
    if (in.traversal) ++g.traversalTicks;
    // The seat's frame (research/76 section 11): kept from the sit-down's pose; taken from the last call's at the cut down.
    if (in.seatCapture || (in.seatedBody && (!e.seatKnown || e.seatSerial != in.seatSerial))) request.basePose.capture = true;
    bool seated = false;
    if (in.seatedBody) {
        if (!e.seatKnown || e.seatSerial != in.seatSerial) {
            if (capture.mesh == request.mesh && capture.base.relative.size() == e.groups.size()) {
                e.seat = capture.base;
                e.seatKnown = true;
                e.seatSerial = in.seatSerial;
                ++e.baseVersion;
                log::Info("body base: seat {:#x}: the seat's place and height taken from where the game sat him (the call's pose {}); "
                          "the standing base over it, the legs sat by leg IK, never the game's sitting pose", in.seatSerial,
                    fresh ? "this tick" : "before");
            }
        }
        seated = e.seatKnown && e.seatSerial == in.seatSerial;
    }
    if (seated) {
        // The seat's place and height hold the body (rootPlace); the standing base everywhere else, never the game's sit; the legs
        // sit by leg IK (engine/bone_pose Leg::seated), not put on the floor here (research/76 section 12).
        w.legs = 1.0;
        w.rootPlace = 1.0;
        w.feetOnFloor = false;
        g.legs = 1.0;
        ++g.seatedTicks;
    } else if (in.seatedBody) {
        // Seated before the seat's frame is taken (its capture a call away): the hips where the animation seats him, the legs by leg
        // IK all the same, never lifted onto the standing base's feet.
        w.legs = 1.0;
        w.feetOnFloor = false;
        g.legs = 1.0;
    }
    if (!e.payload || e.builtVersion != e.baseVersion || e.payloadWeapon != in.weaponKey ||
        e.payloadGripKnown != gripKnown || e.payloadSeated != seated || (seated && e.payloadSeatSerial != e.seatSerial)) {
        auto built = std::make_shared<engine::bone_pose::BasePosePayload>();
        built->groups = e.groups;
        built->base = e.base;
        if (gripBase != nullptr) {
            for (int b : e.gripFeed) {
                std::size_t const i = static_cast<std::size_t>(b);
                built->base.relative[i] = gripBase->relative[i];
                built->base.valid[i] = gripBase->valid[i];
            }
        }
        if (seated) {
            bp::Base sat = bp::Seated(built->base, e.seat, e.groups);
            if (!sat.Empty()) built->base = std::move(sat);
        }
        e.payload = std::move(built);
        e.builtVersion = e.baseVersion;
        e.payloadWeapon = in.weaponKey;
        e.payloadGripKnown = gripKnown;
        e.payloadSeated = seated;
        e.payloadSeatSerial = e.seatSerial;
    }
    engine::bone_pose::BasePose& out = request.basePose;
    out.enabled = true;
    out.payload = e.payload;
    out.weights = w;
    g.lastWeights = w;
    g.lastApplied = true;
    ++g.applied;
    g.lastWhy = in.weaponKey == 0 ? "applied" : gripKnown ? "applied (the learned grip)" : "applied (the animation's grip: not learned yet)";
    if (seated) g.lastWhy += ", seated (the seat's place and height)";
    if (in.traversal) g.lastWhy += ", a traversal move";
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
        if (v == "animation" || v == "base" || v == "steps") {
            g.moving = v == "base" ? bp::MovingLegs::Base : v == "steps" ? bp::MovingLegs::Steps : bp::MovingLegs::Animation;
            // The console's until the next launch: the file's key isn't read for it again (the old way, a settings time in the
            // future, wrapped around in the unsigned age test and the file's value came back within 2 s).
            g.consoleMoving = true;
            gSteps.lastMs = 0;  // the feet start under the hips
            return std::string("body base: the legs while moving: ") + bp::MovingLegsName(g.moving);
        }
        return "mevr body base legs animation|base|steps";
    }
    if (sub == "steps") {
        std::string v;
        words >> v;
        if (v == "reset") {
            gSteps.lastMs = 0;
            return "body base: the stepping feet start under the hips again";
        }
        if (v == "trace") {
            double seconds = 10.0;
            words >> seconds;
            return StartTrace(seconds);
        }
        return "body base: steps " + StepsJson();
    }
    if (sub == "traversal") {
        std::string v;
        words >> v;
        if (v == "on" || v == "off") g.traversalOn = v == "on";
        return std::format("body base: through traversal moves: {}", g.traversalOn ? "the base body (the rule)" : "off (the broken run: the animation's body)");
    }
    if (sub == "borrow") {
        std::string v;
        words >> v;
        if (v == "on" || v == "off") {
            g.borrowOn = v == "on";
            for (auto& [asset, e] : g.entries) {
                if (!g.borrowOn && e.borrowed) {
                    e.known = false;  // its own when learned, else none (the broken run)
                    e.borrowed = false;
                }
                e.borrowTried = false;
                e.borrowing.reset();
            }
        }
        return std::format("body base: a mesh with no base of its own {}", g.borrowOn
            ? "borrows a saved one of the same skeleton until its own is learned (the rule)"
            : "has none until its own is learned (the broken run)");
    }
    if (sub == "learn") {
        std::string v;
        words >> v;
        if (v == "on" || v == "off") g.learnOn = v == "on";
        return std::format("body base: learning the standing frame {}", g.learnOn
            ? "on (the rule)" : "off (a test: with relearn, a fresh install before its first holstered stand)");
    }
    if (sub == "provisional") {
        std::string v;
        words >> v;
        if (v == "on" || v == "off") {
            g.provisionalOn = v == "on";
            g.consoleProvisional = true;
            for (auto& [asset, e] : g.entries) {
                if (!g.provisionalOn && e.provisional) {
                    e.known = false;  // the broken run: no base until one is learned
                    e.borrowed = false;
                    e.provisional = false;
                }
                e.provisionalLearner.Reset();
            }
        }
        return std::format("body base: a scene with no base saved or borrowable {}", g.provisionalOn
            ? "freezes the scene's own pose until one is learned ([Body] baseProvisional, a proposal)"
            : "plays the game's idle (the default)");
    }
    if (sub == "relearn") {
        for (auto& [asset, e] : g.entries) {
            e.known = false;
            e.fileTried = true;  // not the saved one
            e.borrowTried = true;  // nor a borrowed one
            e.borrowed = false;
            e.borrowing.reset();
            e.grips.clear();
            e.learner.Reset();
            e.provisional = false;
            e.provisionalLearner.Reset();
        }
        return "body base: learning again (stand still, holstered)";
    }
    if (sub.empty() || sub == "status") {
        return "body base: " + StatusJson();
    }
    return "mevr body base [on|off|auto|status|relearn|legs animation|base|steps|steps [reset]|traversal on|off|borrow on|off|provisional on|off|learn on|off]";
}

std::string StatusJson() {
    namespace tr = vr::test_request;
    std::string entries;
    for (auto const& [asset, e] : g.entries) {
        if (!entries.empty()) entries += ", ";
        entries += std::format("{{\"mesh\": {}, \"known\": {}, \"provisional\": {}, \"source\": {}, \"grips\": {}}}", tr::JsonString(e.key),
            e.known ? "true" : "false", e.provisional ? "true" : "false", tr::JsonString(e.source), e.grips.size());
    }
    auto const sample = engine::bone_pose::LatestBase();
    return std::format("{{\"on\": {}, \"movingLegs\": {}, \"clip\": {}, \"applied\": {}, \"why\": {}, \"speed\": {}, \"weights\": "
                       "{{\"upper\": {:.3f}, \"legs\": {:.3f}, \"grip\": {:.3f}}}, \"written\": {}, \"floorShift\": {}, \"bones\": {}, "
                       "\"meshes\": [{}], \"steps\": {}}}",
        On() ? "true" : "false", tr::JsonString(bp::MovingLegsName(g.moving)), tr::JsonString(g.clip), g.lastApplied ? "true" : "false",
        tr::JsonString(g.lastWhy), std::isfinite(g.lastSpeed) ? std::format("{:.1f}", g.lastSpeed) : std::string("null"), g.lastWeights.upper,
        g.lastWeights.legs, g.lastWeights.grip, sample ? sample->writes : 0, sample ? std::format("{:.2f}", sample->result.floorShift) : std::string("null"),
        sample ? sample->result.bones : 0, entries, StepsJson());
}

void LogStats() {
    if (g.fills == 0) return;
    auto const sample = engine::bone_pose::LatestBase();
    log::Info("body base: {} ({} of {} ticks applied{}{}), legs weight {:.2f}, speed {}, written {}{}", g.lastWhy, g.applied, g.fills,
        g.seatedTicks != 0 ? std::format(", {} seated", g.seatedTicks) : std::string(),
        g.traversalTicks != 0 ? std::format(", {} in a traversal move", g.traversalTicks) : std::string(), g.lastWeights.legs, std::isfinite(g.lastSpeed) ? std::format("{:.0f} u/s", g.lastSpeed) : std::string("unreadable"),
        sample ? sample->writes : 0, sample ? std::format(", {} bones, floor shift {:.1f} units", sample->result.bones, sample->result.floorShift) : std::string());
    g.fills = g.applied = 0;
    g.seatedTicks = g.traversalTicks = 0;
    if (g.moving == bp::MovingLegs::Steps) {
        st::Output const& out = gSteps.stepper.Last();
        log::Info("body base: steps: {}, {} ticks, speed {:.0f} u/s, cadence {:.2f}/s, {} steps since the last (left {}, right {}), {} "
                  "resets, floor traces {} ({} hit, {} missed, {} cached, {} begun inside something), {} floors past a step refused since the reset; the leg's reach {:.0f} units ({} lifts past it, "
                  "the stride {}shortened now); {} ticks' feet sent in the frame the mesh moves to",
            gSteps.why, gSteps.ticks, out.speed, out.cadence, out.steps - std::min(out.steps, gSteps.stepsAtBeat), out.stepsBy[0],
            out.stepsBy[1], out.resets, gSteps.traces, gSteps.hits, gSteps.misses, gSteps.cached, gSteps.inside, out.floorsRefused,
            gSteps.reach, out.reachLifts, out.reachShortened ? "" : "not ", gSteps.predicted);
        gSteps.stepsAtBeat = out.steps;
        gSteps.ticks = gSteps.traces = gSteps.hits = gSteps.misses = gSteps.cached = gSteps.inside = gSteps.predicted = 0;
    }
}

void Shutdown() {
    if (gSteps.trace != nullptr) {
        std::fclose(gSteps.trace);
        gSteps.trace = nullptr;
    }
    g.entries.clear();
}

} // namespace mevr::game::body_base
