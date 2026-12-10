// SPDX-License-Identifier: MIT
// The game's planar reflection captures held while the player is far from them (game/CaptureHold.hpp, research/128).
#include "game/CaptureHold.hpp"

#include "core/Log.hpp"
#include "core/vr/SettingsFile.hpp"
#include "engine/Engine.hpp"
#include "engine/SettingsFile.hpp"
#include "game/Player.hpp"
#include "ue3/Handles.hpp"
#include "ue3/Params.hpp"
#include "ue3/Runtime.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <format>
#include <optional>
#include <vector>

namespace mevr::game::capture_hold {
namespace {

constexpr int kSliceObjects = 20000;        // objects examined a tick: a pass over ~110k objects spreads over ~6 ticks
constexpr float kRescanSeconds = 3.0f;      // between passes (a streamed level's captures are found within this)
constexpr float kCheckSeconds = 0.25f;      // between distance checks while nothing is held (every tick while one is)
constexpr float kSettingsSeconds = 2.0f;    // between reads of the setting
constexpr float kReleaseShare = 0.8f;       // on again within this share of the hold distance (no flicker at the edge)
// The default per game (research/128 section 9), each on the owner's yes (2026-12-09) after its A/B: ME2's Freedom's Progress
// fight and ME3's prologue. ME1 off: its engine keeps its designers' MaxUpdateDist, so the hold found nothing to take there.
#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
constexpr float kDefaultHoldM = 100.0f;
#else
constexpr float kDefaultHoldM = 0.0f;
#endif
constexpr std::uint64_t kTemplateFlags = 0x200 | 0x400;  // ClassDefaultObject | ArchetypeObject

ue3::ClassRef gReflectClass{"Engine.SceneCaptureReflectComponent", ue3::kEveryGame};
ue3::FieldRef gEnabled{"Engine.SceneCaptureComponent", "bEnabled", ue3::kEveryGame};
ue3::FieldRef gOwner{"Engine.ActorComponent", "Owner", ue3::kEveryGame};
ue3::FunctionRef gSetEnabled{"Engine.SceneCaptureComponent.SetEnabled", ue3::kEveryGame};

struct Entry {
    ue3::Kept capture;
    bool held = false;        // switched off by this module
    float distanceM = -1.0f;  // at the last check; -1 unknown
};

std::vector<Entry> gEntries;  // the reflection captures the last complete pass found
std::vector<Entry> gPass;     // the running pass's finds
int gCursor = -1;             // next object index of the running pass; -1 between passes
float gSinceScan = kRescanSeconds;
float gSinceCheck = 0.0f;
float gSinceSettings = kSettingsSeconds;
float gHoldM = kDefaultHoldM;
bool gSettingsRead = false;
void const* gWorld = nullptr;
unsigned gHolds = 0;
unsigned gReleases = 0;

void ReadSettings() {
    std::wstring const path = engine::SettingsFile().wstring();
    if (path.empty()) return;
    float const before = gHoldM;
    gHoldM = static_cast<float>(static_cast<int>(
        vr::settings_file::Int(L"Performance", L"captureHoldM", static_cast<int>(kDefaultHoldM), path.c_str())));
    if (gHoldM < 0.0f) gHoldM = 0.0f;
    if (!gSettingsRead || before != gHoldM) {
        log::Info("capture hold: {} ([Performance] captureHoldM = {:.0f}; research/128)",
            gHoldM > 0.0f ? std::format("planar reflection captures farther than {:.0f} m from the player are off until within {:.0f} m",
                                gHoldM, gHoldM * kReleaseShare)
                          : std::string("off: the game's reflection captures render wherever the player is"),
            gHoldM);
    }
    gSettingsRead = true;
}

bool SetEnabled(ue3::Object* capture, bool on) {
    ue3::Function* const fn = gSetEnabled.Get();
    if (fn == nullptr) return false;
    ue3::Params p(ue3::runtime::Get(), fn);
    return p.SetBool("bEnable", on) && ue3::runtime::Call(capture, fn, p);
}

// Objects [begin, begin + kSliceObjects) of the pass; returns where it continues, `done` at the end.
int Slice(int begin, bool& done) {
    ue3::Reflection& r = ue3::runtime::Get();
    ue3::Class* const cls = gReflectClass.Get();
    int const count = r.ObjectCount();
    int const end = std::min(begin + kSliceObjects, count);
    done = end >= count;
    for (int i = begin; i < end && cls != nullptr; ++i) {
        ue3::Object* const o = r.ObjectAt(i);
        if (o == nullptr || r.ClassOf(o) != cls || (r.FlagsOf(o) & (kTemplateFlags | r.layout().pendingKillFlag)) != 0) {
            continue;
        }
        if (r.PathName(o).find("Default__") != std::string::npos) continue;  // a class default actor's own subobject
        gPass.push_back(Entry{ue3::Kept(o)});
    }
    return end;
}

// The pass's finds replace the list; a capture found again keeps its held mark.
void FinishPass() {
    for (Entry& found : gPass) {
        for (Entry const& old : gEntries) {
            if (old.capture.Raw() == found.capture.Raw() && old.capture.Live() != nullptr) {
                found.held = old.held;
                found.distanceM = old.distanceM;
            }
        }
    }
    gEntries.swap(gPass);
    gPass.clear();
}

std::optional<float> ViewerDistanceM(ue3::Object* capture) {
    ue3::Object* const owner = gOwner.Read<ue3::Object*>(capture).value_or(nullptr);
    if (owner == nullptr || !ue3::runtime::IsAlive(owner)) return std::nullopt;
    std::optional<ue3::Vector> const at = player::Location(owner);
    if (!at) return std::nullopt;
    ue3::Object* const controller = player::Controller();
    std::optional<float> best;
    auto consider = [&](ue3::Vector const& v) {
        float const dx = at->x - v.x, dy = at->y - v.y, dz = at->z - v.z;
        float const m = std::sqrt(dx * dx + dy * dy + dz * dz) / 100.0f;
        best = best ? std::min(*best, m) : m;
    };
    if (controller != nullptr) {
        if (ue3::Object* const camera = player::Camera(controller)) {
            if (auto const pov = player::CameraPov(camera); pov && pov->location != nullptr) consider(*pov->location);
        }
        if (ue3::Object* const pawn = player::Pawn(controller)) {
            if (auto const p = player::Location(pawn)) consider(*p);
        }
    }
    return best;
}

void Check() {
    ue3::Reflection& r = ue3::runtime::Get();
    for (Entry& e : gEntries) {
        ue3::Object* const c = e.capture.Live();
        if (c == nullptr) continue;
        std::optional<float> const d = ViewerDistanceM(c);
        if (!d) continue;  // no player or owner to measure from: leave it as it is
        e.distanceM = *d;
        if (!e.held && gHoldM > 0.0f && *d > gHoldM && gEnabled.ReadBool(c).value_or(false)) {
            if (SetEnabled(c, false)) {
                e.held = true;
                ++gHolds;
                log::Info("capture hold: {} off ({:.0f} m from the player, past {:.0f} m)", r.FullName(c), *d, gHoldM);
            }
        } else if (e.held && (gHoldM <= 0.0f || *d < gHoldM * kReleaseShare)) {
            if (SetEnabled(c, true)) {
                e.held = false;
                ++gReleases;
                log::Info("capture hold: {} on again ({:.0f} m from the player)", r.FullName(c), *d);
            }
        }
    }
}

} // namespace

void Tick(float deltaSeconds) {
    if (!ue3::runtime::Up()) return;
    gSinceSettings += deltaSeconds;
    if (gSinceSettings >= kSettingsSeconds) {
        gSinceSettings = 0.0f;
        ReadSettings();
    }
    void const* const world = engine::World();
    if (world != gWorld) {  // a new map: its captures are new objects
        gWorld = world;
        gEntries.clear();
        gPass.clear();
        gCursor = -1;
        gSinceScan = kRescanSeconds;
    }
    if (world == nullptr) return;
    bool const anyHeld = std::any_of(gEntries.begin(), gEntries.end(), [](Entry const& e) { return e.held; });
    if (gHoldM <= 0.0f && !anyHeld) return;  // off, and nothing to give back
    if (gCursor < 0) {
        gSinceScan += deltaSeconds;
        if (gSinceScan >= kRescanSeconds) {
            gSinceScan = 0.0f;
            gCursor = 0;
            gPass.clear();
        }
    }
    if (gCursor >= 0) {
        bool done = false;
        gCursor = Slice(gCursor, done);
        if (done) {
            gCursor = -1;
            FinishPass();
        }
    }
    // While one is held, every tick: a teleport into its room (ME2's Illusive Man call is a jump of 332 m) switches it on in the
    // tick the player arrives (or the next, depending on where the move falls in the tick), so its floor shows its last picture
    // for a frame or two at most [verify, research/128 section 9]. A few captures' distances a tick; nothing held, four times a
    // second is enough to catch one going far.
    gSinceCheck += deltaSeconds;
    if (anyHeld || gSinceCheck >= kCheckSeconds) {
        gSinceCheck = 0.0f;
        Check();
    }
}

std::string Status() {
    ue3::Reflection& r = ue3::runtime::Get();
    std::string out = std::format("capture hold: [Performance] captureHoldM = {:.0f}{}; {} reflection captures; {} holds, {} releases",
        gHoldM, gHoldM > 0.0f ? "" : " (off)", gEntries.size(), gHolds, gReleases);
    for (Entry const& e : gEntries) {
        ue3::Object* const c = e.capture.Live();
        if (c == nullptr) continue;
        out += std::format("\n  {}: {}, {:.0f} m, enabled {}", r.FullName(c), e.held ? "held off" : "untouched", e.distanceM,
            gEnabled.ReadBool(c).value_or(false) ? 1 : 0);
    }
    return out;
}

void ReleaseAll() {
    for (Entry& e : gEntries) {
        ue3::Object* const c = e.capture.Live();
        if (e.held && c != nullptr && SetEnabled(c, true)) {
            e.held = false;
            ++gReleases;
        }
    }
}

void Shutdown() {
    gEntries.clear();
    gPass.clear();
    gCursor = -1;
    gSinceScan = kRescanSeconds;
    gSinceCheck = 0.0f;
    gSinceSettings = kSettingsSeconds;
    gHoldM = kDefaultHoldM;
    gSettingsRead = false;
    gWorld = nullptr;
    gHolds = gReleases = 0;
}

} // namespace mevr::game::capture_hold
