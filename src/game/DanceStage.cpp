// SPDX-License-Identifier: MIT
#include "game/DanceStage.hpp"

#include "core/Log.hpp"
#include "core/WriteJournal.hpp"
#include "engine/GameAdapter.hpp"
#include "engine/XrToUnreal.hpp"
#include "game/Hair.hpp"
#include "game/Player.hpp"
#include "ue3/Handles.hpp"
#include "ue3/Memory.hpp"
#include "ue3/Params.hpp"
#include "ue3/Runtime.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <format>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

namespace mevr::game::dance_stage {
namespace {

ue3::ClassRef gStuntClass{"SFXGame.SFXStuntActor", ue3::kEveryGame};
ue3::FieldRef gStuntBody{"SFXGame.SFXStuntActor", "BodyMesh", ue3::kEveryGame};
ue3::FieldRef gStuntHair{"SFXGame.SFXStuntActor", "HairMesh", ue3::kEveryGame};
ue3::ClassRef gGesturesClass{"SFXGame.SFXModule_Gestures", ue3::kEveryGame};
ue3::FieldRef gInMatinee{"SFXGame.SFXModule_Gestures", "m_bInMatinee", ue3::kEveryGame};
ue3::ClassRef gSequenceClass{"Engine.AnimSequence", ue3::kEveryGame};
ue3::ClassRef gAnimSetClass{"Engine.AnimSet", ue3::kEveryGame};
ue3::FieldRef gSetSequences{"Engine.AnimSet", "Sequences", ue3::kEveryGame};
ue3::FieldRef gSetTracks{"Engine.AnimSet", "TrackBoneNames", ue3::kEveryGame};
ue3::FieldRef gSetTranslation{"Engine.AnimSet", "UseTranslationBoneNames", ue3::kEveryGame};
ue3::ClassRef gSetDataClass{"Engine.BioAnimSetData", ue3::kEveryGame};
ue3::FieldRef gDataTracks{"Engine.BioAnimSetData", "TrackBoneNames", ue3::kEveryGame};
ue3::FieldRef gDataTranslation{"Engine.BioAnimSetData", "UseTranslationBoneNames", ue3::kEveryGame};
ue3::FieldRef gSequenceName{"Engine.AnimSequence", "SequenceName", ue3::kEveryGame};
ue3::FieldRef gSequenceLength{"Engine.AnimSequence", "SequenceLength", ue3::kEveryGame};
ue3::ClassRef gNodeSequenceClass{"Engine.AnimNodeSequence", ue3::kEveryGame};
ue3::FieldRef gNodeName{"Engine.AnimNode", "NodeName", ue3::kEveryGame};
ue3::FieldRef gNodeSkel{"Engine.AnimObject", "SkelComponent", ue3::kEveryGame};
ue3::FieldRef gMeshAnimSets{"Engine.SkeletalMeshComponent", "AnimSets", ue3::kEveryGame};
ue3::FieldRef gMeshAnimSetUpdated{"Engine.SkeletalMeshComponent", "bAnimSetUpdated", ue3::kEveryGame};
ue3::FieldRef gWorldInfo{"Engine.Actor", "WorldInfo", ue3::kEveryGame};
ue3::FieldRef gHidden{"Engine.Actor", "bHidden", ue3::kEveryGame};
ue3::FieldRef gLocation{"Engine.Actor", "Location", ue3::kEveryGame};
ue3::FieldRef gPawnList{"Engine.WorldInfo", "PawnList", ue3::kEveryGame};
ue3::FieldRef gNextPawn{"Engine.Pawn", "NextPawn", ue3::kEveryGame};
ue3::FieldRef gPawnHair{"SFXGame.BioPawn", "m_oHairMesh", ue3::kEveryGame};
ue3::FunctionRef gSetAnim{"Engine.AnimNodeSequence.SetAnim", ue3::kEveryGame};
ue3::FunctionRef gPlayAnim{"Engine.AnimNodeSequence.PlayAnim", ue3::kEveryGame};
ue3::FunctionRef gStopAnim{"Engine.AnimNodeSequence.StopAnim", ue3::kEveryGame};
ue3::FunctionRef gSetLocation{"Engine.Actor.SetLocation", ue3::kEveryGame};
ue3::FunctionRef gSetRotation{"Engine.Actor.SetRotation", ue3::kEveryGame};
ue3::FunctionRef gSetHidden{"Engine.Actor.SetHidden", ue3::kEveryGame};
ue3::FunctionRef gForceUpdate{"Engine.Actor.ForceUpdateComponents", ue3::kEveryGame};
ue3::FieldRef gStreamingLevels{"Engine.WorldInfo", "StreamingLevels", ue3::kEveryGame};
ue3::FieldRef gLevelPackage{"Engine.LevelStreaming", "PackageName", ue3::kEveryGame};
ue3::FieldRef gLevelLoaded{"Engine.LevelStreaming", "LoadedLevel", ue3::kEveryGame};
ue3::FieldRef gLevelShouldLoad{"Engine.LevelStreaming", "bShouldBeLoaded", ue3::kEveryGame};
ue3::FieldRef gLevelShouldShow{"Engine.LevelStreaming", "bShouldBeVisible", ue3::kEveryGame};
ue3::ClassRef gEventClass{"Engine.SequenceEvent", ue3::kEveryGame};
ue3::FieldRef gEventEnabled{"Engine.SequenceEvent", "bEnabled", ue3::kEveryGame};
ue3::ClassRef gSkelComponentClass{"Engine.SkeletalMeshComponent", ue3::kEveryGame};
ue3::FieldRef gHiddenGame{"Engine.PrimitiveComponent", "HiddenGame", ue3::kEveryGame};
ue3::FieldRef gComponentMesh{"Engine.SkeletalMeshComponent", "SkeletalMesh", ue3::kEveryGame};
ue3::FunctionRef gComponentSetHidden{"Engine.PrimitiveComponent.SetHidden", ue3::kEveryGame};
ue3::FieldRef gStuntHead{"SFXGame.SFXStuntActor", "HeadMesh", ue3::kEveryGame};
ue3::ClassRef gSkelMeshClass{"Engine.SkeletalMesh", ue3::kEveryGame};
ue3::ClassRef gMaterialInterfaceClass{"Engine.MaterialInterface", ue3::kEveryGame};
ue3::FunctionRef gSetSkeletalMesh{"Engine.SkeletalMeshComponent.SetSkeletalMesh", ue3::kEveryGame};
ue3::FunctionRef gSetParentAnim{"Engine.SkeletalMeshComponent.SetParentAnimComponent", ue3::kEveryGame};
ue3::FunctionRef gSetMaterial{"Engine.PrimitiveComponent.SetMaterial", ue3::kEveryGame};
ue3::FunctionRef gTrace{"Engine.Actor.Trace", ue3::kEveryGame};
ue3::ClassRef gStaticMeshComponentClass{"Engine.StaticMeshComponent", ue3::kEveryGame};
ue3::ClassRef gActorClass{"Engine.Actor", ue3::kEveryGame};
ue3::FieldRef gCollideActors{"Engine.Actor", "bCollideActors", ue3::kEveryGame};
ue3::FieldRef gBlockActors{"Engine.Actor", "bBlockActors", ue3::kEveryGame};
ue3::FunctionRef gSetCollision{"Engine.Actor.SetCollision", ue3::kEveryGame};
ue3::FunctionRef gDynamicLoadObject{"Core.Object.DynamicLoadObject", ue3::kEveryGame};

constexpr double kPi = 3.14159265358979323846;
constexpr double kArcM = 2.0;          // the dancers' distance from the player
constexpr double kSlotDeg = 40.0;      // between slots: 0 ahead, 1 left, 2 right, 3 further left ...
constexpr int kMaxDancers = 8;
constexpr int kBedSlot = -2;           // `bed`: on what stands ~1.1 m ahead of the player (the cabin's bed), facing them
constexpr double kBedM = 1.1;

struct RawArray {
    void* data;
    std::int32_t count;
    std::int32_t max;
};

struct Dancer {
    ue3::Kept actor;
    ue3::Kept body;
    ue3::Kept node;
    ue3::Kept gestures;
    bool gesturesWas = false;
    bool hiddenWas = false;
    RawArray oldSets{};
    void* ourSets = nullptr;
    ue3::Kept set;   // the set we added to the body's AnimSets
    int slot = 0;
    int dance = 0;                // index into Dances()
    ue3::Vector home{};           // where she stood when added (a romance scene stages her on the bed)
    ue3::Rotator homeFacing{};
    double rate = 1.0;
    double sinceChangeS = 0.0;    // the cycle's clock
};
std::vector<Dancer> gDancers;
double gCycleS = 30.0;            // `mevr dance cycle <s>|off`: each dancer to the next dance this often (0: never)

// game/Hair treats our dancers as a club's people (its size and jiggle).
void PublishDancers() {
    std::vector<ue3::Object*> actors;
    for (auto const& d : gDancers) {
        if (ue3::Object* const actor = d.actor.Live()) actors.push_back(actor);
    }
    hair::SetDancers(actors);
}
ue3::Object const* gWorld = nullptr;
ue3::Kept gLoadedSet;
// Levels asked in by `mevr dance stream`: loaded hidden, their Kismet events switched off, then shown, so a romance level's
// scene never starts (its level-loaded event put the game in its cinematic with its music, 2026-11-26).
struct PendingLevel {
    ue3::Kept streaming;
    std::string package;   // lower case
    double waitedS = 0.0;
};
std::vector<PendingLevel> gPending;

std::string Lower(std::string s);
std::string PathOf(ue3::Object const* o);
// Our set, still ours: a freed object's memory can hold another object (CLAUDE.md, ue3::Kept).
bool SetLive() {
    ue3::Object* const set = gLoadedSet.Live();
    return set != nullptr && ue3::runtime::Get().IsA(set, gAnimSetClass.Get()) &&
           PathOf(set).find("MEVR_Dances_") != std::string::npos;
}

std::string Lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

std::string PathOf(ue3::Object const* o) {
    return o != nullptr ? ue3::runtime::FullName(o) : std::string("none");
}

ue3::Object* PlayerPawn() {
    ue3::Object* const controller = player::Controller();
    return controller != nullptr ? player::Pawn(controller) : nullptr;
}

ue3::Object* PlayerWorld() {
    ue3::Object* const pawn = PlayerPawn();
    return pawn != nullptr ? gWorldInfo.Read<ue3::Object*>(pawn).value_or(nullptr) : nullptr;
}

bool Call(ue3::FunctionRef& ref, ue3::Object* on, void (*fill)(ue3::Params&, void const*), void const* arg) {
    ue3::Function* const f = ref.Get();
    if (f == nullptr || on == nullptr) {
        return false;
    }
    ue3::Params p(ue3::runtime::Get(), f);
    if (fill != nullptr) {
        fill(p, arg);
    }
    return ue3::runtime::Call(on, f, p);
}

// The room's props near the dancers (`mevr dance room`): a dance of the clubs' kind is a loop with no regard for a bed or a
// dresser beside it, so the small static meshes (a prop's box no longer than kRoomMaxExtent a side: never the walls, the
// floor or the ceiling) whose box reaches within the radius of a dancer are hidden and made non-colliding, and put back by
// `mevr dance room restore`, `stop`, or a level change (their objects gone). Shepard's cabin: the bed, the dressers, the
// lamp, the chair.
struct Prop {
    ue3::Kept actor;
    ue3::Kept component;  // a StaticMeshCollectionActor holds a room's many meshes (the walls too): only the component is hidden
    bool hiddenWas = false;
    bool collideWas = false;
    bool blockWas = false;
};
std::vector<Prop> gRoom;
constexpr float kRoomMaxExtent = 160.0f;  // half the longest side of a prop's box, in units
constexpr float kRoomDefaultRadius = 220.0f;

bool IsDancerActor(ue3::Object const* o) {
    return o != nullptr && std::any_of(gDancers.begin(), gDancers.end(), [&](Dancer const& d) { return d.actor.Live() == o; });
}

void RoomRestore() {
    for (Prop const& p : gRoom) {
        ue3::Object* const actor = p.actor.Live();
        if (actor == nullptr) continue;
        if (p.component) {
            if (ue3::Object* const component = p.component.Live()) {
                bool const hide = p.hiddenWas;
                Call(gComponentSetHidden, component, [](ue3::Params& q, void const* a) { q.SetBool("NewHidden", *static_cast<bool const*>(a)); }, &hide);
            }
            continue;
        }
        struct Col {
            bool collide, block;
        } col{p.collideWas, p.blockWas};
        Call(gSetCollision, actor, [](ue3::Params& q, void const* a) {
            q.SetBool("bNewColActors", static_cast<Col const*>(a)->collide);
            q.SetBool("bNewBlockActors", static_cast<Col const*>(a)->block);
            q.SetBool("bNewIgnoreEncroachers", false);
        }, &col);
        bool const hide = p.hiddenWas;
        Call(gSetHidden, actor, [](ue3::Params& q, void const* a) { q.SetBool("bNewHidden", *static_cast<bool const*>(a)); }, &hide);
    }
    gRoom.clear();
}

// `mevr dance room [list | clear | restore] [radius]`: list says what clear would hide.
std::string Room(std::istringstream& words) {
    std::string sub;
    words >> sub;
    if (sub.empty()) sub = "list";
    float radius = kRoomDefaultRadius;
    if (float given = 0.0f; words >> given && given > 0.0f) radius = std::min(given, 600.0f);
    ue3::Reflection& r = ue3::runtime::Get();
    if (sub == "restore") {
        std::size_t const n = gRoom.size();
        RoomRestore();
        return std::format("{} prop(s) put back", n);
    }
    if (sub != "list" && sub != "clear") {
        return "mevr dance room [list | clear | restore] [radius units, default 220]";
    }
    ue3::Class* const cls = gStaticMeshComponentClass.Get();
    std::optional<ue3::PropertyInfo> const bounds = r.PropertyOf(r.FindClass("Engine.PrimitiveComponent"), "Bounds");
    if (cls == nullptr || !bounds || bounds->kind != ue3::Kind::Struct || bounds->elementSize != 28) {
        return "dance room: no static mesh component or no bounds field here";
    }
    std::vector<ue3::Vector> centres;
    for (Dancer const& d : gDancers) {
        if (ue3::Object* const actor = d.actor.Live()) {
            if (auto const at = player::Location(actor)) centres.push_back(*at);
        }
    }
    if (centres.empty()) {
        return "dance room: nobody dances (add a dancer first)";
    }
    std::vector<ue3::Object*> seen;
    std::string out;
    int count = 0;
    for (std::int32_t i = 0, n = r.ObjectCount(); i < n; ++i) {
        ue3::Object* const o = r.ObjectAt(i);
        if (o == nullptr || !r.IsAlive(o) || !r.IsA(o, cls)) continue;
        ue3::Object* const actor = r.OuterOf(o);
        if (actor == nullptr || !r.IsAlive(actor) || !r.IsA(actor, gActorClass.Get()) || player::IsBioPawn(actor) || IsDancerActor(actor) ||
            PathOf(actor).find("Default__") != std::string::npos) {
            continue;
        }
        auto const* const box = reinterpret_cast<float const*>(reinterpret_cast<std::uint8_t const*>(o) + bounds->offset);  // Origin, BoxExtent
        float const ox = box[0], oy = box[1], oz = box[2], ex = box[3], ey = box[4], ez = box[5];
        if (!std::isfinite(ox + oy + oz + ex + ey + ez) || std::max({ex, ey, ez}) > kRoomMaxExtent || std::max({ex, ey, ez}) <= 0.0f) continue;
        bool reached = false;
        for (ue3::Vector const& c : centres) {
            float const gx = std::max(0.0f, std::fabs(ox - c.x) - ex);
            float const gy = std::max(0.0f, std::fabs(oy - c.y) - ey);
            bool const level = oz - ez < c.z + 120.0f && oz + ez > c.z - 120.0f;  // a body's height either side of the dancer's origin
            reached = reached || (level && std::sqrt(gx * gx + gy * gy) <= radius);
        }
        if (!reached) continue;
        bool const collection = PathOf(actor).find("Collection") != std::string::npos;
        ue3::Object* const unit = collection ? o : actor;
        if (std::find(seen.begin(), seen.end(), unit) != seen.end()) continue;
        seen.push_back(unit);
        ++count;
        if (count <= 40) {
            out += std::format("\n  {} box ({:.0f}, {:.0f}, {:.0f}) +-({:.0f}, {:.0f}, {:.0f})", PathOf(actor), ox, oy, oz, ex, ey, ez);
        }
        if (sub == "clear" && collection) {
            Prop p;
            p.actor = ue3::Kept(actor);
            p.component = ue3::Kept(o);
            p.hiddenWas = gHiddenGame.ReadBool(o).value_or(false);
            gRoom.push_back(p);
            bool const hide = true;
            Call(gComponentSetHidden, o, [](ue3::Params& q, void const* a) { q.SetBool("NewHidden", *static_cast<bool const*>(a)); }, &hide);
        } else if (sub == "clear" && std::none_of(gRoom.begin(), gRoom.end(), [&](Prop const& p) { return p.actor.Live() == actor; })) {
            Prop p;
            p.actor = ue3::Kept(actor);
            p.hiddenWas = gHidden.ReadBool(actor).value_or(false);
            p.collideWas = gCollideActors.ReadBool(actor).value_or(false);
            p.blockWas = gBlockActors.ReadBool(actor).value_or(false);
            gRoom.push_back(p);
            bool const hide = true;
            Call(gSetHidden, actor, [](ue3::Params& q, void const* a) { q.SetBool("bNewHidden", *static_cast<bool const*>(a)); }, &hide);
            Call(gSetCollision, actor, [](ue3::Params& q, void const*) {
                q.SetBool("bNewColActors", false);
                q.SetBool("bNewBlockActors", false);
                q.SetBool("bNewIgnoreEncroachers", false);
            }, nullptr);
        }
    }
    return std::format("{} {} prop(s) within {:.0f} of a dancer{}", sub == "clear" ? "hid" : "would hide", count, radius, out);
}

// The dances: sequences of an AnimSet (ours, `<package>.Dances`, first) whose name says dance.
struct Dance {
    ue3::Object* sequence;
    ue3::Object* set;
};
std::vector<Dance> Dances() {
    ue3::Reflection& r = ue3::runtime::Get();
    std::vector<Dance> out;
    ue3::Class* const setClass = gAnimSetClass.Get();
    if (setClass == nullptr) {
        return out;
    }
    auto add = [&](ue3::Object* set) {
        auto const list = gSetSequences.ElementsOf(set, 4096);
        if (!list) return;
        for (std::int32_t k = 0; k < list->count; ++k) {
            ue3::Object* const s = *static_cast<ue3::Object**>(list->At(k));
            if (s == nullptr || !r.IsAlive(s) || Lower(PathOf(s)).find("danc") == std::string::npos) continue;
            if (std::none_of(out.begin(), out.end(), [&](Dance const& d) {
                    return gSequenceName.Read<ue3::Name>(d.sequence) == gSequenceName.Read<ue3::Name>(s);
                })) {
                out.push_back({s, set});
            }
        }
    };
    ue3::Object* const loadedSet = SetLive() ? gLoadedSet.Live() : nullptr;
    if (loadedSet != nullptr) {
        add(loadedSet);
    }
    for (std::int32_t i = 0, n = r.ObjectCount(); i < n; ++i) {
        ue3::Object* const o = r.ObjectAt(i);
        if (o != nullptr && o != loadedSet && r.IsAlive(o) && r.IsA(o, setClass) && PathOf(o).find("Default__") == std::string::npos) {
            add(o);
        }
    }
    return out;
}

std::string Stream(std::string const& package) {
    ue3::Object* const world = PlayerWorld();
    auto const levels = world != nullptr ? gStreamingLevels.ElementsOf(world) : std::nullopt;
    if (!levels) {
        return "no world with streaming levels";
    }
    std::string const want = Lower(package);
    for (std::int32_t i = 0; i < levels->count; ++i) {
        ue3::Object* const level = *static_cast<ue3::Object**>(levels->At(i));
        auto const name = level != nullptr && ue3::runtime::IsAlive(level) ? gLevelPackage.Read<ue3::Name>(level) : std::nullopt;
        if (!name || Lower(ue3::runtime::NameText(*name)) != want) {
            continue;
        }
        bool const shown = gLevelShouldShow.ReadBool(level).value_or(false) && gLevelLoaded.Read<ue3::Object*>(level).value_or(nullptr) != nullptr;
        if (shown) {
            return package + " is already in and shown (its scene, if it had one, already ran: unload it and stream it again)";
        }
        gLevelShouldLoad.WriteBool(level, true);
        gLevelShouldShow.WriteBool(level, false);
        write_journal::Wrote("DanceStage.stream", level, 0);
        gPending.push_back({ue3::Kept(level), want, 0.0});
        return package + ": loading hidden; its events go off and it shows once loaded";
    }
    return "no streaming level named " + package + " in this world";
}

// A pending level once loaded: every SequenceEvent in its package disabled, then shown.
void StepPending(double deltaSeconds) {
    ue3::Reflection& r = ue3::runtime::Get();
    for (auto it = gPending.begin(); it != gPending.end();) {
        it->waitedS += deltaSeconds;
        ue3::Object* const streaming = it->streaming.Live();
        if (streaming == nullptr || it->waitedS > 60.0) {
            log::Info("dance stage: {} never loaded", it->package);
            it = gPending.erase(it);
            continue;
        }
        if (gLevelLoaded.Read<ue3::Object*>(streaming).value_or(nullptr) == nullptr) {
            ++it;
            continue;
        }
        int off = 0;
        std::string const prefix = " " + it->package + ".";
        if (ue3::Class* const cls = gEventClass.Get()) {
            for (std::int32_t i = 0, n = r.ObjectCount(); i < n; ++i) {
                ue3::Object* const o = r.ObjectAt(i);
                if (o == nullptr || !r.IsAlive(o) || !r.IsA(o, cls) || Lower(PathOf(o)).find(prefix) == std::string::npos) continue;
                if (gEventEnabled.WriteBool(o, false)) ++off;
            }
        }
        write_journal::Wrote("DanceStage.events", streaming, 0);
        gLevelShouldShow.WriteBool(streaming, true);
        log::Info("dance stage: {} loaded: {} Kismet event(s) switched off, now shown", it->package, off);
        it = gPending.erase(it);
    }
}

// An object of the class by its full path (`Package.Group.Name`), loaded by the engine when no loaded one has it (a head mesh
// of a character whose level isn't in this world: ME3's Miranda, `BIOG_HMF_HED_PROMorph_R.PROMiranda.HMF_HED_PROMiranda_MDL`).
ue3::Object* LoadByPath(std::string const& path, ue3::Class* cls) {
    ue3::Object* const controller = player::Controller();
    if (controller == nullptr || gDynamicLoadObject.Get() == nullptr || cls == nullptr || path.empty()) {
        return nullptr;
    }
    ue3::memory::OwnedString text(ue3::memory::Widen(path));
    if (!text.Valid()) {
        return nullptr;
    }
    ue3::Params p(ue3::runtime::Get(), gDynamicLoadObject.Get());
    if (!p.Set("ObjectName", text.Get()) || !p.Set("ObjectClass", static_cast<ue3::Object*>(cls)) || !p.SetBool("MayFail", true)) {
        return nullptr;
    }
    ue3::runtime::Call(controller, gDynamicLoadObject.Get(), p);
    return p.Return<ue3::Object*>().value_or(nullptr);
}

std::string Load() {
    ue3::Object* const controller = player::Controller();
    if (controller == nullptr || gDynamicLoadObject.Get() == nullptr || gAnimSetClass.Get() == nullptr) {
        return "mevr dance load: no player controller, or DynamicLoadObject/AnimSet not found";
    }
    std::string const path = std::string("MEVR_Dances_") + MEVR_GAME_NAME_A + ".Dances";
    ue3::memory::OwnedString text(ue3::memory::Widen(path));
    if (!text.Valid()) {
        return "mevr dance load: the engine's allocator isn't known yet";
    }
    ue3::Params p(ue3::runtime::Get(), gDynamicLoadObject.Get());
    if (!p.Set("ObjectName", text.Get()) || !p.Set("ObjectClass", static_cast<ue3::Object*>(gAnimSetClass.Get())) || !p.SetBool("MayFail", true)) {
        return "mevr dance load: DynamicLoadObject's parameters couldn't be set";
    }
    ue3::runtime::Call(controller, gDynamicLoadObject.Get(), p);
    ue3::Object* const loaded = p.Return<ue3::Object*>().value_or(nullptr);
    gLoadedSet = ue3::Kept(loaded);
    if (loaded == nullptr) {
        return "couldn't load " + path + " (tools/dance-stage/build.ps1 builds and installs it; the game must be restarted after an install: its TOC)";
    }
    // The set as it came in, and filled from the package where it came in empty: the package's sequences (its own exports,
    // loaded whole) and the set data's bone tracks, in engine memory (the set's own arrays were empty, 2026-11-26).
    ue3::Reflection& r = ue3::runtime::Get();
    std::string const prefix = Lower(std::string("MEVR_Dances_") + MEVR_GAME_NAME_A + ".");
    std::vector<ue3::Object*> sequences;
    ue3::Object* data = nullptr;
    for (std::int32_t i = 0, n = r.ObjectCount(); i < n; ++i) {
        ue3::Object* const o = r.ObjectAt(i);
        if (o == nullptr || !r.IsAlive(o)) continue;
        std::string const objectPath = Lower(PathOf(o));
        if (objectPath.find(" " + prefix) == std::string::npos) continue;
        if (r.IsA(o, gSequenceClass.Get())) sequences.push_back(o);
        else if (gSetDataClass.Get() != nullptr && r.IsA(o, gSetDataClass.Get())) data = o;
    }
    auto count = [&](ue3::FieldRef& f, ue3::Object* o) {
        RawArray const* const a = o != nullptr ? static_cast<RawArray const*>(f.Address(o)) : nullptr;
        return a != nullptr ? a->count : -1;
    };
    auto fill = [&](ue3::FieldRef& f, void const* src, std::int32_t n, std::size_t stride) {
        RawArray* const a = static_cast<RawArray*>(f.Address(loaded));
        if (a == nullptr || a->count > 0 || n <= 0 || src == nullptr) return false;
        void* const mem = ue3::memory::Malloc(static_cast<std::size_t>(n) * stride);
        if (mem == nullptr) return false;
        std::memcpy(mem, src, static_cast<std::size_t>(n) * stride);
        *a = RawArray{mem, n, n};
        write_journal::Wrote("DanceStage.setArray", a, sizeof(RawArray));
        return true;
    };
    std::string facts = std::format(" (as loaded: {} sequence(s), {} track(s), {} translation bone(s); the package holds {} sequence(s), set data {})",
        count(gSetSequences, loaded), count(gSetTracks, loaded), count(gSetTranslation, loaded), sequences.size(), data != nullptr ? "found" : "none");
    if (fill(gSetSequences, sequences.data(), static_cast<std::int32_t>(sequences.size()), sizeof(ue3::Object*))) facts += "; sequences filled";
    if (data != nullptr) {
        if (RawArray const* const t = static_cast<RawArray const*>(gDataTracks.Address(data))) {
            if (fill(gSetTracks, t->data, t->count, sizeof(ue3::Name))) facts += "; tracks filled";
        }
        if (RawArray const* const t = static_cast<RawArray const*>(gDataTranslation.Address(data))) {
            if (fill(gSetTranslation, t->data, t->count, sizeof(ue3::Name))) facts += "; translation bones filled";
        }
    }
    std::string out = "loaded " + PathOf(loaded) + facts + ":";
    for (Dance const& d : Dances()) {
        out += std::format("\n  {} ({:.1f} s)", PathOf(d.sequence), gSequenceLength.Read<float>(d.sequence).value_or(0.0f));
    }
    log::Info("dance stage: {}", out);
    return out;
}

struct Character {
    ue3::Object* actor = nullptr;
    ue3::Object* body = nullptr;
};

// A stunt actor (ME3's conversation characters: the romance scenes' Liara and Miranda) or a pawn, by its name or meshes.
Character Find(std::string const& what, ue3::Object* world) {
    ue3::Reflection& r = ue3::runtime::Get();
    std::string const key = Lower(what);
    auto taken = [&](ue3::Object* a) {
        return std::any_of(gDancers.begin(), gDancers.end(), [&](Dancer const& d) { return d.actor.Live() == a; });
    };
    if (ue3::Class* const cls = gStuntClass.Get()) {
        for (std::int32_t i = 0, n = r.ObjectCount(); i < n; ++i) {
            ue3::Object* const o = r.ObjectAt(i);
            if (o == nullptr || !r.IsAlive(o) || !r.IsA(o, cls) || gWorldInfo.Read<ue3::Object*>(o).value_or(nullptr) != world || taken(o)) {
                continue;
            }
            ue3::Object* const body = gStuntBody.Read<ue3::Object*>(o).value_or(nullptr);
            ue3::Object* const hair = gStuntHair.Read<ue3::Object*>(o).value_or(nullptr);
            std::string const text = Lower(PathOf(o) + " " + (body != nullptr ? PathOf(player::SkeletalMesh(body)) : "") + " " +
                                           (hair != nullptr && r.IsAlive(hair) ? PathOf(player::SkeletalMesh(hair)) : ""));
            if (body != nullptr && text.find(key) != std::string::npos) {
                return {o, body};
            }
        }
    }
    ue3::Object* const playerPawn = PlayerPawn();
    int guard = 0;
    for (ue3::Object* p = gPawnList.Read<ue3::Object*>(world).value_or(nullptr); p != nullptr && guard < 512;
         p = gNextPawn.Read<ue3::Object*>(p).value_or(nullptr), ++guard) {
        if (!r.IsAlive(p)) {
            break;  // a level torn down under us leaves freed pawns in the list (CLAUDE.md, LivePawns)
        }
        if (p == playerPawn || taken(p)) {
            continue;
        }
        ue3::Object* const body = player::Mesh(p);
        ue3::Object* const hair = player::IsBioPawn(p) ? gPawnHair.Read<ue3::Object*>(p).value_or(nullptr) : nullptr;
        std::string const text = Lower(PathOf(p) + " " + (body != nullptr ? PathOf(player::SkeletalMesh(body)) : "") + " " +
                                       (hair != nullptr && r.IsAlive(hair) ? PathOf(player::SkeletalMesh(hair)) : ""));
        if (body != nullptr && text.find(key) != std::string::npos) {
            return {p, body};
        }
    }
    return {};
}

// The body's AnimNodeSequence a cutscene drives (MatineeAnim); the names of the others when there is none.
ue3::Object* MatineeNode(ue3::Object* body, std::string* others) {
    ue3::Reflection& r = ue3::runtime::Get();
    ue3::Class* const cls = gNodeSequenceClass.Get();
    if (cls == nullptr) {
        return nullptr;
    }
    for (std::int32_t i = 0, n = r.ObjectCount(); i < n; ++i) {
        ue3::Object* const o = r.ObjectAt(i);
        if (o == nullptr || !r.IsAlive(o) || !r.IsA(o, cls) || gNodeSkel.Read<ue3::Object*>(o).value_or(nullptr) != body) {
            continue;
        }
        auto const name = gNodeName.Read<ue3::Name>(o);
        std::string const text = name ? ue3::runtime::NameText(*name) : std::string("?");
        if (text == "MatineeAnim") {
            return o;
        }
        if (others != nullptr && others->size() < 400) {
            *others += " " + text;
        }
    }
    return nullptr;
}

ue3::Object* Gestures(ue3::Object* actor) {
    ue3::Reflection& r = ue3::runtime::Get();
    ue3::Class* const cls = gGesturesClass.Get();
    if (cls == nullptr) {
        return nullptr;
    }
    for (std::int32_t i = 0, n = r.ObjectCount(); i < n; ++i) {
        ue3::Object* const o = r.ObjectAt(i);
        if (o != nullptr && r.IsAlive(o) && r.IsA(o, cls) && r.OuterOf(o) == actor) {
            return o;
        }
    }
    return nullptr;
}

RawArray* SetsOf(ue3::Object* body) {
    return static_cast<RawArray*>(gMeshAnimSets.Address(body));
}

// The body's own sets plus `set` (ours, in engine memory), unless it already has it.
bool AddSet(Dancer& d, ue3::Object* set) {
    ue3::Object* const body = d.body.Live();
    RawArray* const sets = body != nullptr ? SetsOf(body) : nullptr;
    if (sets == nullptr) {
        return false;
    }
    for (std::int32_t i = 0; i < sets->count; ++i) {
        if (static_cast<ue3::Object**>(sets->data)[i] == set) {
            return true;
        }
    }
    bool const ours = d.ourSets != nullptr && sets->data == d.ourSets;
    std::int32_t const count = std::clamp(sets->count, 0, 256);
    void* const grown = ue3::memory::Malloc(static_cast<std::size_t>(count + 1) * sizeof(void*));
    if (grown == nullptr) {
        return false;
    }
    if (count > 0 && sets->data != nullptr) {
        std::memcpy(grown, sets->data, static_cast<std::size_t>(count) * sizeof(void*));
    }
    static_cast<ue3::Object**>(grown)[count] = set;
    if (!ours) {
        d.oldSets = *sets;
    }
    *sets = RawArray{grown, count + 1, count + 1};
    write_journal::Wrote("DanceStage.animSets", sets, sizeof(RawArray));
    if (ours) {
        ue3::memory::Free(d.ourSets);
    }
    d.ourSets = grown;
    d.set = ue3::Kept(set);
    gMeshAnimSetUpdated.WriteBool(body, true);
    return true;
}

void Play(Dancer& d, Dance const& dance) {
    ue3::Object* const node = d.node.Live();
    if (node == nullptr) {
        return;
    }
    AddSet(d, dance.set);
    auto const name = gSequenceName.Read<ue3::Name>(dance.sequence);
    if (!name) {
        return;
    }
    ue3::Name const seqName = *name;
    Call(gSetAnim, node, [](ue3::Params& p, void const* a) { p.Set("Sequence", *static_cast<ue3::Name const*>(a)); }, &seqName);
    struct Args {
        float rate;
    } args{static_cast<float>(d.rate)};
    Call(gPlayAnim, node, [](ue3::Params& p, void const* a) {
        p.SetBool("bLoop", true);
        p.Set("InRate", static_cast<Args const*>(a)->rate);
        p.Set("StartTime", 0.0f);
    }, &args);
}

// Every skeletal mesh component of hers shown: a romance scene's own Kismet shows them, and its events are off (the level
// streamed by `mevr dance stream`). Says what each was.
std::string ShowComponents(ue3::Object* actor) {
    ue3::Reflection& r = ue3::runtime::Get();
    std::string out;
    ue3::Class* const cls = gSkelComponentClass.Get();
    if (cls == nullptr) return out;
    for (std::int32_t i = 0, n = r.ObjectCount(); i < n; ++i) {
        ue3::Object* const o = r.ObjectAt(i);
        if (o == nullptr || !r.IsAlive(o) || !r.IsA(o, cls) || r.OuterOf(o) != actor) continue;
        bool const was = gHiddenGame.ReadBool(o).value_or(false);
        ue3::Object* const mesh = gComponentMesh.Read<ue3::Object*>(o).value_or(nullptr);
        bool const hide = false;
        Call(gComponentSetHidden, o, [](ue3::Params& p, void const* a) { p.SetBool("NewHidden", *static_cast<bool const*>(a)); }, &hide);
        out += std::format(" {}{}={}", PathOf(o).substr(PathOf(o).rfind('.') + 1), was ? "(was hidden)" : "", mesh != nullptr ? PathOf(mesh).substr(PathOf(mesh).rfind('.') + 1) : "no mesh");
    }
    return out;
}

// The surface under (x, y) from up to 1 m above z down to 2.5 m below it (world geometry and props; never a pawn or the
// dancer herself), or nothing.
std::optional<float> SurfaceUnder(ue3::Object* tracer, ue3::Object* self, float x, float y, float z) {
    ue3::Function* const fn = gTrace.Get();
    if (fn == nullptr || tracer == nullptr) return std::nullopt;
    ue3::Params p(ue3::runtime::Get(), fn);
    if (!p.Valid()) return std::nullopt;
    p.Set("TraceStart", ue3::Vector{x, y, z + 100.0f});
    p.Set("TraceEnd", ue3::Vector{x, y, z - 250.0f});
    p.SetBool("bTraceActors", true);
    if (!ue3::runtime::Call(tracer, fn, p)) return std::nullopt;
    ue3::Object* const hit = p.Return<ue3::Object*>().value_or(nullptr);
    if (hit == nullptr || hit == self || player::IsBioPawn(hit)) return std::nullopt;
    auto const at = p.Get<ue3::Vector>("HitLocation");
    return at ? std::optional<float>(at->z) : std::nullopt;
}

// On the arc in front of the player (or on the bed ahead), facing them, at the height of the surface there: the player's own
// height above their floor kept (whatever the actor's origin is, it stands as the player's does).
void Place(Dancer& d) {
    ue3::Object* const actor = d.actor.Live();
    ue3::Object* const pawn = PlayerPawn();
    auto const at = pawn != nullptr ? player::Location(pawn) : std::nullopt;
    auto const facing = pawn != nullptr ? player::Rotation(pawn) : std::nullopt;
    if (actor == nullptr || !at || !facing) {
        return;
    }
    bool const bed = d.slot == kBedSlot;
    if (bed) {
        // The bed: the nearest surface 30-80 units over the player's floor within 2.5 m (a grid of downward traces), its middle
        // (the hits within 1 m of the nearest one), facing the player. Her own spot can't be used: a romance level keeps its
        // actors at the origin until its matinee moves them.
        // The floor under the player, else the most common surface around (the player's own collision can answer the trace).
        auto floor = SurfaceUnder(pawn, actor, at->x, at->y, at->z);
        if (!floor) {
            std::vector<float> around;
            for (int k = 0; k < 16; ++k) {
                double const a = k * kPi / 8.0;
                if (auto z = SurfaceUnder(pawn, actor, at->x + static_cast<float>(60.0 * std::cos(a)), at->y + static_cast<float>(60.0 * std::sin(a)), at->z)) {
                    around.push_back(*z);
                }
            }
            if (around.empty()) {
                log::Info("dance stage: no floor under or around the player: the bed can't be found");
                return;
            }
            std::sort(around.begin(), around.end());
            floor = around.front();  // the lowest: the floor, not the bed's edge
        }
        std::vector<ue3::Vector> hits;
        float const step = 15.0f, reach = 250.0f;
        for (float dx = -reach; dx <= reach; dx += step) {
            for (float dy = -reach; dy <= reach; dy += step) {
                if (dx * dx + dy * dy > reach * reach || dx * dx + dy * dy < 40.0f * 40.0f) continue;
                auto const z = SurfaceUnder(pawn, actor, at->x + dx, at->y + dy, at->z);
                if (z && *z - *floor >= 30.0f && *z - *floor <= 80.0f) hits.push_back({at->x + dx, at->y + dy, *z});
            }
        }
        if (hits.empty()) {
            log::Info("dance stage: no surface 30-80 units over the floor within 2.5 m: no bed found, she stays in slot 0");
            d.slot = 0;
            Place(d);
            return;
        }
        auto dist2 = [&](ue3::Vector const& v) { return (v.x - at->x) * (v.x - at->x) + (v.y - at->y) * (v.y - at->y); };
        ue3::Vector const nearest = *std::min_element(hits.begin(), hits.end(), [&](auto const& l, auto const& r) { return dist2(l) < dist2(r); });
        double sx = 0, sy = 0, sz = 0;
        int n = 0;
        for (ue3::Vector const& h : hits) {
            if ((h.x - nearest.x) * (h.x - nearest.x) + (h.y - nearest.y) * (h.y - nearest.y) > 100.0f * 100.0f) continue;
            sx += h.x; sy += h.y; sz = std::max(sz, static_cast<double>(h.z)); ++n;
        }
        ue3::Vector to{static_cast<float>(sx / n), static_cast<float>(sy / n), 0.0f};
        to.z = at->z + (static_cast<float>(sz) - *floor);
        double const toward = std::atan2(at->y - to.y, at->x - to.x);
        ue3::Rotator face{};
        face.yaw = static_cast<std::int32_t>(std::lround(toward * 65536.0 / (2.0 * kPi))) & 0xFFFF;
        bool const hide = false;
        Call(gSetHidden, actor, [](ue3::Params& p, void const* a) { p.SetBool("bNewHidden", *static_cast<bool const*>(a)); }, &hide);
        if (ue3::Vector* const place = gLocation.In<ue3::Vector>(actor)) {
            *place = to;
            write_journal::Wrote("DanceStage.location", place, sizeof(ue3::Vector));
        }
        struct U {
            bool collision, transform;
        } u{false, true};
        Call(gForceUpdate, actor, [](ue3::Params& p, void const* a) {
            p.SetBool("bCollisionUpdate", static_cast<U const*>(a)->collision);
            p.SetBool("bTransformOnly", static_cast<U const*>(a)->transform);
        }, &u);
        Call(gSetRotation, actor, [](ue3::Params& p, void const* a) { p.Set("NewRotation", *static_cast<ue3::Rotator const*>(a)); }, &face);
        log::Info("dance stage: {} placed on the bed at ({:.0f}, {:.0f}, {:.0f}): {} of {} surface hits there, {:.0f} units over the floor",
            PathOf(actor), to.x, to.y, to.z, n, hits.size(), sz - *floor);
        return;
    }
    int const side = bed || d.slot == 0 ? 0 : ((d.slot % 2 == 1) ? 1 : -1) * ((d.slot + 1) / 2);
    double const yaw = static_cast<double>(facing->yaw) * (2.0 * kPi / 65536.0) + side * kSlotDeg * kPi / 180.0;
    double const distanceM = bed ? kBedM : kArcM;
    ue3::Vector to = *at;
    to.x += static_cast<float>(std::cos(yaw) * distanceM * engine::kUnitsPerMeter);
    to.y += static_cast<float>(std::sin(yaw) * distanceM * engine::kUnitsPerMeter);
    auto const playerFloor = SurfaceUnder(pawn, actor, at->x, at->y, at->z);
    auto const there = SurfaceUnder(pawn, actor, to.x, to.y, at->z);
    if (playerFloor && there) {
        to.z = at->z + (*there - *playerFloor);
    }
    log::Info("dance stage: {} placed {} at ({:.0f}, {:.0f}, {:.0f}){}", PathOf(actor), bed ? "on the bed" : std::format("in slot {}", d.slot),
        to.x, to.y, to.z, playerFloor && there ? std::format(", {:.0f} units over the player's floor", *there - *playerFloor) : std::string(", no surface found: the player's height"));
    ue3::Rotator face{};
    face.yaw = static_cast<std::int32_t>(std::lround((yaw + kPi) * 65536.0 / (2.0 * kPi))) & 0xFFFF;
    bool const hide = false;
    Call(gSetHidden, actor, [](ue3::Params& p, void const* a) { p.SetBool("bNewHidden", *static_cast<bool const*>(a)); }, &hide);
    ue3::Params move(ue3::runtime::Get(), gSetLocation.Get());
    bool placed = false;
    if (gSetLocation.Get() != nullptr) {
        move.Set("NewLocation", to);
        ue3::runtime::Call(actor, gSetLocation.Get(), move);
        placed = move.Return<bool>().value_or(false);
    }
    if (!placed) {
        // SetLocation refuses a far move into another part of the level (game/Hair's bring): written directly.
        if (ue3::Vector* const place = gLocation.In<ue3::Vector>(actor)) {
            *place = to;
            write_journal::Wrote("DanceStage.location", place, sizeof(ue3::Vector));
            struct U {
                bool collision, transform;
            } u{false, true};
            Call(gForceUpdate, actor, [](ue3::Params& p, void const* a) {
                p.SetBool("bCollisionUpdate", static_cast<U const*>(a)->collision);
                p.SetBool("bTransformOnly", static_cast<U const*>(a)->transform);
            }, &u);
        }
    }
    Call(gSetRotation, actor, [](ue3::Params& p, void const* a) { p.Set("NewRotation", *static_cast<ue3::Rotator const*>(a)); }, &face);
}

void PutBack(Dancer& d) {
    if (ue3::Object* const node = d.node.Live()) {
        Call(gStopAnim, node, nullptr, nullptr);
    }
    if (ue3::Object* const body = d.body.Live()) {
        if (RawArray* const sets = SetsOf(body); sets != nullptr && d.ourSets != nullptr && sets->data == d.ourSets) {
            *sets = d.oldSets;
            write_journal::Wrote("DanceStage.animSets", sets, sizeof(RawArray));
            gMeshAnimSetUpdated.WriteBool(body, true);
            ue3::memory::Free(d.ourSets);
        }
    }
    if (ue3::Object* const gestures = d.gestures.Live()) {
        gInMatinee.WriteBool(gestures, d.gesturesWas);
    }
    if (ue3::Object* const actor = d.actor.Live(); actor != nullptr && d.hiddenWas) {
        bool const hide = true;
        Call(gSetHidden, actor, [](ue3::Params& p, void const* a) { p.SetBool("bNewHidden", *static_cast<bool const*>(a)); }, &hide);
    }
}

void StopAll(char const* why) {
    if (gDancers.empty()) {
        return;
    }
    RoomRestore();
    for (Dancer& d : gDancers) {
        PutBack(d);
    }
    log::Info("dance stage: {} dancer(s) put back ({})", gDancers.size(), why);
    gDancers.clear();
    PublishDancers();
}

int FindDance(std::vector<Dance> const& dances, std::string const& what) {
    if (what == "any") {
        for (std::size_t i = 0; i < dances.size(); ++i) {
            if (std::none_of(gDancers.begin(), gDancers.end(), [&](Dancer const& d) { return d.dance == static_cast<int>(i); })) {
                return static_cast<int>(i);
            }
        }
        return dances.empty() ? -1 : static_cast<int>(gDancers.size() % dances.size());
    }
    std::string const key = Lower(what);
    for (std::size_t i = 0; i < dances.size(); ++i) {
        if (Lower(PathOf(dances[i].sequence)).find(key) != std::string::npos) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

std::string Add(std::istringstream& words) {
    std::string who, what;
    int slot = -1;
    double rate = 1.0;
    std::string slotText;
    words >> who >> what >> slotText;
    if (slotText == "bed") slot = kBedSlot;
    else if (!slotText.empty() && std::isdigit(static_cast<unsigned char>(slotText[0]))) slot = std::atoi(slotText.c_str());
    if (!(words >> rate)) rate = 1.0;
    if (who.empty() || what.empty()) {
        return "mevr dance add <who> <dance | any> [slot] [rate]";
    }
    if (!ue3::memory::Ready()) {
        return "the engine's allocator isn't known yet";
    }
    ue3::Object* const world = PlayerWorld();
    if (world == nullptr) {
        return "no player in a world";
    }
    if (gWorld != world) {
        StopAll("a new level");
        gWorld = world;
    }
    if (static_cast<int>(gDancers.size()) >= kMaxDancers) {
        return std::format("{} dancers already", kMaxDancers);
    }
    if (!SetLive()) {
        Load();  // in the same tick as the add: nothing holds the set until a body's AnimSets does
    }
    std::vector<Dance> const dances = Dances();
    if (dances.empty()) {
        return "no dance loaded (`mevr dance load` says why)";
    }
    int const dance = FindDance(dances, what);
    if (dance < 0) {
        return "no loaded dance holds '" + what + "' (`mevr dance list`)";
    }
    Character const c = Find(who, world);
    if (c.actor == nullptr) {
        return "no stunt actor or pawn (not already dancing) whose name or meshes hold '" + who + "' (stream her level in first)";
    }
    std::string others;
    ue3::Object* const node = MatineeNode(c.body, &others);
    if (node == nullptr) {
        return PathOf(c.actor) + " has no MatineeAnim node on its body; its sequence nodes:" + (others.empty() ? " none" : others);
    }
    if (slot == -1) {
        for (slot = 0; std::any_of(gDancers.begin(), gDancers.end(), [&](Dancer const& d) { return d.slot == slot; }); ++slot) {
        }
    }
    Dancer d;
    d.actor = ue3::Kept(c.actor);
    d.body = ue3::Kept(c.body);
    d.node = ue3::Kept(node);
    d.slot = slot;
    d.dance = dance;
    d.rate = rate;
    d.hiddenWas = gHidden.ReadBool(c.actor).value_or(false);
    ue3::Object* const gestures = Gestures(c.actor);
    d.gestures = ue3::Kept(gestures);
    if (gestures != nullptr) {
        d.gesturesWas = gInMatinee.ReadBool(gestures).value_or(false);
        gInMatinee.WriteBool(gestures, true);  // the gestures stand down, as in a cutscene
    }
    std::string const shown = ShowComponents(c.actor);
    log::Info("dance stage: {}'s components:{}", PathOf(c.actor), shown);
    d.home = player::Location(c.actor).value_or(ue3::Vector{});
    d.homeFacing = player::Rotation(c.actor).value_or(ue3::Rotator{});
    Place(d);
    Play(d, dances[static_cast<std::size_t>(dance)]);
    gDancers.push_back(d);
    PublishDancers();
    std::string const line = std::format("{} (body {}) dances {} in slot {} (rate {:.2f})", PathOf(c.actor), PathOf(player::SkeletalMesh(c.body)),
        PathOf(dances[static_cast<std::size_t>(dance)].sequence), slot, rate);
    log::Info("dance stage: {}", line);
    return line;
}

} // namespace

std::string Command(std::string const& args) {
    std::istringstream words(args);
    std::string verb;
    words >> verb;
    if (!ue3::runtime::Up()) {
        return "dance stage: the reflection layer isn't up";
    }
    if (verb == "load") {
        return Load();
    }
    if (verb == "list") {
        std::string out;
        for (Dance const& d : Dances()) {
            out += std::format("\n  {} ({:.1f} s) in {}", PathOf(d.sequence), gSequenceLength.Read<float>(d.sequence).value_or(0.0f), PathOf(d.set));
        }
        return out.empty() ? std::string("no dance loaded (`mevr dance load`)") : "dances:" + out;
    }
    if (verb == "add") {
        return Add(words);
    }
    if (verb == "stream") {
        std::string package;
        words >> package;
        return package.empty() ? std::string("mevr dance stream <streaming level's package>") : Stream(package);
    }
    if (verb == "pending") {
        return std::format("{} level(s) still loading", gPending.size());
    }
    if (verb == "head" || verb == "hair") {
        // `mevr dance hair <who> <mesh> [material]` is the same for the hair component; a mesh given by its full path
        // (`Package.Group.Name`) that isn't loaded is loaded from its package.
        // mevr dance head <who> <head mesh text> [material text]: a head on a dancer whose head the game never assembled (a stunt
        // actor spawned from a conversation archetype, its romance scene's Kismet off): the loaded mesh and material whose
        // paths hold the texts, the head following the body's pose.
        std::string who, meshText, matText;
        words >> who >> meshText >> matText;
        ue3::Reflection& r = ue3::runtime::Get();
        auto find = [&](ue3::Class* cls, std::string const& text) -> ue3::Object* {
            if (cls == nullptr || text.empty()) return nullptr;
            std::string const key = Lower(text);
            for (std::int32_t i = 0, n = r.ObjectCount(); i < n; ++i) {
                ue3::Object* const o = r.ObjectAt(i);
                if (o != nullptr && r.IsAlive(o) && r.IsA(o, cls) && Lower(PathOf(o)).find(key) != std::string::npos &&
                    PathOf(o).find("Default__") == std::string::npos) return o;
            }
            return nullptr;
        };
        std::string const key = Lower(who);
        for (Dancer& d : gDancers) {
            ue3::Object* const actor = d.actor.Live();
            ue3::Object* const body = d.body.Live();
            if (actor == nullptr || body == nullptr) continue;
            if (Lower(PathOf(actor) + " " + PathOf(player::SkeletalMesh(body))).find(key) == std::string::npos) continue;
            ue3::Object* const head = (verb == "hair" ? gStuntHair : gStuntHead).Read<ue3::Object*>(actor).value_or(nullptr);
            ue3::Object* mesh = find(gSkelMeshClass.Get(), meshText);
            if (mesh == nullptr && meshText.find('.') != std::string::npos) {
                mesh = LoadByPath(meshText, gSkelMeshClass.Get());  // not in memory: loaded from its package by the full path
            }
            ue3::Object* const mat = find(gMaterialInterfaceClass.Get(), matText);
            if (head == nullptr || mesh == nullptr) {
                return std::format("no head component ({}) or no loaded mesh holds '{}'", head != nullptr ? "found" : "none", meshText);
            }
            ue3::Params m(r, gSetSkeletalMesh.Get());
            m.Set("NewMesh", mesh);
            m.SetBool("bKeepSpaceBases", false);
            ue3::runtime::Call(head, gSetSkeletalMesh.Get(), m);
            if (mat != nullptr && gSetMaterial.Get() != nullptr) {
                ue3::Params q(r, gSetMaterial.Get());
                q.Set<std::int32_t>("ElementIndex", 0);
                q.Set<ue3::Object*>("Material", mat);
                ue3::runtime::Call(head, gSetMaterial.Get(), q);
            }
            if (gSetParentAnim.Get() != nullptr) {
                ue3::Params a(r, gSetParentAnim.Get());
                a.Set("NewParentAnimComp", body);
                ue3::runtime::Call(head, gSetParentAnim.Get(), a);
            }
            bool const hide = false;
            Call(gComponentSetHidden, head, [](ue3::Params& p, void const* x) { p.SetBool("NewHidden", *static_cast<bool const*>(x)); }, &hide);
            write_journal::Wrote("DanceStage.head", head, 0);
            return std::format("{}: {} {} with {}", PathOf(actor), verb, PathOf(mesh), mat != nullptr ? PathOf(mat) : std::string("its own material"));
        }
        return "nobody dancing holds '" + who + "'";
    }
    if (verb == "show") {
        std::string who;
        words >> who;
        std::string const key = Lower(who);
        for (Dancer& d : gDancers) {
            ue3::Object* const actor = d.actor.Live();
            ue3::Object* const body = d.body.Live();
            if (actor == nullptr || body == nullptr) continue;
            if (Lower(PathOf(actor) + " " + PathOf(player::SkeletalMesh(body))).find(key) != std::string::npos) {
                return PathOf(actor) + ":" + ShowComponents(actor);
            }
        }
        return "nobody dancing holds '" + who + "'";
    }
    if (verb == "move") {
        std::string who, where;
        words >> who >> where;
        std::string const key = Lower(who);
        for (Dancer& d : gDancers) {
            ue3::Object* const actor = d.actor.Live();
            ue3::Object* const body = d.body.Live();
            if (actor == nullptr || body == nullptr) continue;
            std::string const text = Lower(PathOf(actor) + " " + PathOf(player::SkeletalMesh(body)));
            if (!key.empty() && text.find(key) == std::string::npos) continue;
            d.slot = where == "bed" ? kBedSlot : std::atoi(where.c_str());
            Place(d);
            return PathOf(actor) + (d.slot == kBedSlot ? " moved onto the bed" : std::format(" moved to slot {}", d.slot));
        }
        return "mevr dance move <who> <slot | bed>: nobody dancing holds '" + who + "'";
    }
    if (verb == "cycle") {
        std::string what;
        words >> what;
        gCycleS = what == "off" ? 0.0 : std::max(5.0, std::atof(what.c_str()));
        return gCycleS > 0.0 ? std::format("each dancer goes on to the next dance every {:.0f} s", gCycleS) : std::string("the dances no longer change by themselves");
    }
    if (verb == "next") {
        std::vector<Dance> const dances = Dances();
        if (dances.empty() || gDancers.empty()) {
            return "nobody dances";
        }
        std::string out;
        for (Dancer& d : gDancers) {
            if (d.node.Live() == nullptr) continue;
            d.dance = (d.dance + 1) % static_cast<int>(dances.size());
            d.sinceChangeS = 0.0;
            Play(d, dances[static_cast<std::size_t>(d.dance)]);
            out += std::format("\n  {} dances {}", PathOf(d.actor.Live()), PathOf(dances[static_cast<std::size_t>(d.dance)].sequence));
        }
        return "next:" + out;
    }
    if (verb == "room") {
        return Room(words);
    }
    if (verb == "stop") {
        std::size_t const n = gDancers.size();
        StopAll("mevr dance stop");
        return std::format("{} dancer(s) put back", n);
    }
    if (verb.empty() || verb == "status") {
        return StatusJson();
    }
    return "mevr dance [load | list | add <who> <dance|any> [slot] [rate] | next | stop | room [list|clear|restore] [radius] | status]";
}

void Tick(double deltaSeconds) {
    if (!gPending.empty()) {
        StepPending(deltaSeconds);
    }
    if (gDancers.empty()) {
        return;
    }
    bool gone = PlayerWorld() != gWorld;
    for (Dancer const& d : gDancers) {
        gone = gone || d.actor.Live() == nullptr || d.body.Live() == nullptr || d.node.Live() == nullptr;
    }
    if (gone) {
        gRoom.clear();     // their props are gone with the level too
        gDancers.clear();  // a new level: its objects are gone (nothing of ours to put back in them)
        PublishDancers();
        log::Info("dance stage: the dancers are gone (a level change)");
        return;
    }
    if (gCycleS > 0.0) {
        std::vector<Dance> dances;
        for (Dancer& d : gDancers) {
            d.sinceChangeS += deltaSeconds;
            if (d.sinceChangeS < gCycleS) continue;
            if (dances.empty()) dances = Dances();
            if (dances.empty()) break;
            d.sinceChangeS = 0.0;
            d.dance = (d.dance + 1) % static_cast<int>(dances.size());
            Play(d, dances[static_cast<std::size_t>(d.dance)]);
            log::Info("dance stage: {} goes on to {}", PathOf(d.actor.Live()), PathOf(dances[static_cast<std::size_t>(d.dance)].sequence));
        }
    }
}

std::string StatusJson() {
    std::string out = std::format("{{\"dancers\": {}, \"set\": \"{}\", \"list\": [", gDancers.size(), PathOf(gLoadedSet.Live()));
    for (std::size_t i = 0; i < gDancers.size(); ++i) {
        Dancer const& d = gDancers[i];
        out += std::format("{}{{\"actor\": \"{}\", \"slot\": {}, \"dance\": {}}}", i == 0 ? "" : ", ", PathOf(d.actor.Live()), d.slot, d.dance);
    }
    return out + "]}";
}

void Shutdown() {
    gPending.clear();
    StopAll("shutdown");
    gLoadedSet = {};
}

} // namespace mevr::game::dance_stage
