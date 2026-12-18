// SPDX-License-Identifier: MIT
#include "game/ScriptedCover.hpp"

#include "core/Ini.hpp"
#include "core/Log.hpp"
#include "core/WriteJournal.hpp"
#include "core/vr/Controllers.hpp"
#include "core/vr/ScriptedCover.hpp"
#include "engine/CallFunction.hpp"
#include "engine/Engine.hpp"
#include "engine/GameAdapter.hpp"
#include "engine/SettingsFile.hpp"
#include "engine/XrToUnreal.hpp"
#include "game/Player.hpp"
#include "game/Posture.hpp"
#include "game/ViewAnchor.hpp"
#include "ue3/Handles.hpp"
#include "ue3/Params.hpp"
#include "ue3/Runtime.hpp"

#include <Windows.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <format>
#include <optional>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

namespace mevr::game::scripted_cover {
namespace {

namespace sc = vr::scripted_cover;

// ---- Names (our reflection layer; rows in engine/ReflectCheck) ----------------------------------------------------------
ue3::FunctionRef gIsInCoverFn{"SFXGame.BioPawn.IsInCover", ue3::kEveryGame};
ue3::ClassRef gSequenceOpClass{"Engine.SequenceOp", ue3::kEveryGame};
ue3::ClassRef gCoverLinkClass{"Engine.CoverLink", ue3::kEveryGame};
ue3::ClassRef gControllerClass{"Engine.Controller", ue3::kEveryGame};
ue3::FieldRef gOutputLinks{"Engine.SequenceOp", "OutputLinks", ue3::kEveryGame};
ue3::FieldRef gImpulse{gOutputLinks, "bHasImpulse"};
ue3::FieldRef gTargets{"Engine.SequenceAction", "Targets", ue3::kEveryGame};
ue3::FieldRef gCheckPawn{"SFXGame.SFXSeqAct_IsPawnInCover", "oTargetActor", ue3::kEveryGame};
ue3::FieldRef gControllerPawn{"Engine.Controller", "Pawn", ue3::kEveryGame};
ue3::FieldRef gLocation{"Engine.Actor", "Location", ue3::kEveryGame};
ue3::FieldRef gCrouched{"Engine.Pawn", "bIsCrouched", ue3::kEveryGame};
ue3::FieldRef gWorldInfo{"Engine.Actor", "WorldInfo", ue3::kEveryGame};
ue3::FieldRef gCoverList{"Engine.WorldInfo", "CoverList", ue3::kEveryGame};
ue3::FieldRef gNextCoverLink{"Engine.CoverLink", "NextCoverLink", ue3::kEveryGame};
ue3::FieldRef gLinkSlots{"Engine.CoverLink", "Slots", ue3::kEveryGame};
ue3::FieldRef gSlotType{gLinkSlots, "CoverType"};
ue3::FieldRef gSlotEnabled{gLinkSlots, "bEnabled"};
ue3::FunctionRef gSlotLocationFn{"Engine.CoverLink.GetSlotLocation", ue3::kEveryGame};
ue3::FunctionRef gSlotRotationFn{"Engine.CoverLink.GetSlotRotation", ue3::kEveryGame};
#if !defined(MEVR_GAME_LE1)
// A script's cover entry for the player (lane BETA5; engine/GameAdapter.hpp kCoverEntryFunction): the game's own entry, the
// question inside it answered, and its CovInfo (which link and slot, for the log). `mevr cover scripted entry` calls the
// controller's AcquireCover itself (both games' public entry, as SFXSeqAct_ForcePlayerIntoCover does).
ue3::FunctionRef gEntryFn{engine::adapter::kCoverEntryFunction, ue3::kEveryGame};
ue3::FunctionRef gEntryGateFn{engine::adapter::kCoverEntryGate, ue3::kEveryGame};
ue3::FieldRef gEntryCovInfo{gEntryFn, "CovInfo"};
ue3::FieldRef gEntryLink{gEntryCovInfo, "Link"};
ue3::FieldRef gEntryLeft{gEntryCovInfo, "LtSlotIdx"};
ue3::FieldRef gEntryRight{gEntryCovInfo, "RtSlotIdx"};
ue3::FieldRef gEntryPct{gEntryCovInfo, "LtToRtPct"};
ue3::FunctionRef gAcquireFn{"SFXGame.BioPlayerController.AcquireCover", ue3::kEveryGame};
ue3::FieldRef gAcquireCovInfo{gAcquireFn, "CovInfo"};
ue3::FieldRef gAcquireLocation{gAcquireCovInfo, "Location"};
ue3::FieldRef gAcquireNormal{gAcquireCovInfo, "Normal"};
ue3::FieldRef gAcquireLink{gAcquireCovInfo, "Link"};
ue3::FieldRef gAcquireLeft{gAcquireCovInfo, "LtSlotIdx"};
ue3::FieldRef gAcquireRight{gAcquireCovInfo, "RtSlotIdx"};
ue3::FieldRef gAcquirePct{gAcquireCovInfo, "LtToRtPct"};
#endif

// ---- Settings ------------------------------------------------------------------------------------------------------------
bool gOn = true;                  // [Cover] scripted
bool gFromEyes = true;            // [Cover] scriptedFrom = eyes (the default) | body
bool gSkipTutorials = true;       // [Cover] scriptedTutorials = skip (the default) | body
std::optional<bool> gOverride;    // `mevr cover scripted on|off`, until the mod reloads
sc::Settings gSettings;           // [Cover] scriptedReachM
std::uint64_t gSettingsAtMs = 0;
std::string gSettingsText;

void RefreshSettings() {
    std::uint64_t const now = GetTickCount64();
    if (gSettingsAtMs != 0 && now - gSettingsAtMs < 1000) {
        return;
    }
    gSettingsAtMs = now;
    ini::Loaded const loaded = vr::settings_file::Load(engine::SettingsFile());
    bool on = true;
    if (auto const v = ini::GetNumber(loaded.file, "Cover", "scripted")) {
        on = *v != 0.0;
    }
    if (gOverride) {
        on = *gOverride;
    }
    sc::Settings s;
    if (auto const v = ini::GetNumber(loaded.file, "Cover", "scriptedReachM")) {
        s.reachM = std::clamp(*v, 0.3, 3.0);
    }
    bool fromEyes = true;
    if (auto const v = ini::Get(loaded.file, "Cover", "scriptedFrom")) {
        fromEyes = *v != "body";
    }
    bool skipTutorials = true;
    if (auto const v = ini::Get(loaded.file, "Cover", "scriptedTutorials")) {
        skipTutorials = *v != "body";
    }
    std::string const text = on ? std::format("on: a level script that asks whether you're in cover hears yes when {} within "
                                              "{:.2f} m of one of its cover slots, behind it (crouched at low cover); {}",
                                      fromEyes ? "Shepard's pawn moved by your real steps and leans stands" : "Shepard's pawn stands",
                                      s.reachM,
                                      skipTutorials ? "a tutorial's question is answered yes at once (scriptedTutorials = skip)"
                                                    : "a tutorial's too (scriptedTutorials = body)")
                                : std::string("off ([Cover] scripted = 0): level scripts get the game's own answer (never in cover in VR)");
    if (text != gSettingsText) {
        log::Info("scripted cover: {}", text);
        gSettingsText = text;
    }
    gOn = on;
    gFromEyes = fromEyes;
    gSkipTutorials = skipTutorials;
    gSettings = s;
}

// ---- State ---------------------------------------------------------------------------------------------------------------
bool gStarted = false;
bool gReady = false;               // every name found
ue3::Kept gPlayerPawn;             // this tick's player pawn while it can be answered
std::string gWhyNot = "not started";
void const* gWorld = nullptr;
std::unordered_map<ue3::Function const*, bool> gKismetCallers;  // a caller function: a Kismet op's Activated?

struct Counts {
    unsigned scriptAsked = 0, scriptYes = 0, nativeAsked = 0, nativeYes = 0;
} gCounts, gTotals;
#if !defined(MEVR_GAME_LE1)
bool gEntryReady = false;             // the cover entry's names found and its question answered
ue3::Kept gEntryPawn;                 // the player's pawn (names ready, the hook in): its cover entries judged
unsigned gEntriesRefused = 0, gEntriesRefusedTotal = 0;  // this period's, and before it
#endif

// The latest answer, for the log: once per change of what's asked and said.
std::string gLastKey;
std::string gLast = "none yet";

// Nearby slots for the scripted checks (any cover), refreshed every half second while asked.
std::vector<sc::Slot> gNearSlots;
std::vector<std::pair<ue3::Object*, int>> gNearIds;
std::uint64_t gNearAtMs = 0;
constexpr double kNearM = 4.0;

std::string ShortName(ue3::Object const* object) {
    return object != nullptr ? ue3::runtime::Get().NameText(object) : std::string("None");
}

std::optional<ue3::Vector> SlotLocation(ue3::Object* link, int index) {
    ue3::Function* const fn = gSlotLocationFn.Get();
    if (fn == nullptr) {
        return std::nullopt;
    }
    ue3::Params p(ue3::runtime::Get(), fn);
    if (!p.Valid() || !p.Set("SlotIdx", static_cast<std::int32_t>(index)) || !ue3::runtime::Call(link, fn, p)) {
        return std::nullopt;
    }
    return p.Return<ue3::Vector>();
}

std::optional<double> SlotYaw(ue3::Object* link, int index) {
    ue3::Function* const fn = gSlotRotationFn.Get();
    if (fn == nullptr) {
        return std::nullopt;
    }
    ue3::Params p(ue3::runtime::Get(), fn);
    if (!p.Valid() || !p.Set("SlotIdx", static_cast<std::int32_t>(index)) || !ue3::runtime::Call(link, fn, p)) {
        return std::nullopt;
    }
    std::optional<ue3::Rotator> const r = p.Return<ue3::Rotator>();
    return r ? std::optional<double>(r->yaw * 360.0 / 65536.0) : std::nullopt;
}

// A link's slots (those within `nearM` of `around`, if given), appended with their ids.
void AddSlots(ue3::Object* link, std::optional<ue3::Vector> around, std::vector<sc::Slot>& slots,
    std::vector<std::pair<ue3::Object*, int>>& ids) {
    std::optional<ue3::Elements> const elements = gLinkSlots.ElementsOf(link, 256);
    if (!elements) {
        return;
    }
    for (std::int32_t i = 0; i < elements->count && slots.size() < 256; ++i) {
        void const* const slot = elements->At(i);
        std::optional<ue3::Vector> const at = SlotLocation(link, i);
        std::optional<double> const yaw = SlotYaw(link, i);
        if (slot == nullptr || !at || !yaw) {
            continue;
        }
        if (around) {
            double const dx = at->x - around->x, dy = at->y - around->y, dz = at->z - around->z;
            if (dx * dx + dy * dy + dz * dz > kNearM * kNearM * gSettings.unitsPerMeter * gSettings.unitsPerMeter) {
                continue;
            }
        }
        sc::Slot s;
        s.at = {at->x, at->y, at->z};
        s.yawDeg = *yaw;
        std::uint8_t const type = gSlotType.Read<std::uint8_t>(slot).value_or(0);
        s.height = type == 1 ? sc::Height::High : type == 2 ? sc::Height::Low : sc::Height::None;
        s.enabled = gSlotEnabled.ReadBool(slot).value_or(true);
        s.id = static_cast<int>(ids.size());
        ids.emplace_back(link, i);
        slots.push_back(s);
    }
}

void RefreshNearSlots(ue3::Object* pawn, ue3::Vector at) {
    std::uint64_t const now = GetTickCount64();
    if (gNearAtMs != 0 && now - gNearAtMs < 500) {
        return;
    }
    gNearAtMs = now;
    gNearSlots.clear();
    gNearIds.clear();
    ue3::Object* const worldInfo = gWorldInfo.Read<ue3::Object*>(pawn).value_or(nullptr);
    ue3::Object* link = worldInfo != nullptr ? gCoverList.Read<ue3::Object*>(worldInfo).value_or(nullptr) : nullptr;
    for (int n = 0; link != nullptr && n < 4096; ++n) {
        if (ue3::runtime::IsAlive(link)) {
            AddSlots(link, at, gNearSlots, gNearIds);
        }
        link = gNextCoverLink.Read<ue3::Object*>(link).value_or(nullptr);
    }
}

// Where the player is for the check (`[Cover] scriptedFrom = eyes`, the default): Shepard's pawn moved by the head's real
// displacement in the room since the recenter (the tracking origin), flat, at most kMaxStepM as the drawn body's slide
// ([Hands] bodyMoveMaxM's default): a real step or lean toward the cover counts, standing still is the pawn exactly. Not the
// eyes' world place: the game's first-person view sits 0.35 m ahead of the pawn (measured on ME2), which would put a player
// standing at a slot past it. The step is kept from the mod's tick for kStepFreshMs: a script's question can come while the
// view isn't readable. `body`: the pawn's location.
constexpr double kMaxStepM = 0.75;
constexpr std::uint64_t kStepFreshMs = 500;

struct Step {
    double x = 0.0, y = 0.0;  // world units, flat
    std::uint64_t atMs = 0;
} gStep;
bool gLastStepped = false;  // the last PlayerOf added the step

void NoteStep() {
    if (!gFromEyes) {
        return;
    }
    std::optional<engine::TrackingFrame> const frame = view_anchor::Current();
    if (!frame) {
        return;
    }
    engine::UnrealVector const origin = engine::OriginWorld(*frame);
    double x = frame->headWorld.x - origin.x;
    double y = frame->headWorld.y - origin.y;
    double const length = std::hypot(x, y);
    double const cap = kMaxStepM * frame->unitsPerMeter;
    if (length > cap && length > 0.0) {
        x *= cap / length;
        y *= cap / length;
    }
    gStep = {x, y, GetTickCount64()};
}

sc::Player PlayerOf(ue3::Object* pawn) {
    sc::Player p;
    ue3::Vector const at = gLocation.Read<ue3::Vector>(pawn).value_or(ue3::Vector{});
    p.at = {at.x, at.y, at.z};
    NoteStep();
    gLastStepped = gFromEyes && gStep.atMs != 0 && GetTickCount64() - gStep.atMs <= kStepFreshMs;
    if (gLastStepped) {
        p.at.x += gStep.x;
        p.at.y += gStep.y;
    }
    p.crouched = gCrouched.ReadBool(pawn).value_or(false) || posture::PhysicallyCrouched();
    return p;
}

std::string FromText() {
    if (!gLastStepped) {
        return gFromEyes ? "Shepard's pawn (no head-tracked view)" : "Shepard's pawn ([Cover] scriptedFrom = body)";
    }
    return std::format("Shepard's pawn and your real step of {:.2f} m", std::hypot(gStep.x, gStep.y) / gSettings.unitsPerMeter);
}

std::string SlotText(std::vector<std::pair<ue3::Object*, int>> const& ids, sc::Verdict const& v) {
    if (v.id < 0 || v.id >= static_cast<int>(ids.size())) {
        return "no slot";
    }
    return std::format("{} slot {} at {:.2f} m", ShortName(ids[v.id].first), ids[v.id].second, v.distanceM);
}

void Note(std::string const& check, std::string const& slot, sc::Verdict const& v) {
    std::string const key = check + "|" + slot.substr(0, slot.find(" at ")) + "|" + sc::Name(v.why);
    if (key == gLastKey) {
        return;
    }
    gLastKey = key;
    gLast = std::format("{}: {} ({}; {})", check, v.InCover() ? "yes" : "no", sc::Name(v.why), slot);
    log::Info("scripted cover: {} asks whether you're in cover: {}", check, gLast.substr(check.size() + 2));
}

// A tutorial's question ([Cover] scriptedTutorials = skip, core's IsTutorialCheck): answered at once with whichever answer moves
// it on (core's TutorialAnswers: yes first, the other one when the op asks again at once: LS7's "leave cover" check loops on
// yes), logged at each change per op. nullopt: not a tutorial's (judged from the body).
sc::TutorialAnswers gTutorialAnswers;

std::optional<bool> SkipTutorial(std::string const& opPath) {
    if (!gSkipTutorials || !sc::IsTutorialCheck(opPath)) {
        return std::nullopt;
    }
    bool const yes = gTutorialAnswers.Answer(opPath, static_cast<double>(GetTickCount64()) / 1000.0);
    std::string const key = opPath + (yes ? "|tutorial yes" : "|tutorial no");
    if (key != gLastKey) {
        gLastKey = key;
        gLast = std::format("{}: {} (a tutorial: VR skips its wait for the game's cover)", opPath, yes ? "yes" : "no");
        log::Info("scripted cover: {} asks whether you're in cover: {} at once (a tutorial: VR skips its wait{}; [Cover] "
                  "scriptedTutorials = body judges it from your body)", opPath, yes ? "yes" : "no",
            gTutorialAnswers.Flipped() ? ", the other answer only looped back" : "");
    }
    return yes;
}

// The caller is a Kismet op's Activated (a SequenceOp subclass's own): the level script's question.
bool IsKismetActivated(ue3::Function const* caller) {
    if (caller == nullptr) {
        return false;
    }
    if (auto const it = gKismetCallers.find(caller); it != gKismetCallers.end()) {
        return it->second;
    }
    ue3::Reflection& r = ue3::runtime::Get();
    ue3::Object* const outer = r.OuterOf(reinterpret_cast<ue3::Object const*>(caller));
    ue3::Class* const op = gSequenceOpClass.Get();
    bool const kismet = outer != nullptr && op != nullptr && r.NameIs(reinterpret_cast<ue3::Object const*>(caller), "Activated") &&
        r.ClassOf(outer) == r.ClassClass() && r.IsChildOf(reinterpret_cast<ue3::Struct const*>(outer), reinterpret_cast<ue3::Struct const*>(op));
    gKismetCallers.emplace(caller, kismet);
    if (kismet) {
        log::Info("scripted cover: {} asks BioPawn.IsInCover: answered from your body while VR refuses the game's cover",
            r.PathName(outer));
    }
    return kismet;
}

// BioPawn.IsInCover inside a Kismet op's Activated (ME2's SFXSeqAct_IsInCover, ME3's SFXSeqCond_IsInCover): true for the
// player when the body has taken cover at a slot near them. The game's own true is left alone (never in VR on foot).
bool OnIsInCover(ue3::Object* context, ue3::Function* /*function*/, ue3::Function* caller, std::uint8_t* /*locals*/, void* result) {
    if (result == nullptr || context == nullptr || context != gPlayerPawn.Live() || !IsKismetActivated(caller)) {
        return false;
    }
    ++gCounts.scriptAsked;
    if (ue3::Object* const op = engine::call_function::AnswerCallerObject(); op != nullptr && ue3::runtime::IsAlive(op)) {
        if (std::optional<bool> const tutorial = SkipTutorial(ue3::runtime::Get().PathName(op))) {
            gCounts.scriptYes += *tutorial ? 1 : 0;
            *static_cast<std::uint32_t*>(result) = *tutorial ? 1 : 0;
            return true;
        }
    }
    sc::Player const player = PlayerOf(context);
    RefreshNearSlots(context, ue3::Vector{static_cast<float>(player.at.x), static_cast<float>(player.at.y), static_cast<float>(player.at.z)});
    sc::Verdict const v = sc::Judge(player, gNearSlots, gSettings);
    std::string const check = caller != nullptr ? ue3::runtime::Get().NameText(ue3::runtime::Get().OuterOf(reinterpret_cast<ue3::Object const*>(caller)))
                                                : std::string("a script");
    Note(check, SlotText(gNearIds, v) + "; judged from " + FromText(), v);
    if (!v.InCover()) {
        return false;  // the game's own answer (false)
    }
    ++gCounts.scriptYes;
    *static_cast<std::uint32_t*>(result) = 1;
    return true;
}

#if !defined(MEVR_GAME_LE1)
// The question inside the game's cover entry (ME2's BioPawn.IsPerformingBlockingAction inside AcquireCover, ME3's IsDead inside
// Internal_AcquireCover): "yes" for the player while the game's cover is refused, so the entry returns untouched. A script's
// SFXSeqAct_ForcePlayerIntoCover then goes on as the game's code has it: Shepard where it put him, its own outputs set.
// Whether the player's cover entry would be refused now (the status and the test verb).
bool EntryRefusing() {
    return gEntryPawn.Live() != nullptr && sc::DecideEntry({posture::NoCoverWanted(), vr::controllers::Latest().active, true, true}) == sc::Entry::Refused;
}

bool OnCoverEntryGate(ue3::Object* context, ue3::Function* /*function*/, ue3::Function* caller, std::uint8_t* locals, void* result) {
    if (result == nullptr || context == nullptr || caller == nullptr || caller != gEntryFn.Get()) {
        return false;
    }
    sc::EntryAsk ask;
    ask.noCover = posture::NoCoverWanted();
    ask.vr = vr::controllers::Latest().active;
    ask.player = context == gEntryPawn.Live();
    ask.inEntry = true;
    if (sc::DecideEntry(ask) != sc::Entry::Refused) {
        return false;
    }
    ++gEntriesRefused;
    std::string where = "a cover slot";
    if (locals != nullptr) {
        ue3::Object* const link = gEntryLink.Read<ue3::Object*>(locals).value_or(nullptr);
        std::int32_t const left = gEntryLeft.Read<std::int32_t>(locals).value_or(-1);
        std::int32_t const right = gEntryRight.Read<std::int32_t>(locals).value_or(-1);
        float const pct = gEntryPct.Read<float>(locals).value_or(0.0f);
        if (link != nullptr && ue3::runtime::IsAlive(link)) {
            where = std::format("{} slot {}", ue3::runtime::Get().PathName(link), pct < 0.5f ? left : right);
        }
    }
    gLast = std::format("a script's cover entry at {}: refused", where);
    log::Info("scripted cover: a script asked the game to put Shepard into its cover at {} ({}, the way "
              "SFXSeqAct_ForcePlayerIntoCover does): refused, VR keeps the player out of the game's cover ([Hands] noCover); "
              "the script goes on (Shepard stays where it put him, its outputs as the game sets them)",
        where, ue3::runtime::Get().NameText(reinterpret_cast<ue3::Object const*>(caller)));
    *static_cast<std::uint32_t*>(result) = 1;  // ME2: "a blocking action", ME3: "dead": the entry returns at its first test
    return true;
}
#endif

ue3::Object* PawnOf(ue3::Object* actor) {
    if (actor == nullptr) {
        return nullptr;
    }
    ue3::Class* const controller = gControllerClass.Get();
    if (controller != nullptr && ue3::runtime::Get().IsA(actor, controller)) {
        return gControllerPawn.Read<ue3::Object*>(actor).value_or(nullptr);
    }
    return actor;
}

} // namespace

bool TryStartup() {
#if defined(MEVR_GAME_LE1)
    gStarted = true;
    gWhyNot = "ME1 has no script that waits for the game's cover";
    return true;
#else
    if (gStarted) {
        return true;
    }
    if (!ue3::runtime::Up()) {
        return false;
    }
    ue3::Function* const isInCover = gIsInCoverFn.Get();
    if (isInCover == nullptr) {
        return false;  // the script packages aren't loaded yet
    }
    gStarted = true;
    bool const ready = gSequenceOpClass.Get() && gCoverLinkClass.Get() && gControllerClass.Get() && gOutputLinks.Get() &&
        gImpulse.Get() && gTargets.Get() && gControllerPawn.Get() && gLocation.Get() && gCrouched.Get() && gWorldInfo.Get() &&
        gCoverList.Get() && gNextCoverLink.Get() && gLinkSlots.Get() && gSlotType.Get() && gSlotEnabled.Get() &&
        gSlotLocationFn.Get() && gSlotRotationFn.Get();
    ue3::runtime::FlushNotes();
    if (!ready) {
        gWhyNot = "unavailable: a name wasn't found (see the reflect: lines)";
        log::Warn("scripted cover: {}; level scripts that wait for the game's cover keep its answer", gWhyNot);
        return true;
    }
    // BioPawn.IsInCover takes no parameters (a native final bool, as game/VrCover answers it inside the damage code).
    engine::call_function::AddAnswerHandler(isInCover, &OnIsInCover);
    // The cover entry's question: a final native bool without parameters on both sequels (ReturnValue alone, 4 bytes).
    if (ue3::Function* const gate = gEntryGateFn.Get(); gate != nullptr && gEntryFn.Get() != nullptr && gEntryCovInfo.Get() != nullptr) {
        ue3::Params const shape(ue3::runtime::Get(), gate);
        if (shape.Valid() && shape.Size() == 4 && shape.Specs().size() == 1 && shape.ReturnSpec() != nullptr) {
            engine::call_function::AddAnswerHandler(gate, &OnCoverEntryGate);
            gEntryReady = true;
        }
    }
    if (!gEntryReady) {
        log::Warn("scripted cover: {} or {} wasn't found as expected: a script that forces the player into cover "
                  "(SFXSeqAct_ForcePlayerIntoCover) puts Shepard in the game's cover, which posture then leaves",
            engine::adapter::kCoverEntryFunction, engine::adapter::kCoverEntryGate);
    }
    gReady = true;
    gWhyNot = "waiting for VR on foot";
    log::Info("scripted cover: ready (the scripted checks through BioPawn.IsInCover{}{})",
        gCheckPawn.Get() != nullptr ? ", the native SFXSeqAct_IsPawnInCover through its hook" : "; no SFXSeqAct_IsPawnInCover.oTargetActor",
        gEntryReady ? std::format("; a script's cover entry for the player refused through {} inside {}", engine::adapter::kCoverEntryGate,
                                  engine::adapter::kCoverEntryFunction)
                    : std::string());
    return true;
#endif
}

bool WantsHook() {
    return gReady && gCheckPawn.Get() != nullptr;
}

void AfterNativeCheck(void* actionAddress) {
    auto* const action = static_cast<ue3::Object*>(actionAddress);
    ue3::Object* const playerPawn = gPlayerPawn.Live();
    if (playerPawn == nullptr || !gReady || !ue3::runtime::IsAlive(action)) {
        return;
    }
    ue3::Object* const pawn = PawnOf(gCheckPawn.Read<ue3::Object*>(action).value_or(nullptr));
    if (pawn != playerPawn) {
        return;  // another pawn's question: the game's answer
    }
    std::optional<ue3::Elements> const outputs = gOutputLinks.ElementsOf(action, 16);
    if (!outputs || outputs->count < 2) {
        return;
    }
    if (gImpulse.ReadBool(outputs->At(0)).value_or(false)) {
        return;  // the game said yes itself
    }
    ++gCounts.nativeAsked;
    if (std::optional<bool> const tutorial = SkipTutorial(ue3::runtime::Get().PathName(action))) {
        if (!*tutorial) {
            return;  // the game's own no stands
        }
        ++gCounts.nativeYes;
        void* const yes = outputs->At(0);
        void* const no = outputs->At(1);
        gImpulse.WriteBool(yes, true);
        write_journal::Wrote("ScriptedCover.yes", yes, 4);
        gImpulse.WriteBool(no, false);
        write_journal::Wrote("ScriptedCover.no", no, 4);
        return;
    }
    std::vector<sc::Slot> slots;
    std::vector<std::pair<ue3::Object*, int>> ids;
    ue3::Class* const coverLink = gCoverLinkClass.Get();
    if (std::optional<ue3::Elements> const targets = gTargets.ElementsOf(action, 64)) {
        for (std::int32_t i = 0; i < targets->count; ++i) {
            ue3::Object* const target = *static_cast<ue3::Object**>(targets->At(i));
            if (target != nullptr && ue3::runtime::IsAlive(target) && ue3::runtime::Get().IsA(target, coverLink)) {
                AddSlots(target, std::nullopt, slots, ids);
            }
        }
    }
    sc::Player const player = PlayerOf(pawn);
    sc::Verdict const v = sc::Judge(player, slots, gSettings);
    Note(ue3::runtime::Get().PathName(action), SlotText(ids, v) + "; judged from " + FromText(), v);
    if (!v.InCover()) {
        return;
    }
    ++gCounts.nativeYes;
    void* const yes = outputs->At(0);
    void* const no = outputs->At(1);
    gImpulse.WriteBool(yes, true);
    write_journal::Wrote("ScriptedCover.yes", yes, 4);
    gImpulse.WriteBool(no, false);
    write_journal::Wrote("ScriptedCover.no", no, 4);
}

void Tick() {
#if !defined(MEVR_GAME_LE1)
    RefreshSettings();
    if (void const* const world = engine::World(); world != gWorld) {
        gWorld = world;
        gKismetCallers.clear();  // a level's functions go with it
        gNearSlots.clear();
        gNearIds.clear();
        gNearAtMs = 0;
    }
    ue3::Object* const controller = player::Controller();
    ue3::Object* const pawn = controller != nullptr ? player::BioPawn(controller) : nullptr;
    if (gReady && gOn) {
        NoteStep();
    }
    gEntryPawn = gEntryReady && engine::call_function::Installed() && pawn != nullptr ? ue3::Kept(pawn) : ue3::Kept();
    if (!gReady) {
        gPlayerPawn = ue3::Kept();
    } else if (!gOn) {
        gPlayerPawn = ue3::Kept();
        gWhyNot = "off ([Cover] scripted = 0)";
    } else if (!engine::call_function::Installed()) {
        gPlayerPawn = ue3::Kept();
        gWhyNot = "the CallFunction hook isn't in yet";
    } else if (pawn == nullptr) {
        gPlayerPawn = ue3::Kept();
        gWhyNot = "no player pawn";
    } else if (!posture::RefusingCover()) {
        gPlayerPawn = ue3::Kept();
        gWhyNot = "the game's own cover applies (not VR on foot, or [Hands] noCover = 0)";
    } else {
        gPlayerPawn = ue3::Kept(pawn);
        gWhyNot = "active";
    }
#endif
}

std::string StatusJson() {
#if !defined(MEVR_GAME_LE1)
    return std::format("{{\"active\": {}, \"why\": \"{}\", \"reachM\": {:.2f}, \"scriptAsked\": {}, \"scriptYes\": {}, \"nativeAsked\": {}, "
                       "\"nativeYes\": {}, \"entryRefusing\": {}, \"entriesRefused\": {}}}",
        gPlayerPawn.Live() != nullptr ? "true" : "false", gWhyNot, gSettings.reachM, gTotals.scriptAsked + gCounts.scriptAsked,
        gTotals.scriptYes + gCounts.scriptYes, gTotals.nativeAsked + gCounts.nativeAsked, gTotals.nativeYes + gCounts.nativeYes,
        EntryRefusing() ? "true" : "false", gEntriesRefusedTotal + gEntriesRefused);
#else
    return std::format("{{\"active\": {}, \"why\": \"{}\", \"reachM\": {:.2f}, \"scriptAsked\": {}, \"scriptYes\": {}, \"nativeAsked\": {}, "
                       "\"nativeYes\": {}}}",
        gPlayerPawn.Live() != nullptr ? "true" : "false", gWhyNot, gSettings.reachM, gTotals.scriptAsked + gCounts.scriptAsked,
        gTotals.scriptYes + gCounts.scriptYes, gTotals.nativeAsked + gCounts.nativeAsked, gTotals.nativeYes + gCounts.nativeYes);
#endif
}

void LogStats() {
#if !defined(MEVR_GAME_LE1)
    log::Info("    scripted cover: {}; this period scripts asked {} times ({} yes), the native check {} times ({} yes), {} scripted "
              "cover entries refused; last: {}", gWhyNot,
        gCounts.scriptAsked, gCounts.scriptYes, gCounts.nativeAsked, gCounts.nativeYes, gEntriesRefused, gLast);
    gTotals.scriptAsked += gCounts.scriptAsked;
    gEntriesRefusedTotal += gEntriesRefused;
    gEntriesRefused = 0;
    gTotals.scriptYes += gCounts.scriptYes;
    gTotals.nativeAsked += gCounts.nativeAsked;
    gTotals.nativeYes += gCounts.nativeYes;
    gCounts = {};
#endif
}

#if !defined(MEVR_GAME_LE1)
namespace {
// `mevr cover scripted entry <CoverLink name> <slot>`: what a level's SFXSeqAct_ForcePlayerIntoCover asks for, without the level:
// the player's controller's own AcquireCover with that slot's cover info (the link nearest the player of that name, from the
// world's cover list; the op's own CovInfo: the slot and the next, or the one before for the last), on the game thread through
// ProcessEvent. While VR refuses the game's cover the entry is refused; else the game's cover is taken (and posture leaves it).
std::string EntryTest(std::string const& name, int slot) {
    ue3::Object* const controller = player::Controller();
    ue3::Object* const pawn = controller != nullptr ? player::BioPawn(controller) : nullptr;
    ue3::Function* const acquire = gAcquireFn.Get();
    if (pawn == nullptr || acquire == nullptr || name.empty() || slot < 0) {
        return pawn == nullptr      ? "scripted cover: no player pawn"
               : acquire == nullptr ? "scripted cover: no BioPlayerController.AcquireCover"
                                    : "usage: mevr cover scripted entry <CoverLink name> <slot>";
    }
    ue3::Reflection& r = ue3::runtime::Get();
    ue3::Vector const at = gLocation.Read<ue3::Vector>(pawn).value_or(ue3::Vector{});
    ue3::Object* const worldInfo = gWorldInfo.Read<ue3::Object*>(pawn).value_or(nullptr);
    ue3::Object* best = nullptr;
    double bestD = 0.0;
    ue3::Object* link = worldInfo != nullptr ? gCoverList.Read<ue3::Object*>(worldInfo).value_or(nullptr) : nullptr;
    for (int n = 0; link != nullptr && n < 4096; ++n) {
        if (ue3::runtime::IsAlive(link) && r.NameText(link) == name) {
            ue3::Vector const l = gLocation.Read<ue3::Vector>(link).value_or(ue3::Vector{});
            double const d = std::hypot(l.x - at.x, l.y - at.y, l.z - at.z);
            if (best == nullptr || d < bestD) {
                best = link;
                bestD = d;
            }
        }
        link = gNextCoverLink.Read<ue3::Object*>(link).value_or(nullptr);
    }
    std::optional<ue3::Elements> const slots = best != nullptr ? gLinkSlots.ElementsOf(best, 256) : std::nullopt;
    if (!slots || slot >= slots->count) {
        return std::format("scripted cover: no {} with a slot {} in the world's cover list", name, slot);
    }
    bool const last = slot >= slots->count - 1 && slot > 0;
    int const left = last ? slot - 1 : slot;
    int const right = last ? slot : std::min(slot + 1, slots->count - 1);
    std::optional<ue3::Vector> const place = SlotLocation(best, slot);
    std::optional<double> const yaw = SlotYaw(best, slot);
    ue3::Params p(r, acquire);
    void* const info = p.Valid() ? gAcquireCovInfo.Address(p.Data()) : nullptr;
    if (info == nullptr || !place || !yaw) {
        return "scripted cover: AcquireCover's CovInfo or the slot's place wasn't readable";
    }
    double const rad = *yaw * 3.14159265358979323846 / 180.0;
    if (auto* v = gAcquireLocation.In<ue3::Vector>(info)) *v = *place;
    if (auto* v = gAcquireNormal.In<ue3::Vector>(info)) *v = ue3::Vector{static_cast<float>(-std::cos(rad)), static_cast<float>(-std::sin(rad)), 0.0f};
    if (auto* v = gAcquireLink.In<ue3::Object*>(info)) *v = best;
    if (auto* v = gAcquireLeft.In<std::int32_t>(info)) *v = left;
    if (auto* v = gAcquireRight.In<std::int32_t>(info)) *v = right;
    if (auto* v = gAcquirePct.In<float>(info)) *v = last ? 1.0f : 0.0f;
    unsigned const before = gEntriesRefused;
    bool const called = ue3::runtime::Call(controller, acquire, p);
    bool inCover = false;
    if (ue3::Function* const isIn = gIsInCoverFn.Get()) {
        ue3::Params q(r, isIn);
        inCover = q.Valid() && ue3::runtime::Call(pawn, isIn, q) && q.ReturnBool().value_or(false);
    }
    return std::format("scripted cover: AcquireCover({} slot {}, {:.1f} m from you) {}: {}; Shepard in the game's cover now: {} ({})",
        r.PathName(best), slot, bestD / gSettings.unitsPerMeter, called ? "called" : "not called",
        gEntriesRefused > before ? "the entry was refused" : "the game's entry ran", inCover ? "yes" : "no",
        EntryRefusing() ? "VR refuses the game's cover" : "the game's cover applies");
}
} // namespace
#endif

std::string Console(std::string_view args) {
    std::istringstream words{std::string(args)};
    std::string sub, mode;
    words >> sub >> mode;  // "scripted", then the mode
    if (mode == "on" || mode == "off") {
        gOverride = mode == "on";
    } else if (mode == "auto") {
        gOverride.reset();
    } else if (mode == "test") {
        ue3::Object* const controller = player::Controller();
        ue3::Object* const pawn = controller != nullptr ? player::BioPawn(controller) : nullptr;
        if (pawn == nullptr || !gReady) {
            return std::format("scripted cover: {}", pawn == nullptr ? "no player pawn" : gWhyNot);
        }
        sc::Player const player = PlayerOf(pawn);
        gNearAtMs = 0;
        RefreshNearSlots(pawn, ue3::Vector{static_cast<float>(player.at.x), static_cast<float>(player.at.y), static_cast<float>(player.at.z)});
        sc::Verdict const v = sc::Judge(player, gNearSlots, gSettings);
        std::string slots;
        for (sc::Slot const& s : gNearSlots) {
            slots += std::format("\n    {} slot {}: at ({:.0f}, {:.0f}, {:.0f}) facing {:.0f} deg, {} cover{}", ShortName(gNearIds[s.id].first),
                gNearIds[s.id].second, s.at.x, s.at.y, s.at.z, s.yawDeg,
                s.height == sc::Height::Low ? "low" : s.height == sc::Height::High ? "high" : "no", s.enabled ? "" : " (disabled)");
        }
        return std::format("scripted cover: now {} ({}; {}); {} slots within {:.0f} m; you at ({:.0f}, {:.0f}, {:.0f}) from {}, crouched {}; {}{}",
            v.InCover() ? "in cover" : "not in cover", sc::Name(v.why), SlotText(gNearIds, v), gNearSlots.size(), kNearM, player.at.x,
            player.at.y, player.at.z, FromText(), player.crouched ? "yes" : "no", gWhyNot, slots);
#if !defined(MEVR_GAME_LE1)
    } else if (mode == "entry") {
        std::string name;
        int slot = -1;
        words >> name >> slot;
        return EntryTest(name, slot);
#endif
    } else if (!mode.empty()) {
#if defined(MEVR_GAME_LE1)
        return "usage: mevr cover scripted [on|off|auto | test]";
#else
        return "usage: mevr cover scripted [on|off|auto | test | entry <CoverLink name> <slot>]";
#endif
    }
    gSettingsAtMs = 0;
    RefreshSettings();
    return std::format("scripted cover: {}{}; {}", gSettingsText,
        gOverride ? std::string(" (until the mod reloads)") : std::string(), StatusJson());
}

void Shutdown() {
    gPlayerPawn = {};
#if !defined(MEVR_GAME_LE1)
    gEntryPawn = {};
#endif
    gKismetCallers.clear();
    gNearSlots.clear();
    gNearIds.clear();
}

} // namespace mevr::game::scripted_cover
