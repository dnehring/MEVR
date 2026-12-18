// SPDX-License-Identifier: MIT
#include "game/AnimDriver.hpp"

#include "core/Ini.hpp"
#include "core/Log.hpp"
#include "core/Json.hpp"
#include "core/WriteJournal.hpp"
#include "core/ik/Clip.hpp"
#include "core/ik/Locomotion.hpp"
#include "engine/ClipPose.hpp"
#include "engine/HairPose.hpp"
#include "engine/XrToUnreal.hpp"
#include "game/Player.hpp"
#include "ue3/Handles.hpp"
#include "ue3/Memory.hpp"
#include "ue3/Params.hpp"
#include "ue3/Runtime.hpp"

#include <Windows.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <format>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

namespace mevr::game::anim_driver {
namespace {

ue3::ClassRef gStuntClass{"SFXGame.SFXStuntActor", ue3::kEveryGame};
ue3::FieldRef gStuntBody{"SFXGame.SFXStuntActor", "BodyMesh", ue3::kEveryGame};
ue3::FieldRef gStuntHair{"SFXGame.SFXStuntActor", "HairMesh", ue3::kEveryGame};
ue3::ClassRef gGesturesClass{"SFXGame.SFXModule_Gestures", ue3::kEveryGame};
ue3::FieldRef gInMatinee{"SFXGame.SFXModule_Gestures", "m_bInMatinee", ue3::kEveryGame};
ue3::ClassRef gSequenceClass{"Engine.AnimSequence", ue3::kEveryGame};
ue3::ClassRef gAnimSetClass{"Engine.AnimSet", ue3::kEveryGame};
ue3::FieldRef gSetSequences{"Engine.AnimSet", "Sequences", ue3::kEveryGame};
ue3::FieldRef gSequenceName{"Engine.AnimSequence", "SequenceName", ue3::kEveryGame};
ue3::FieldRef gSequenceLength{"Engine.AnimSequence", "SequenceLength", ue3::kEveryGame};
ue3::ClassRef gNodeSequenceClass{"Engine.AnimNodeSequence", ue3::kEveryGame};
ue3::FieldRef gNodeName{"Engine.AnimNode", "NodeName", ue3::kEveryGame};
ue3::FieldRef gNodeSkel{"Engine.AnimObject", "SkelComponent", ue3::kEveryGame};
ue3::FieldRef gNodeTime{"Engine.AnimNodeSequence", "CurrentTime", ue3::kEveryGame};
ue3::FieldRef gMeshAnimSets{"Engine.SkeletalMeshComponent", "AnimSets", ue3::kEveryGame};
ue3::FieldRef gMeshAnimSetUpdated{"Engine.SkeletalMeshComponent", "bAnimSetUpdated", ue3::kEveryGame};
ue3::FieldRef gWorldInfo{"Engine.Actor", "WorldInfo", ue3::kEveryGame};
ue3::FieldRef gPawnList{"Engine.WorldInfo", "PawnList", ue3::kEveryGame};
ue3::FieldRef gTimeDilation{"Engine.WorldInfo", "TimeDilation", ue3::kEveryGame};
ue3::FieldRef gNextPawn{"Engine.Pawn", "NextPawn", ue3::kEveryGame};
ue3::FieldRef gPawnHair{"SFXGame.BioPawn", "m_oHairMesh", ue3::kEveryGame};
ue3::FunctionRef gSetAnim{"Engine.AnimNodeSequence.SetAnim", ue3::kEveryGame};
ue3::FunctionRef gPlayAnim{"Engine.AnimNodeSequence.PlayAnim", ue3::kEveryGame};
ue3::FunctionRef gStopAnim{"Engine.AnimNodeSequence.StopAnim", ue3::kEveryGame};
ue3::FunctionRef gSetPosition{"Engine.AnimNodeSequence.SetPosition", ue3::kEveryGame};
ue3::FunctionRef gSetLocation{"Engine.Actor.SetLocation", ue3::kEveryGame};
ue3::FunctionRef gSetRotation{"Engine.Actor.SetRotation", ue3::kEveryGame};

constexpr double kPi = 3.14159265358979323846;

// An engine TArray's header.
struct RawArray {
    void* data;
    std::int32_t count;
    std::int32_t max;
};

struct Driven {
    ue3::Kept actor;
    ue3::Kept body;
    ue3::Kept node;                    // the body's MatineeAnim AnimNodeSequence
    ue3::Kept gestures;                // its gestures module (m_bInMatinee set while driven), or empty
    bool gesturesWas = false;
    RawArray oldSets{};                // the body's own AnimSets, put back at the end
    void* ourSets = nullptr;           // the array we gave it (engine memory)
    std::string sequence;
    double rate = 1.0;
    double walkMS = 0.0;
    double rangeM = 3.0;
    ue3::Vector origin{};
    double yaw = 0.0;                  // radians, the walk's direction
    double along = 0.0;                // metres from the origin
    // A straightened arc's clip (Clip::turnRadiusUnits): she runs on round its circle, turning by yawPerUnit as she goes
    // (no turnarounds, no range), from `pos`.
    double yawPerUnit = 0.0;
    ue3::Vector pos{};
    int direction = 1;
    bool paused = false;
    int turns = 0;
    // The facing shown: eased toward the wanted one (the turn, the walk's turnaround) at kTurnRadPerS, never at once (an
    // instant 90 or 180 degrees reset the hair simulation: the owner, 2026-11-19).
    double shownFacing = 0.0;
    std::shared_ptr<ik::clip::Clip const> clip;  // a generated clip played by engine/ClipPose (no node, no animation sets)
    // The movement driver (`mevr anim move`): the game moves the character; each tick the run nearest its speed and turning
    // is shown (ik::locomotion), at the rate that matches its stride, through engine/ClipPose. Nothing of the actor is moved.
    bool follow = false;
    // An aim stance (`mevr anim stance`): a clip in place under the game's aim; the game keeps her place and facing.
    bool stance = false;
    std::vector<std::shared_ptr<ik::clip::Clip const>> moveSet;
    std::optional<ik::locomotion::Chooser> chooser;
    ik::locomotion::Sampler sampler;
    ik::locomotion::Motion motion;
    int shown = -1;                    // the set's clip shown, -1 the game's own animation
    double moveRate = 1.0;
    int switches = 0;
};
std::optional<Driven> gDriven;
constexpr double kTurnRadPerS = 240.0 * 3.14159265358979323846 / 180.0;
// The character's own facing when it was first driven: a clip's `turn` is from it, not from where the last clip left it (so
// 0, 90 and 180 are facing the player, side-on and facing away whatever played before).
ue3::Kept gBaseActor;
double gBaseYaw = 0.0;
double gSlowmo = 1.0;  // `mevr anim slowmo`: our clip, hair and walk all at this share of real time (footage)
ue3::Object const* gWorld = nullptr;

std::string Lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

std::string PathOf(ue3::Object const* object) {
    return object != nullptr ? ue3::runtime::FullName(object) : std::string("none");
}

ue3::Object* PlayerWorld() {
    ue3::Object* const controller = player::Controller();
    ue3::Object* const pawn = controller != nullptr ? player::Pawn(controller) : nullptr;
    return pawn != nullptr ? gWorldInfo.Read<ue3::Object*>(pawn).value_or(nullptr) : nullptr;
}

// The first stunt actor in the world whose name, hair or body mesh holds the text.
ue3::Object* FindActor(std::string const& what, ue3::Object* world) {
    ue3::Reflection& r = ue3::runtime::Get();
    ue3::Class* const cls = gStuntClass.Get();
    if (cls == nullptr) {
        return nullptr;
    }
    std::string const key = Lower(what);
    for (std::int32_t i = 0, n = r.ObjectCount(); i < n; ++i) {
        ue3::Object* const o = r.ObjectAt(i);
        if (o == nullptr || !r.IsAlive(o) || !r.IsA(o, cls) || gWorldInfo.Read<ue3::Object*>(o).value_or(nullptr) != world) {
            continue;
        }
        ue3::Object* const body = gStuntBody.Read<ue3::Object*>(o).value_or(nullptr);
        ue3::Object* const hair = gStuntHair.Read<ue3::Object*>(o).value_or(nullptr);
        std::string const text = Lower(PathOf(o) + " " + (body != nullptr ? PathOf(player::SkeletalMesh(body)) : "") + " " +
                                       (hair != nullptr ? PathOf(player::SkeletalMesh(hair)) : ""));
        if (text.find(key) != std::string::npos) {
            return o;
        }
    }
    return nullptr;
}

// A character to play a clip on: an ME3 conversation character (its BodyMesh), else a pawn (its Mesh: ME2's Miranda, a
// squadmate, anyone in the world's pawn list but the player), by its name or its body or hair mesh.
struct Character {
    ue3::Object* actor = nullptr;
    ue3::Object* body = nullptr;
};
Character FindCharacter(std::string const& what, ue3::Object* world) {
    if (ue3::Object* const stunt = FindActor(what, world)) {
        return {stunt, gStuntBody.Read<ue3::Object*>(stunt).value_or(nullptr)};
    }
    ue3::Object* const controller = player::Controller();
    ue3::Object* const playerPawn = controller != nullptr ? player::Pawn(controller) : nullptr;
    std::string const key = Lower(what);
    int guard = 0;
    for (ue3::Object* p = gPawnList.Read<ue3::Object*>(world).value_or(nullptr); p != nullptr && guard < 512;
         p = gNextPawn.Read<ue3::Object*>(p).value_or(nullptr), ++guard) {
        if (!ue3::runtime::IsAlive(p)) {
            break;  // a level torn down under us leaves freed pawns in the list (CLAUDE.md, LivePawns)
        }
        if (p == playerPawn) {
            continue;
        }
        ue3::Object* const body = player::Mesh(p);
        ue3::Object* const hair = player::IsBioPawn(p) ? gPawnHair.Read<ue3::Object*>(p).value_or(nullptr) : nullptr;
        std::string const text = Lower(PathOf(p) + " " + (body != nullptr ? PathOf(player::SkeletalMesh(body)) : "") + " " +
                                       (hair != nullptr && ue3::runtime::IsAlive(hair) ? PathOf(player::SkeletalMesh(hair)) : ""));
        if (body != nullptr && text.find(key) != std::string::npos) {
            return {p, body};
        }
    }
    return {};
}

ue3::Object* FindSequence(std::string const& what) {
    ue3::Reflection& r = ue3::runtime::Get();
    ue3::Class* const cls = gSequenceClass.Get();
    if (cls == nullptr) {
        return nullptr;
    }
    std::string const key = Lower(what);
    for (std::int32_t i = 0, n = r.ObjectCount(); i < n; ++i) {
        ue3::Object* const o = r.ObjectAt(i);
        if (o != nullptr && r.IsAlive(o) && r.IsA(o, cls) && PathOf(o).find("Default__") == std::string::npos &&
            Lower(PathOf(o)).find(key) != std::string::npos) {
            return o;
        }
    }
    return nullptr;
}

// The body's AnimNodeSequence named MatineeAnim (what a cutscene drives).
ue3::Object* FindMatineeNode(ue3::Object* body) {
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
        if (auto const name = gNodeName.Read<ue3::Name>(o); name && ue3::runtime::NameText(*name) == "MatineeAnim") {
            return o;
        }
    }
    return nullptr;
}

ue3::Object* FindGestures(ue3::Object* actor) {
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

// The AnimSet that holds a sequence: ME3 cooks a sequence as <package>.<set>_<sequence>, its outer the package, so the set
// is found by its Sequences list (putting the package in a body's AnimSets crashed SetAnim, 2026-11-19).
ue3::Object* SetOf(ue3::Object* sequence) {
    ue3::Reflection& r = ue3::runtime::Get();
    ue3::Class* const cls = gAnimSetClass.Get();
    if (cls == nullptr) {
        return nullptr;
    }
    if (ue3::Object* const outer = r.OuterOf(sequence); outer != nullptr && r.IsA(outer, cls)) {
        return outer;
    }
    for (std::int32_t i = 0, n = r.ObjectCount(); i < n; ++i) {
        ue3::Object* const o = r.ObjectAt(i);
        if (o == nullptr || !r.IsAlive(o) || !r.IsA(o, cls)) {
            continue;
        }
        auto const list = gSetSequences.ElementsOf(o, 4096);
        if (!list) {
            continue;
        }
        for (std::int32_t k = 0; k < list->count; ++k) {
            if (*static_cast<ue3::Object**>(list->At(k)) == sequence) {
                return o;
            }
        }
    }
    return nullptr;
}

RawArray* SetsOf(ue3::Object* body) {
    return static_cast<RawArray*>(gMeshAnimSets.Address(body));
}

bool CallNode(ue3::FunctionRef& ref, ue3::Object* node, void (*fill)(ue3::Params&, void const*), void const* arg) {
    ue3::Function* const f = ref.Get();
    if (f == nullptr || node == nullptr) {
        return false;
    }
    ue3::Params p(ue3::runtime::Get(), f);
    if (fill != nullptr) {
        fill(p, arg);
    }
    return ue3::runtime::Call(node, f, p);
}

void PutBack(char const* why) {
    if (!gDriven) {
        return;
    }
    Driven& d = *gDriven;
    if (d.clip != nullptr || d.follow) {
        engine::clip_pose::Stop();
    }
    if (ue3::Object* const node = d.node.Live()) {
        CallNode(gStopAnim, node, nullptr, nullptr);
    }
    if (ue3::Object* const body = d.body.Live()) {
        if (RawArray* const sets = SetsOf(body); sets != nullptr && sets->data == d.ourSets) {
            *sets = d.oldSets;
            write_journal::Wrote("AnimDriver.animSets", sets, sizeof(RawArray));
            gMeshAnimSetUpdated.WriteBool(body, true);
            ue3::memory::Free(d.ourSets);
        }
    }
    if (ue3::Object* const gestures = d.gestures.Live()) {
        gInMatinee.WriteBool(gestures, d.gesturesWas);
    }
    log::Info("anim driver: {} stopped ({}); its own animation sets put back", PathOf(d.actor.Live()), why);
    gDriven.reset();
}

std::string List(std::string const& what) {
    ue3::Reflection& r = ue3::runtime::Get();
    ue3::Class* const cls = gSequenceClass.Get();
    if (cls == nullptr) {
        return "Engine.AnimSequence not found";
    }
    std::string const key = Lower(what);
    std::string out;
    int total = 0;
    for (std::int32_t i = 0, n = r.ObjectCount(); i < n; ++i) {
        ue3::Object* const o = r.ObjectAt(i);
        if (o == nullptr || !r.IsAlive(o) || !r.IsA(o, cls)) {
            continue;
        }
        std::string const path = PathOf(o);
        if (path.find("Default__") != std::string::npos || Lower(path).find(key) == std::string::npos) {
            continue;
        }
        if (++total <= 80) {
            out += std::format("\n  {} ({:.2f} s)", path, gSequenceLength.Read<float>(o).value_or(0.0f));
        }
    }
    return std::format("{} loaded animation(s) hold '{}'{}{}", total, what, out, total > 80 ? "\n  ..." : "");
}

std::string Play(std::istringstream& words) {
    std::string who, what;
    double rate = 1.0, walk = 0.0, range = 3.0;
    words >> who >> what;
    if (!(words >> rate)) {
        rate = 1.0;
    }
    if (!(words >> walk)) {
        walk = 0.0;
    }
    if (!(words >> range)) {
        range = 3.0;
    }
    if (who.empty() || what.empty()) {
        return "mevr anim play <who> <sequence text> [rate] [walk m/s] [range m]";
    }
    if (!ue3::memory::Ready()) {
        return "the engine's allocator isn't known yet";
    }
    ue3::Object* const world = PlayerWorld();
    if (world == nullptr) {
        return "no player in a world";
    }
    PutBack("a new play");
    ue3::Object* const actor = FindActor(who, world);
    if (actor == nullptr) {
        return "no stunt actor in this world holds '" + who + "' (only ME3's conversation characters for now)";
    }
    ue3::Object* const body = gStuntBody.Read<ue3::Object*>(actor).value_or(nullptr);
    ue3::Object* const node = body != nullptr ? FindMatineeNode(body) : nullptr;
    if (node == nullptr) {
        return PathOf(actor) + " has no MatineeAnim node on its body";
    }
    ue3::Object* const sequence = FindSequence(what);
    if (sequence == nullptr) {
        return "no loaded animation holds '" + what + "' (`mevr anim list <text>`)";
    }
    ue3::Object* const set = SetOf(sequence);
    auto const name = gSequenceName.Read<ue3::Name>(sequence);
    RawArray* const sets = SetsOf(body);
    if (set == nullptr || !name || sets == nullptr) {
        return "no AnimSet holds " + PathOf(sequence) + ", or its name or the body's AnimSets can't be read";
    }
    // The body's sets plus the animation's, in an array of ours (theirs put back by stop).
    std::int32_t const count = std::clamp(sets->count, 0, 256);
    void* const ours = ue3::memory::Malloc(static_cast<std::size_t>(count + 1) * sizeof(void*));
    if (ours == nullptr) {
        return "couldn't allocate the animation sets";
    }
    if (count > 0 && sets->data != nullptr) {
        std::memcpy(ours, sets->data, static_cast<std::size_t>(count) * sizeof(void*));
    }
    static_cast<ue3::Object**>(ours)[count] = set;
    Driven d;
    d.actor = ue3::Kept(actor);
    d.body = ue3::Kept(body);
    d.node = ue3::Kept(node);
    d.oldSets = *sets;
    d.ourSets = ours;
    *sets = RawArray{ours, count + 1, count + 1};
    write_journal::Wrote("AnimDriver.animSets", sets, sizeof(RawArray));
    gMeshAnimSetUpdated.WriteBool(body, true);
    ue3::Object* const gestures = FindGestures(actor);
    d.gestures = ue3::Kept(gestures);
    if (gestures != nullptr) {
        d.gesturesWas = gInMatinee.ReadBool(gestures).value_or(false);
        gInMatinee.WriteBool(gestures, true);  // the gestures stand down, as in a cutscene
    }
    ue3::Name const seqName = *name;
    CallNode(gSetAnim, node, [](ue3::Params& p, void const* a) { p.Set("Sequence", *static_cast<ue3::Name const*>(a)); }, &seqName);
    struct PlayArgs {
        double rate;
    } playArgs{rate};
    CallNode(gPlayAnim, node, [](ue3::Params& p, void const* a) {
        p.SetBool("bLoop", true);
        p.Set("InRate", static_cast<float>(static_cast<PlayArgs const*>(a)->rate));
        p.Set("StartTime", 0.0f);
    }, &playArgs);
    d.sequence = PathOf(sequence);
    d.rate = rate;
    d.walkMS = std::max(0.0, walk);
    d.rangeM = std::max(0.5, range);
    d.origin = player::Location(actor).value_or(ue3::Vector{});
    d.yaw = static_cast<double>(player::Rotation(actor).value_or(ue3::Rotator{}).yaw) * (2.0 * kPi / 65536.0);
    d.shownFacing = d.yaw;
    gDriven = d;
    gWorld = world;
    log::Info("anim driver: {} plays {} (rate {:.2f}, walk {:.2f} m/s over {:.1f} m)", PathOf(actor), d.sequence, rate, d.walkMS, d.rangeM);
    return std::format("{} plays {} from {} (rate {:.2f}, looping){}", PathOf(actor), d.sequence, PathOf(set), rate,
        d.walkMS > 0.0 ? std::format(", walking {:.2f} m/s back and forth over {:.1f} m", d.walkMS, d.rangeM) : std::string());
}

// The clip files: tools/motion/ardy-clip.py writes <motion>/<name>/<name>.mevrclip.json (MEVR_MOTION_DIR, else
// %LOCALAPPDATA%\MEVR\motion); a path to a .mevrclip.json works too.
std::filesystem::path ClipFile(std::string const& name) {
    std::filesystem::path const direct(name);
    if (direct.extension() == ".json" && std::filesystem::exists(direct)) {
        return direct;
    }
    char buffer[MAX_PATH] = {};
    std::filesystem::path root;
    if (GetEnvironmentVariableA("MEVR_MOTION_DIR", buffer, MAX_PATH) > 0) {
        root = buffer;
    } else if (GetEnvironmentVariableA("LOCALAPPDATA", buffer, MAX_PATH) > 0) {
        root = std::filesystem::path(buffer) / "MEVR" / "motion";
    }
    return root / name / (name + ".mevrclip.json");
}

void Place(Driven& d);

std::shared_ptr<ik::clip::Clip const> LoadClip(std::string const& name, std::string* error) {
    return LoadInstalledClip(ClipFile(name), error);
}

std::shared_ptr<ik::clip::Clip const> ReadClip(std::filesystem::path const& file, std::string* error) {
    std::ifstream in(file, std::ios::binary);
    if (!in) {
        *error = "cannot open animation clip " + ini::Utf8(file.filename());
        return nullptr;
    }
    std::string const text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    std::optional<json::Value> const parsed = json::Parse(text, error);
    std::optional<ik::clip::Clip> loaded = parsed ? ik::clip::Load(*parsed, error) : std::nullopt;
    if (!loaded) {
        *error = ini::Utf8(file.filename()) + ": " + *error;
        return nullptr;
    }
    return std::make_shared<ik::clip::Clip const>(std::move(*loaded));
}

// A clip's pace: metres a second at rate 1 (its loop's travel over its length).
double PaceMS(ik::clip::Clip const& c) {
    return c.LoopSeconds() > 0.0 ? c.TravelPerLoop() / engine::kUnitsPerMeter / c.LoopSeconds() : 0.0;
}

std::string PlayClip(std::istringstream& words) {
    std::string who, name, walkText;
    double rate = 1.0, range = 3.0, turnDeg = 0.0;
    words >> who >> name;
    if (!(words >> rate)) {
        rate = 1.0;
    }
    words >> walkText;
    if (!(words >> range)) {
        range = 3.0;
    }
    if (!(words >> turnDeg)) {
        turnDeg = 0.0;  // turned from the character's own facing before walking: 90 walks across the player's view
    }
    if (who.empty() || name.empty()) {
        return "mevr anim clip <who> <clip name or .mevrclip.json> [rate] [walk m/s | auto] [range m] [turn deg]";
    }
    ue3::Object* const world = PlayerWorld();
    if (world == nullptr) {
        return "no player in a world";
    }
    PutBack("a new play");
    std::filesystem::path const file = ClipFile(name);
    std::string error;
    std::shared_ptr<ik::clip::Clip const> const clip = LoadClip(name, &error);
    if (clip == nullptr) {
        return error;
    }
    Character const character = FindCharacter(who, world);
    ue3::Object* const actor = character.actor;
    ue3::Object* const body = character.body;
    if (body == nullptr) {
        return "no conversation character or pawn in this world holds '" + who + "' in its name or its body or hair mesh";
    }
    double const pace = PaceMS(*clip);
    double walk = 0.0;
    if (walkText == "auto") {
        walk = pace * rate;
    } else if (!walkText.empty()) {
        try {
            walk = std::stod(walkText);
        } catch (...) {
            walk = 0.0;
        }
    }
    engine::clip_pose::Play(body, clip, rate);
    Driven d;
    d.actor = ue3::Kept(actor);
    d.body = ue3::Kept(body);
    d.clip = clip;
    d.sequence = "clip " + clip->name;
    d.rate = rate;
    d.walkMS = std::max(0.0, walk);
    d.rangeM = std::max(0.5, range);
    d.origin = player::Location(actor).value_or(ue3::Vector{});
    double const nowYaw = static_cast<double>(player::Rotation(actor).value_or(ue3::Rotator{}).yaw) * (2.0 * kPi / 65536.0);
    if (actor != gBaseActor.Live()) {
        gBaseActor = ue3::Kept(actor);
        gBaseYaw = nowYaw;
    }
    d.yaw = gBaseYaw + turnDeg * kPi / 180.0;
    d.shownFacing = nowYaw;  // turns from where it stands now, eased (Tick)
    d.pos = d.origin;
    d.yawPerUnit = d.walkMS > 0.0 ? clip->YawPerUnit() : 0.0;
    gDriven = d;
    gWorld = world;
    log::Info("anim driver: {} plays the clip {} ({} frames, loop {}..{}, {:.2f} m/s in the clip), rate {:.2f}, walk {:.2f} m/s",
        PathOf(actor), ini::Utf8(file), clip->frames, clip->loopStart, clip->loopEnd, pace, rate, d.walkMS);
    double const turnDegPerS = d.yawPerUnit * d.walkMS * engine::kUnitsPerMeter * 180.0 / kPi;
    std::string const how = d.walkMS <= 0.0 ? std::string()
        : d.yawPerUnit != 0.0 ? std::format(", running {:.2f} m/s round a {:.1f} m arc to her {} ({:.0f} deg/s)", d.walkMS,
                                    std::abs(clip->turnRadiusUnits) / engine::kUnitsPerMeter,
                                    clip->turnRadiusUnits > 0.0 ? "left" : "right", std::abs(turnDegPerS))
        : std::format(", walking {:.2f} m/s back and forth over {:.1f} m", d.walkMS, d.rangeM);
    return std::format("{} plays the clip {} (loop {}..{}, {:.2f} s; the clip walks {:.2f} m/s){}", PathOf(actor), clip->name,
        clip->loopStart, clip->loopEnd, clip->LoopSeconds(), pace, how);
}

// `mevr anim stance <who> [clip | me2 | me3] [turn deg] [twist share]`: an aim stance under the game's aim (tools/motion/README.md
// "Aim stances"): the clip's legs, hips and lower back; the hips turned `turn` degrees to her right (bladed: the left side ahead
// for a right-handed shot) and the lower back `twist` of that; the chest and all above it (arms, gun, head) on the rotation the
// game composed, so the gun points where the AI aims. She stays where the game puts her and faces where it turns her.
std::string PlayStance(std::istringstream& words) {
    std::string who, clip = "me2", word;
    double turnDeg = 25.0, twist = 0.5;
    words >> who;
    if (words >> word) {
        clip = word;
    }
    if (!(words >> turnDeg)) {
        turnDeg = 25.0;
    }
    if (!(words >> twist)) {
        twist = 0.5;
    }
    if (who.empty()) {
        return "mevr anim stance <who> [clip | me2 | me3] [hips turn deg, + her right: 25] [lower back share: 0.5]";
    }
    if (clip == "me2" || clip == "me3") {
        clip = "aim-stance-a-" + clip;
    }
    std::istringstream play(who + " " + clip + " 1");
    std::string const said = PlayClip(play);
    if (!gDriven || gDriven->clip == nullptr) {
        return said;
    }
    engine::clip_pose::Stance stance;
    // The whole body the clip's but the arms below the collars (put back on the game's gun) and the head (the game's look):
    // the game's armed upper body on an upright stance hunched her shoulders (the owner, 2026-12-05: "very strange and
    // unnatural").
    stance.play = {"Pelvis", "LowerBack", "Chest", "Chest1", "Chest2", "Neck", "LeftCollar", "RightCollar", "LeftHip", "LeftKnee",
        "LeftAnkle", "LeftToe", "RightHip", "RightKnee", "RightAnkle", "RightToe"};
    stance.keep = {"Head"};
    stance.chestBone = "Chest";
    stance.arms[0][0] = "LeftShoulder";
    stance.arms[0][1] = "LeftElbow";
    stance.arms[0][2] = "LeftWrist";
    stance.arms[1][0] = "RightShoulder";
    stance.arms[1][1] = "RightElbow";
    stance.arms[1][2] = "RightWrist";
    stance.gripAnchor = "Chest2";
    stance.turnBone = "Pelvis";
    stance.turnDeg = std::clamp(turnDeg, -90.0, 90.0);
    stance.twistBone = "LowerBack";
    stance.twistShare = std::clamp(twist, 0.0, 1.0);
    // The game's armed poses turn her toward the aim, away from the pawn's facing: the hips are laid on its shoulders first.
    stance.alignFrom[0] = "LeftHip";
    stance.alignFrom[1] = "RightHip";
    stance.alignTo[0] = "LeftShoulder";
    stance.alignTo[1] = "RightShoulder";
    engine::clip_pose::SetStance(stance);
    gDriven->stance = true;
    gDriven->sequence = std::format("stance {} (hips {:+.0f} deg, lower back {:.2f} of it)", gDriven->clip->name, stance.turnDeg,
        stance.twistShare);
    log::Info("anim driver: {} stands in the {}", PathOf(gDriven->actor.Live()), gDriven->sequence);
    return std::format("{} stands in the {}: the body the clip's, the arms put on the game's gun, the head the game's look",
        PathOf(gDriven->actor.Live()), gDriven->sequence);
}

// `mevr anim move <who> [set] [clip ...]`: the set's runs (tools/motion/README.md "The movement driver"): by default the
// jog and the run, straight and on 6, 3 and 1.5 m arcs to each side, retargeted for the skeleton named by `set` (me2, me3).
std::string PlayMove(std::istringstream& words) {
    std::string who, set = "me2";
    words >> who;
    if (who.empty()) {
        return "mevr anim move <who> [set: me2 | me3] [clip ...]";
    }
    std::string word;
    std::vector<std::string> names;
    if (words >> word) {
        set = word;
    }
    while (words >> word) {
        names.push_back(word);
    }
    if (names.empty()) {
        names = {"prun-02", "pjog-03"};
        for (char const* gait : {"run", "jog"}) {
            for (char const* side : {"L", "R"}) {
                for (char const* radius : {"6", "3", "1p5"}) {
                    names.push_back(std::format("arc-{}-{}{}", gait, side, radius));
                }
                // The directions (README "Directions"): the follow AI moves her diagonally or sideways while she faces Shepard.
                for (char const* angle : {"45", "90", "135"}) {
                    names.push_back(std::format("dir-{}-{}{}", gait, side, angle));
                }
            }
            names.push_back(std::format("dir-{}-B180", gait));
        }
        for (std::string& n : names) {
            n += "-" + set;
        }
    }
    ue3::Object* const world = PlayerWorld();
    if (world == nullptr) {
        return "no player in a world";
    }
    PutBack("a new play");
    Character const character = FindCharacter(who, world);
    if (character.body == nullptr) {
        return "no conversation character or pawn in this world holds '" + who + "' in its name or its body or hair mesh";
    }
    Driven d;
    std::vector<ik::locomotion::Gait> gaits;
    std::string missing, listed;
    for (std::string const& name : names) {
        std::string error;
        std::shared_ptr<ik::clip::Clip const> clip = LoadClip(name, &error);
        double const pace = clip != nullptr ? PaceMS(*clip) : 0.0;
        if (clip == nullptr || !(pace > 0.1)) {
            missing += " " + name;
            continue;
        }
        double const curvature = clip->turnRadiusUnits != 0.0 ? engine::kUnitsPerMeter / clip->turnRadiusUnits : 0.0;
        double const direction = clip->TravelDirection();
        gaits.push_back({pace, curvature, direction});
        listed += std::format("\n  {} {:.2f} m/s, {}, {:+.0f} deg{}", clip->name, pace,
            curvature == 0.0 ? std::string("straight")
                             : std::format("{:.1f} m to her {}", std::abs(1.0 / curvature), curvature > 0.0 ? "left" : "right"),
            direction * 180.0 / kPi, clip->HasPhase() ? "" : " (no stride phase: tools/motion phase)");
        d.moveSet.push_back(std::move(clip));
    }
    if (d.moveSet.empty()) {
        return "none of the set's clips could be loaded:" + missing;
    }
    d.actor = ue3::Kept(character.actor);
    d.body = ue3::Kept(character.body);
    d.follow = true;
    d.chooser.emplace(std::move(gaits));
    d.sequence = "move " + set;
    gDriven = std::move(d);
    gWorld = world;
    log::Info("anim driver: {} moves with the set {} ({} clips{})", PathOf(character.actor), set, gDriven->moveSet.size(),
        missing.empty() ? std::string() : "; missing" + missing);
    return std::format("{} runs with the game's movement: {} clips{}{}", PathOf(character.actor), gDriven->moveSet.size(),
        missing.empty() ? std::string() : " (missing:" + missing + ")", listed);
}

// The movement driver's tick: measure, pick, play. In the world's time: the engine's tick is real time, the pawn moves in
// the world's (TimeDilation: `slomo` for footage, the game's own slow motion).
void TickMove(Driven& d, double deltaSeconds) {
    ue3::Object* const actor = d.actor.Live();
    ue3::Object* const body = d.body.Live();
    if (actor == nullptr || body == nullptr) {
        return;
    }
    double const dilation = std::clamp(static_cast<double>(gTimeDilation.Read<float>(gWorld).value_or(1.0f)), 0.0, 4.0);
    double const dt = std::min(deltaSeconds * dilation, 0.1);
    auto const at = player::Location(actor);
    if (!at || !d.chooser) {
        return;
    }
    // Her facing: the follow AI moves a squadmate diagonally or sideways while she faces Shepard, and a forward run slid
    // that way looked wrong (the owner, 2026-12-05). The chooser picks by the direction of travel against it.
    auto const facing = player::Rotation(actor);
    d.motion = d.sampler.Update(at->x, at->y, dt,
        facing ? static_cast<double>(facing->yaw) * (2.0 * kPi / 65536.0) : ik::locomotion::Sampler::kNoFacing);
    int const want = d.chooser->Update(d.motion, dt);
    if (want != d.shown) {
        if (want < 0) {
            engine::clip_pose::Release();
        } else {
            auto const& next = d.moveSet[static_cast<std::size_t>(want)];
            double start = 0.0;
            if (d.shown >= 0) {
                // The same point of the stride: the feet land where they were going to.
                auto const& now = d.moveSet[static_cast<std::size_t>(d.shown)];
                start = ik::clip::SecondsAtPhase(*next, ik::clip::GaitPhase(*now, engine::clip_pose::GetStats().seconds));
            }
            engine::clip_pose::Play(body, next, d.chooser->Rate(d.motion), start);
        }
        // A timeline of the run (at most one a dwell, 0.45 s): what she shows, for what speed and turn.
        log::Info("anim driver: move: {} for {:.2f} m/s, curvature {:+.3f}/m, direction {:+.0f} deg{}",
            want >= 0 ? d.moveSet[static_cast<std::size_t>(want)]->name : std::string("the game's own animation"),
            d.motion.speedMS, d.motion.curvature, d.motion.direction * 180.0 / kPi, want >= 0 ? std::format(", rate {:.2f}", d.chooser->Rate(d.motion)) : std::string());
        d.shown = want;
        ++d.switches;
    }
    if (d.shown >= 0) {
        d.moveRate = d.chooser->Rate(d.motion);
        engine::clip_pose::SetRate(d.moveRate);
    }
}

std::string MoveStatus(Driven const& d) {
    ue3::Object* const actor = d.actor.Live();
    engine::clip_pose::Stats const st = engine::clip_pose::GetStats();
    double const k = d.motion.curvature;
    return std::format("{} moves with the game ({}): {:.2f} m/s, curvature {:+.3f}/m{}, direction {:+.0f} deg; shows {}{}; {} switch(es); "
                       "{} pose updates, {} written{}", PathOf(actor), d.sequence, d.motion.speedMS, k,
        std::abs(k) > 0.02 ? std::format(" ({:.1f} m to her {})", 1.0 / std::abs(k), k > 0.0 ? "left" : "right") : std::string(),
        d.motion.direction * 180.0 / kPi,
        d.shown >= 0 ? d.moveSet[static_cast<std::size_t>(d.shown)]->name : std::string("the game's own animation"),
        d.shown >= 0 ? std::format(" at rate {:.2f}", d.moveRate) : (st.releasing ? std::string(" (fading out)") : std::string()),
        d.switches, st.calls, st.written, st.lastReject != nullptr ? std::string(", last refusal: ") + st.lastReject : std::string()) +
           [&] {
               auto const at = actor != nullptr ? player::Location(actor) : std::nullopt;
               return at ? std::format("; at ({:.0f}, {:.0f}, {:.0f})", at->x, at->y, at->z) : std::string();
           }();
}

void Place(Driven& d) {
    ue3::Object* const actor = d.actor.Live();
    ue3::Function* const setLocation = gSetLocation.Get();
    ue3::Function* const setRotation = gSetRotation.Get();
    if (actor == nullptr || setLocation == nullptr || setRotation == nullptr) {
        return;
    }
    double const facing = d.shownFacing;
    ue3::Vector to = d.origin;
    if (d.yawPerUnit != 0.0) {
        to = d.pos;
    } else {
        to.x += static_cast<float>(std::cos(d.yaw) * d.along * engine::kUnitsPerMeter);
        to.y += static_cast<float>(std::sin(d.yaw) * d.along * engine::kUnitsPerMeter);
    }
    ue3::Params move(ue3::runtime::Get(), setLocation);
    move.Set("NewLocation", to);
    ue3::runtime::Call(actor, setLocation, move);
    ue3::Rotator rot{};
    rot.yaw = static_cast<std::int32_t>(std::lround(facing * 65536.0 / (2.0 * kPi))) & 0xFFFF;
    ue3::Params turn(ue3::runtime::Get(), setRotation);
    turn.Set("NewRotation", rot);
    ue3::runtime::Call(actor, setRotation, turn);
}

} // namespace

std::string Command(std::string const& args) {
    std::istringstream words(args);
    std::string verb;
    words >> verb;
    if (!ue3::runtime::Up()) {
        return "anim driver: the reflection layer isn't up";
    }
    if (verb == "list") {
        std::string what;
        words >> what;
        return List(what);
    }
    if (verb == "play") {
        return Play(words);
    }
    if (verb == "clip") {
        return PlayClip(words);
    }
    if (verb == "move") {
        return PlayMove(words);
    }
    if (verb == "stance") {
        return PlayStance(words);
    }
    if (verb == "slowmo") {
        double scale = 1.0;
        words >> scale;
        gSlowmo = std::clamp(scale, 0.0, 4.0);
        engine::clip_pose::SetTimeScale(gSlowmo);
        engine::hair_pose::SetTimeScale(gSlowmo);
        return std::format("our clip, hair and walk at {:.2f} of real time (the game's own animation isn't slowed)", gSlowmo);
    }
    if (verb == "stop") {
        if (!gDriven) {
            return "nothing is driven";
        }
        PutBack("mevr anim stop");
        return "stopped; the character's own animation sets are back";
    }
    if (!gDriven) {
        return verb.empty() || verb == "status" ? "nothing is driven"
                                                : "mevr anim [list <text> | play <who> <sequence> [rate] [walk m/s] [range m] | clip <who> <clip> [rate] [walk m/s | auto] [range m] [turn deg] | move <who> [me2 | me3] [clip ...] | stance <who> [clip | me2 | me3] [turn deg] [twist] | at <s> | pause | resume | stop | status]";
    }
    Driven& d = *gDriven;
    if (d.follow) {
        return verb.empty() || verb == "status" ? MoveStatus(d) : "the movement driver runs: mevr anim stop | status";
    }
    if (d.clip != nullptr && verb != "status" && !verb.empty()) {
        if (verb == "pause" || verb == "resume") {
            d.paused = verb == "pause";
            engine::clip_pose::Seek(engine::clip_pose::GetStats().seconds, d.paused ? 0.0 : d.rate);
            return d.paused ? "paused (the walk holds too)" : "resumed";
        }
        if (verb == "at") {
            double seconds = 0.0;
            words >> seconds;
            d.paused = true;
            engine::clip_pose::Seek(seconds, 0.0);
            return std::format("held at {:.2f} s into the loop (frame {:.1f}); `mevr anim resume` plays on", seconds,
                d.clip->loopStart + seconds * d.clip->fps);
        }
        return "a clip plays: mevr anim at <s> | pause | resume | stop | status";
    }
    if (d.clip != nullptr) {
        engine::clip_pose::Stats const st = engine::clip_pose::GetStats();
        return std::format("{} plays {} at {:.2f} s{}; {} pose updates, {} written, {} of the clip's bones found{}{}; walk {:.2f} m/s, "
                           "{:.2f} m along, {} turn(s)", PathOf(d.actor.Live()), d.sequence, st.seconds, d.paused ? " (paused)" : "", st.calls,
            st.written, st.mappedFound, st.lastReject != nullptr ? std::string(", last refusal: ") + st.lastReject : std::string(),
            st.broken ? ", the stage STOPPED after an access violation" : "", d.walkMS, d.along, d.turns) +
               (d.stance ? std::format("; hips turned {:+.1f} deg from the clip's, chest {:+.1f}; hands {:.1f} cm short of the gun",
                               st.turnDeg, st.chestTurnDeg, st.gripMiss) : std::string()) +
               std::format("\n  root before ({:.1f}, {:.1f}, {:.1f}), after ({:.1f}, {:.1f}, {:.1f}); pelvis before ({:.1f}, {:.1f}, {:.1f})",
                   st.rootBefore.x, st.rootBefore.y, st.rootBefore.z, st.rootAfter.x, st.rootAfter.y, st.rootAfter.z,
                   st.pelvisBefore.x, st.pelvisBefore.y, st.pelvisBefore.z);
    }
    ue3::Object* const node = d.node.Live();
    if (verb == "pause" || verb == "resume") {
        d.paused = verb == "pause";
        float const rate = d.paused ? 0.0f : static_cast<float>(d.rate);
        struct A {
            float rate, time;
        } a{rate, node != nullptr ? gNodeTime.Read<float>(node).value_or(0.0f) : 0.0f};
        CallNode(gPlayAnim, node, [](ue3::Params& p, void const* x) {
            p.SetBool("bLoop", true);
            p.Set("InRate", static_cast<A const*>(x)->rate);
            p.Set("StartTime", static_cast<A const*>(x)->time);
        }, &a);
        return d.paused ? "paused (the walk holds too)" : "resumed";
    }
    if (verb == "at") {
        float seconds = 0.0f;
        words >> seconds;
        CallNode(gSetPosition, node, [](ue3::Params& p, void const* x) {
            p.Set("NewTime", *static_cast<float const*>(x));
            p.SetBool("bFireNotifies", false);
        }, &seconds);
        return std::format("at {:.2f} s", seconds);
    }
    if (verb.empty() || verb == "status") {
        return std::format("{} plays {} at {:.2f} s{}, rate {:.2f}; walk {:.2f} m/s, {:.2f} m along, {} turn(s)", PathOf(d.actor.Live()), d.sequence,
            node != nullptr ? gNodeTime.Read<float>(node).value_or(-1.0f) : -1.0f, d.paused ? " (paused)" : "", d.rate, d.walkMS, d.along, d.turns);
    }
    return "mevr anim [list <text> | play <who> <sequence> [rate] [walk m/s] [range m] | clip <who> <clip> [rate] [walk m/s | auto] [range m] [turn deg] | move <who> [me2 | me3] [clip ...] | stance <who> [clip | me2 | me3] [turn deg] [twist] | at <s> | pause | resume | stop | status]";
}

void Tick(double deltaSeconds) {
    if (!gDriven) {
        return;
    }
    Driven& d = *gDriven;
    if (PlayerWorld() != gWorld || d.actor.Live() == nullptr || d.body.Live() == nullptr ||
        (d.clip == nullptr && !d.follow && d.node.Live() == nullptr)) {
        if (d.clip != nullptr || d.follow) {
            engine::clip_pose::Stop();
        }
        gDriven.reset();  // a new level: its objects are gone (nothing of ours to put back in them)
        log::Info("anim driver: the driven character is gone (a level change)");
        return;
    }
    if (d.follow) {
        TickMove(d, deltaSeconds);  // our slowmo doesn't slow the game's AI: the world's TimeDilation does (footage: slomo)
        return;
    }
    if (d.stance) {
        return;  // the game places and turns her; the clip plays on its own (engine/ClipPose)
    }
    // The facing eased toward the wanted one.
    bool turning = false;
    if (deltaSeconds > 0.0) {
        double const want = d.yaw + (d.direction < 0 ? kPi : 0.0);
        double diff = std::remainder(want - d.shownFacing, 2.0 * kPi);
        double const step = kTurnRadPerS * std::min(deltaSeconds, 0.1) * gSlowmo;
        if (std::abs(diff) > 1e-4) {
            d.shownFacing += std::clamp(diff, -step, step);
            turning = true;
        }
    }
    if (d.paused || d.walkMS <= 0.0 || !(deltaSeconds > 0.0)) {
        if (turning && !d.paused) Place(d);
        return;
    }
    if (d.yawPerUnit != 0.0) {
        // Round the arc: the heading turns with the distance run (the facing follows it through the easing above, which
        // turns faster than any arc: 240 degrees a second against the tightest clip's 116), the place advances along it.
        double const units = d.walkMS * std::min(deltaSeconds, 0.1) * gSlowmo * engine::kUnitsPerMeter;
        d.yaw = std::remainder(d.yaw + d.yawPerUnit * units * 0.5, 2.0 * kPi);  // the midpoint heading for this step
        d.pos.x += static_cast<float>(std::cos(d.yaw) * units);
        d.pos.y += static_cast<float>(std::sin(d.yaw) * units);
        d.yaw = std::remainder(d.yaw + d.yawPerUnit * units * 0.5, 2.0 * kPi);
        d.along += units / engine::kUnitsPerMeter;
        Place(d);
        return;
    }
    d.along += d.direction * d.walkMS * std::min(deltaSeconds, 0.1) * gSlowmo;
    if (d.along > d.rangeM || d.along < 0.0) {
        d.along = std::clamp(d.along, 0.0, d.rangeM);
        d.direction = -d.direction;
        ++d.turns;
    }
    Place(d);
}

std::string StatusJson() {
    if (!gDriven) {
        return "{\"driving\": false}";
    }
    Driven const& d = *gDriven;
    if (d.follow) {
        return std::format("{{\"driving\": true, \"actor\": \"{}\", \"sequence\": \"{}\", \"speedMS\": {:.3f}, \"curvature\": {:.4f}, "
                           "\"directionDeg\": {:.1f}, \"shows\": \"{}\", \"rate\": {:.3f}, \"switches\": {}}}", PathOf(d.actor.Live()), d.sequence, d.motion.speedMS,
            d.motion.curvature, d.motion.direction * 180.0 / kPi, d.shown >= 0 ? d.moveSet[static_cast<std::size_t>(d.shown)]->name : std::string(), d.moveRate, d.switches);
    }
    return std::format("{{\"driving\": true, \"actor\": \"{}\", \"sequence\": \"{}\", \"rate\": {:.3f}, \"walkMS\": {:.3f}, \"alongM\": {:.3f}, \"turns\": {}}}",
        PathOf(d.actor.Live()), d.sequence, d.rate, d.walkMS, d.along, d.turns);
}

void Shutdown() {
    gSlowmo = 1.0;
    engine::clip_pose::SetTimeScale(1.0);
    engine::hair_pose::SetTimeScale(1.0);
    PutBack("shutdown");
    gBaseActor = {};
}

std::shared_ptr<ik::clip::Clip const> LoadInstalledClip(std::filesystem::path const& file, std::string* error) {
    return ReadClip(file, error);
}

std::shared_ptr<ik::clip::Clip const> LoadClipFile(std::string const& name, std::string* error) {
    return LoadClip(name, error);
}

} // namespace mevr::game::anim_driver
