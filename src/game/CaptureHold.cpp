// SPDX-License-Identifier: MIT
// The game's planar reflection captures held while the player is far from them (game/CaptureHold.hpp, research/128).
#include "game/CaptureHold.hpp"

#include "core/Log.hpp"
#include "core/WriteJournal.hpp"
#include "core/vr/SettingsFile.hpp"
#include "engine/Engine.hpp"
#include "engine/SettingsFile.hpp"
#include "game/Player.hpp"
#include "ue3/Handles.hpp"
#include "ue3/Params.hpp"
#include "ue3/Runtime.hpp"

#include <algorithm>
#include <array>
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
// `[Performance] planarReflections` (per game; game/CaptureHold.hpp): 0 on ME1 (the owner, 2026-12-11: the Citadel's floors
// reflected differently in each eye, as the shadows did), the game's own on ME2 and ME3.
#if defined(MEVR_GAME_LE1)
constexpr int kDefaultReflections = 0;
#else
constexpr int kDefaultReflections = 1;
#endif
constexpr float kBlankViewDistance = 1.0f;  // uu: the capture draws nothing nearer than 1 cm, so only its clear colour

ue3::ClassRef gReflectClass{"Engine.SceneCaptureReflectComponent", ue3::kEveryGame};
ue3::FieldRef gEnabled{"Engine.SceneCaptureComponent", "bEnabled", ue3::kEveryGame};
ue3::FieldRef gClearColor{"Engine.SceneCaptureComponent", "ClearColor", ue3::kEveryGame};
ue3::FieldRef gViewDistance{"Engine.SceneCaptureComponent", "MaxViewDistanceOverride", ue3::kEveryGame};
ue3::FieldRef gFrameRate{"Engine.SceneCaptureComponent", "FrameRate", ue3::kEveryGame};
ue3::FieldRef gMaxUpdateDist{"Engine.SceneCaptureComponent", "MaxUpdateDist", ue3::kEveryGame};
ue3::FieldRef gSkipUsers{"Engine.SceneCaptureComponent", "bSkipUpdateIfTextureUsersOccluded", ue3::kEveryGame};
ue3::FieldRef gSkipOwner{"Engine.SceneCaptureComponent", "bSkipUpdateIfOwnerOccluded", ue3::kEveryGame};
ue3::FieldRef gTextureTarget{"Engine.SceneCaptureReflectComponent", "TextureTarget", ue3::kEveryGame};
ue3::FieldRef gTextureResource{"Engine.Texture", "Resource", ue3::kEveryGame};
ue3::FieldRef gTargetSizeX{"Engine.TextureRenderTarget2D", "SizeX", ue3::kEveryGame};
ue3::FieldRef gTargetSizeY{"Engine.TextureRenderTarget2D", "SizeY", ue3::kEveryGame};
ue3::FieldRef gTargetClear{"Engine.TextureRenderTarget2D", "ClearColor", ue3::kEveryGame};
ue3::FieldRef gOwner{"Engine.ActorComponent", "Owner", ue3::kEveryGame};
ue3::FunctionRef gSetEnabled{"Engine.SceneCaptureComponent.SetEnabled", ue3::kEveryGame};
ue3::FunctionRef gSetFrameRate{"Engine.SceneCaptureComponent.SetFrameRate", ue3::kEveryGame};

enum class Blank { None, Black };  // planarReflections = 0: the capture renders only black, for good

// What a blank changes on a capture, read before and put back after.
struct Look {
    std::uint32_t clearColor = 0;   // the component's FColor (B, G, R, A in memory)
    float viewDistance = 0.0f;      // MaxViewDistanceOverride
    float maxUpdateDist = 0.0f;     // no update past this from the view (0: none)
    bool skipUsers = false;         // no update while the texture's users (its floor) weren't drawn
    bool skipOwner = false;
    std::array<float, 4> targetClear{};  // the render target's own FLinearColor (UE3's default is green)
    bool haveTarget = false;
};

struct Entry {
    ue3::Kept capture;
    bool held = false;        // switched off by this module
    float distanceM = -1.0f;  // at the last check; -1 unknown
    Blank blank = Blank::None;
    Look game;                 // the game's, put back when reflections are on again
    bool wasEnabled = false;    // on (or held off by the distance) when blanked: switched on again after
};

std::vector<Entry> gEntries;  // the reflection captures the last complete pass found
std::vector<Entry> gPass;     // the running pass's finds
int gCursor = -1;             // next object index of the running pass; -1 between passes
float gSinceScan = kRescanSeconds;
float gSinceCheck = 0.0f;
float gSinceSettings = kSettingsSeconds;
float gHoldM = kDefaultHoldM;
bool gReflections = kDefaultReflections != 0;
bool gSettingsRead = false;
unsigned gBlanked = 0;
void const* gWorld = nullptr;
unsigned gHolds = 0;
unsigned gReleases = 0;
BlankedPublisher gPublishBlanked = nullptr;
std::vector<vr::scene_capture::BlankedTarget> gPublishedBlanked;
ue3::Object* Target(ue3::Object* capture);

bool SameBlanked(vr::scene_capture::BlankedTarget const& a, vr::scene_capture::BlankedTarget const& b) {
    return a.target == b.target && a.resource == b.resource && a.width == b.width && a.height == b.height && a.alpha == b.alpha;
}

void PublishBlanked() {
    if (gPublishBlanked == nullptr) return;
    std::vector<vr::scene_capture::BlankedTarget> next;
    if (!gReflections) {
        for (Entry const& e : gEntries) {
            if (e.blank != Blank::Black) continue;
            ue3::Object* const c = e.capture.Live();
            ue3::Object* const t = c != nullptr ? Target(c) : nullptr;
            if (t == nullptr) continue;
            std::int32_t const w = gTargetSizeX.Read<std::int32_t>(t).value_or(0);
            std::int32_t const h = gTargetSizeY.Read<std::int32_t>(t).value_or(0);
            if (w <= 0 || h <= 0) continue;
            vr::scene_capture::BlankedTarget item;
            item.target = reinterpret_cast<std::uint64_t>(t);
            item.resource = gTextureResource.Read<std::uint64_t>(t).value_or(0);
            item.width = static_cast<std::uint32_t>(w);
            item.height = static_cast<std::uint32_t>(h);
            item.alpha = e.game.haveTarget ? e.game.targetClear[3] : 1.0f;
            next.push_back(item);
        }
    }
    if (next.size() == gPublishedBlanked.size() &&
        std::equal(next.begin(), next.end(), gPublishedBlanked.begin(), SameBlanked)) {
        return;
    }
    gPublishedBlanked = std::move(next);
    gPublishBlanked(gPublishedBlanked.data(), static_cast<std::uint32_t>(gPublishedBlanked.size()));
}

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
    bool const reflectionsBefore = gReflections;
    gReflections = vr::settings_file::Int(L"Performance", L"planarReflections", kDefaultReflections, path.c_str()) != 0;
    if (!gSettingsRead || reflectionsBefore != gReflections) {
        log::Info("capture hold: planar reflections {} ([Performance] planarReflections = {})",
            gReflections ? "the game's own" : "off: every reflection capture renders only black (its floor adds nothing)",
            gReflections ? 1 : 0);
    }
    gSettingsRead = true;
}

bool SetEnabled(ue3::Object* capture, bool on) {
    ue3::Function* const fn = gSetEnabled.Get();
    if (fn == nullptr) return false;
    ue3::Params p(ue3::runtime::Get(), fn);
    return p.SetBool("bEnable", on) && ue3::runtime::Call(capture, fn, p);
}

// SetFrameRate at its own rate: the engine re-attaches the capture, so a written field reaches its probe (research/47).
bool Reattach(ue3::Object* capture) {
    ue3::Function* const fn = gSetFrameRate.Get();
    if (fn == nullptr) return false;
    ue3::Params p(ue3::runtime::Get(), fn);
    return p.Set("NewFrameRate", gFrameRate.Read<float>(capture).value_or(30.0f)) && ue3::runtime::Call(capture, fn, p);
}

// The capture's render target (its floor's texture), when it has a live one.
ue3::Object* Target(ue3::Object* capture) {
    ue3::Object* const target = gTextureTarget.Read<ue3::Object*>(capture).value_or(nullptr);
    return target != nullptr && ue3::runtime::IsAlive(target) ? target : nullptr;
}

std::optional<Look> ReadLook(ue3::Object* capture) {
    std::uint32_t const* const color = gClearColor.In<std::uint32_t>(capture);
    float const* const distance = gViewDistance.In<float>(capture);
    float const* const maxUpdate = gMaxUpdateDist.In<float>(capture);
    std::optional<bool> const skipUsers = gSkipUsers.ReadBool(capture);
    std::optional<bool> const skipOwner = gSkipOwner.ReadBool(capture);
    if (color == nullptr || distance == nullptr || maxUpdate == nullptr || !skipUsers || !skipOwner) return std::nullopt;
    Look look{*color, *distance, *maxUpdate, *skipUsers, *skipOwner};
    if (ue3::Object* const target = Target(capture)) {
        if (auto const* const clear = gTargetClear.In<std::array<float, 4>>(target)) {
            look.targetClear = *clear;
            look.haveTarget = true;
        }
    }
    return look;
}

bool WriteLook(ue3::Object* capture, Look const& look) {
    auto* const color = gClearColor.In<std::uint32_t>(capture);
    auto* const distance = gViewDistance.In<float>(capture);
    auto* const maxUpdate = gMaxUpdateDist.In<float>(capture);
    if (color == nullptr || distance == nullptr || maxUpdate == nullptr) return false;
    *color = look.clearColor;
    write_journal::Wrote("CaptureHold.clearColor", color, sizeof(*color));
    *distance = look.viewDistance;
    write_journal::Wrote("CaptureHold.viewDistance", distance, sizeof(*distance));
    *maxUpdate = look.maxUpdateDist;
    write_journal::Wrote("CaptureHold.maxUpdateDist", maxUpdate, sizeof(*maxUpdate));
    gSkipUsers.WriteBool(capture, look.skipUsers);
    gSkipOwner.WriteBool(capture, look.skipOwner);
    write_journal::Wrote("CaptureHold.skips", capture, 0);
    if (look.haveTarget) {
        if (ue3::Object* const target = Target(capture)) {
            if (auto* const clear = gTargetClear.In<std::array<float, 4>>(target)) {
                *clear = look.targetClear;
                write_journal::Wrote("CaptureHold.targetClear", clear, sizeof(*clear));
            }
        }
    }
    return true;
}

// The game's look turned black: no colour in either clear (each alpha kept), nothing drawn past 1 cm, and no MaxUpdateDist,
// so whenever the engine renders the capture it renders black. The skip while its floor isn't drawn stays the game's: the
// capture renders (an empty, cheap picture) only while its floor is in view, which is the only time the picture shows.
Look BlackLook(Look look) {
    look.clearColor &= 0xFF000000u;  // FColor: B, G, R, A in memory
    look.viewDistance = kBlankViewDistance;
    look.maxUpdateDist = 0.0f;
    look.targetClear = {0.0f, 0.0f, 0.0f, look.targetClear[3]};
    return look;
}

// planarReflections = 0: the capture stays on with the black look, so the texture its floor samples holds black and adds no
// reflection. It is never switched off: the 2026-12-11 runs switched captures off a quarter second after the black look, and
// one that had not rendered by then (its floor out of view) kept the render target's first clear, UE3's default green, on its
// floor for good. A slower rate would not hold either: Halcyon's REFLRATE puts every reflection capture back to 1000 a second.
void BlankStep(Entry& e, ue3::Object* c) {
    if (e.blank != Blank::None) return;
    std::optional<Look> const game = ReadLook(c);
    if (!game) return;
    e.game = *game;
    e.wasEnabled = e.held || gEnabled.ReadBool(c).value_or(false);
    e.held = false;  // the blank owns it now; the distance hold resumes when reflections are on again
    if (!WriteLook(c, BlackLook(e.game))) return;
    bool const attached = gEnabled.ReadBool(c).value_or(false) ? Reattach(c) : SetEnabled(c, true);
    if (!attached) {
        WriteLook(c, e.game);
        return;
    }
    e.blank = Blank::Black;
    ++gBlanked;
    log::Info("capture hold: {} renders black (planarReflections = 0)", ue3::runtime::Get().FullName(c));
}

// Reflections on again: the game's clear colour and view distance back, and the capture on if it was.
void Unblank(Entry& e, ue3::Object* c) {
    if (e.blank == Blank::None) return;
    WriteLook(c, e.game);
    if (e.wasEnabled) {
        Reattach(c);  // it is on already: a re-attach takes the game's look to its probe, and it renders the world at once
    } else {
        SetEnabled(c, false);
    }
    e.blank = Blank::None;
    log::Info("capture hold: {} has its reflection again", ue3::runtime::Get().FullName(c));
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
                found = old;  // the same live capture: its held mark, distance and blank state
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
        if (c == nullptr || e.blank != Blank::None) continue;  // a blanked capture is planarReflections' (BlankAll)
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

// Every tick: planarReflections = 0 blanks each capture the passes found; = 1 gives the blanked ones back.
void BlankAll() {
    for (Entry& e : gEntries) {
        ue3::Object* const c = e.capture.Live();
        if (c == nullptr) continue;
        if (!gReflections) {
            BlankStep(e, c);
        } else {
            Unblank(e, c);
        }
    }
}

} // namespace

void Tick(float deltaSeconds, BlankedPublisher publishBlanked) {
    gPublishBlanked = publishBlanked;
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
        PublishBlanked();
    }
    if (world == nullptr) return;
    bool const anyHeld = std::any_of(gEntries.begin(), gEntries.end(), [](Entry const& e) { return e.held; });
    bool const anyBlank = std::any_of(gEntries.begin(), gEntries.end(), [](Entry const& e) { return e.blank != Blank::None; });
    if (gHoldM <= 0.0f && gReflections && !anyHeld && !anyBlank) {
        PublishBlanked();
        return;  // off, and nothing to give back
    }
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
    if (!gReflections || anyBlank) BlankAll();
    PublishBlanked();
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
    std::string out = std::format("capture hold: [Performance] captureHoldM = {:.0f}{}, planarReflections = {}; {} reflection captures; "
        "{} holds, {} releases, {} blanked",
        gHoldM, gHoldM > 0.0f ? "" : " (off)", gReflections ? 1 : 0, gEntries.size(), gHolds, gReleases, gBlanked);
    for (Entry const& e : gEntries) {
        ue3::Object* const c = e.capture.Live();
        if (c == nullptr) continue;
        char const* const state = e.blank == Blank::Black ? "black" :
                                  e.held ? "held off" : "untouched";
        out += std::format("\n  {}: {}, {:.0f} m, enabled {}", r.FullName(c), state, e.distanceM,
            gEnabled.ReadBool(c).value_or(false) ? 1 : 0);
    }
    return out;
}

void ReleaseAll() {
    for (Entry& e : gEntries) {
        ue3::Object* const c = e.capture.Live();
        if (c == nullptr) continue;
        Unblank(e, c);
        if (e.held && SetEnabled(c, true)) {
            e.held = false;
            ++gReleases;
        }
    }
    PublishBlanked();
}

void Shutdown(bool exiting) {
    if (!exiting && ue3::runtime::Up()) {
        ReleaseAll();
    }
    if (gPublishBlanked != nullptr && !gPublishedBlanked.empty()) {
        gPublishBlanked(nullptr, 0);
    }
    gPublishedBlanked.clear();
    gPublishBlanked = nullptr;
    gEntries.clear();
    gPass.clear();
    gCursor = -1;
    gSinceScan = kRescanSeconds;
    gSinceCheck = 0.0f;
    gSinceSettings = kSettingsSeconds;
    gHoldM = kDefaultHoldM;
    gReflections = kDefaultReflections != 0;
    gSettingsRead = false;
    gWorld = nullptr;
    gHolds = gReleases = gBlanked = 0;
}

} // namespace mevr::game::capture_hold
