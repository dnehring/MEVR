// SPDX-License-Identifier: MIT
// Scene actions in the game (research/75-scene-actions.md; core vr::scene_action, its generated table). One module for every game:
// the shared steps here, each game's facts from its adapter (SceneActionSequel.inc: the sequels' moments; SceneActionLe1.inc:
// none yet). Game thread only (the mod's tick); every object written later is a ue3::Kept written through Live(), every write
// journalled.
#include "game/SceneAction.hpp"

#include "core/Ini.hpp"
#include "core/Log.hpp"
#include "core/WriteJournal.hpp"
#include "core/ik/Rigid.hpp"
#include "core/vr/Controllers.hpp"
#include "core/vr/SceneAction.hpp"
#include "core/vr/SettingsFile.hpp"
#include "engine/SettingsFile.hpp"
#include "engine/Skeleton.hpp"
#include "engine/XrToUnreal.hpp"
#include "game/Player.hpp"
#include "game/ViewAnchor.hpp"
#include "ue3/Handles.hpp"
#include "ue3/Params.hpp"
#include "ue3/Runtime.hpp"

#include <Windows.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <format>
#include <optional>
#include <sstream>
#include <string>

namespace mevr::game::scene_action {
namespace {

namespace sa = vr::scene_action;
constexpr double kUnits = 100.0;  // units per metre (the games' scale; the core works in metres)
constexpr double kPi = 3.14159265358979323846;

// ---- What each game's adapter answers -----------------------------------------------------------------------------------------
struct SceneFacts {
    bool on = false;          // a scene is starting or held (the cinematic switch)
    bool held = false;        // it holds the view in first person
    std::uint32_t serial = 0;
    double sinceS = 0.0;
    bool withHim = false;     // the view with his body
    bool frameValid = false;
    engine::TrackingFrame frame{};
    std::uint32_t cut = 0;    // the scene's dip counter (a change: a dip from black)
};
SceneFacts AdapterScene();
sa::Game AdapterGame();
// Whether SeqAct_Interp.SetPosition moves this game's matinees (ME3's scene-group ones: no, and a seek there stopped one without its
// Completed output, leaving the game in the cinematic mode: never call it there); else the matinee is played through fast.
bool AdapterSeeks();

} // namespace
} // namespace mevr::game::scene_action

#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
#include "game/SceneActionSequel.inc"
#else
#include "game/SceneActionLe1.inc"
#endif

namespace mevr::game::scene_action {
namespace {

// ---- Settings ([SceneActions] in the settings file, every 2 s) ------------------------------------------------------------------
sa::Settings gSettings;
std::optional<bool> gOverride;  // `mevr action on|off` (auto: the file)
std::uint64_t gSettingsMs = 0;

void RefreshSettings() {
    std::uint64_t const now = GetTickCount64();
    if (gSettingsMs != 0 && now - gSettingsMs < 2000) return;
    gSettingsMs = now;
    std::wstring const path = engine::SettingsFile().wstring();
    auto const number = [&](wchar_t const* key, double fallback, double low, double high) {
        wchar_t text[32] = {};
        vr::settings_file::String(L"SceneActions", key, L"", text, static_cast<DWORD>(std::size(text)), path.c_str());
        std::string narrow;
        for (wchar_t const* c = text; *c != 0; ++c) narrow.push_back(static_cast<char>(*c & 0x7F));
        return std::clamp(ini::Number(narrow).value_or(fallback), low, high);
    };
    sa::Settings s;
    s.on = vr::settings_file::Int(L"SceneActions", L"on", 1, path.c_str()) != 0;
    s.grabM = number(L"grabM", s.grabM, 0.02, 0.5);
    s.rangeLeaveM = std::max(s.grabM * 1.3, s.grabM + 0.02);
    s.mouthM = number(L"mouthM", s.mouthM, 0.03, 0.5);
    s.tiltDeg = number(L"tiltDeg", s.tiltDeg, -90.0, 90.0);
    s.holdS = number(L"holdS", s.holdS, 0.0, 10.0);
    s.offerS = number(L"offerS", s.offerS, 0.0, 600.0);
    s.drunkS = number(L"drunkS", s.drunkS, 0.0, 600.0);
    s.bringM = number(L"bringM", s.bringM, 0.0, 3.0);
    gSettings = s;
}

bool On() {
    return gOverride.value_or(gSettings.on);
}

// ---- The engine's handles ---------------------------------------------------------------------------------------------------------
ue3::ClassRef gSeqInterpClass{"Engine.SeqAct_Interp", ue3::kEveryGame};
ue3::FieldRef gPaused{"Engine.SeqAct_Interp", "bPaused", ue3::kEveryGame};
ue3::FieldRef gPlaying{"Engine.SeqAct_Interp", "bIsPlaying", ue3::kEveryGame};
ue3::FieldRef gPosition{"Engine.SeqAct_Interp", "Position", ue3::kEveryGame};
ue3::FieldRef gPlayRate{"Engine.SeqAct_Interp", "PlayRate", ue3::kEveryGame};
// ME3's matinees with scene groups (SFXSceneGroup shots, Purgatory's drink) play through the scene shop's native data
// (SeqAct_Interp.m_pSFXSceneDataInst): their Position stays 0 and SetPosition does nothing (measured 2026-11-20), but bPaused and
// PlayRate hold. There the matinee is played through to a key fast instead: PlayRate kFastRate until our own count of its time
// passes the key (research/75 section 7).
constexpr float kFastRate = 8.0f;
ue3::FieldRef gGroupInst{"Engine.SeqAct_Interp", "GroupInst", ue3::kEveryGame};
ue3::FieldRef gInstGroup{"Engine.InterpGroupInst", "Group", ue3::kEveryGame};
ue3::FieldRef gInstActor{"Engine.InterpGroupInst", "GroupActor", ue3::kEveryGame};
ue3::FieldRef gGroupName{"Engine.InterpGroup", "GroupName", ue3::kEveryGame};
ue3::FunctionRef gSetPosition{"Engine.SeqAct_Interp.SetPosition", ue3::kEveryGame};
ue3::FunctionRef gSetLocation{"Engine.Actor.SetLocation", ue3::kEveryGame};
ue3::FunctionRef gSetRotation{"Engine.Actor.SetRotation", ue3::kEveryGame};

// ---- One action ---------------------------------------------------------------------------------------------------------------
struct Action {
    sa::Row const* row = nullptr;
    bool forced = false;          // `mevr action offer` (a row not enabled)
    std::uint32_t scene = 0;      // the scene's serial it belongs to
    ue3::Kept matinee;
    float heldAt = 0.0f;
    bool pausedByUs = false;
    ue3::Kept prop;               // the world prop (the glass on the bar)
    std::string propName;
    ue3::Vector home{};
    ue3::Rotator homeRot{};
    bool homeValid = false;
    bool moved = false;           // we moved the prop from home
    bool carrying = false;        // the world prop rides the hand
    ik::Transform inHand;         // its transform in the hand's frame (units), captured at the grab
    bool swapped = false;         // the drink done with the matinee's own hand prop (the right hand)
    bool effectAtPutDown = false; // the left hand drank: the matinee goes through its effect at the put-down
    sa::State core;
    double estimate = 0.0;        // our own count of the matinee's time (ME3's Position stays 0)
    bool fast = false;            // played through fast to `fastTarget` (kFastRate), then held or played on
    float fastTarget = 0.0f;
    bool fastThenPlay = false;
    float rateWas = 1.0f;
    bool homeAfterEquip = false;  // the carried prop goes home once the matinee hid it (its equip key passed)
    bool brought = false;         // the prop brought within reach once (bringM)
    ik::Vec3 offerAt;             // ... where (a put-back goes there; the end of the action home)
    bool offerValid = false;
    std::uint64_t startMs = 0;
    std::uint32_t cutSeen = 0;
    std::uint64_t cutMs = 0;
    bool lastB = true;            // (true: a B held at the start is no press)
    std::string lastWhy;
};
Action gA;
SceneFacts gLastScene;             // the last tick's (the console's `where`)
char const* gFrameSource = "none";  // where the tick's frame came from (the records')
std::uint32_t gDeclinedScene = 0;  // a scene whose matinee was looked at and is not an action's (too late, none)
std::uint64_t gScanMs = 0;
unsigned gOffers = 0, gDrinks = 0, gCancels = 0, gPutBacks = 0;
// The console's one-shot requests, taken by the next tick.
bool gForceOffer = false;
int gForceGrab = -1;
bool gForceComplete = false;
bool gForceCancel = false;

std::string Lower(std::string_view s) {
    std::string out(s);
    for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

// "Glass", "Glass0", "glass1": the same group across a matinee's shots (a name and digits).
bool SameGroup(std::string_view name, std::string_view wanted) {
    while (!name.empty() && std::isdigit(static_cast<unsigned char>(name.back()))) name.remove_suffix(1);
    while (!wanted.empty() && std::isdigit(static_cast<unsigned char>(wanted.back()))) wanted.remove_suffix(1);
    return !wanted.empty() && Lower(name) == Lower(wanted);
}

sa::Vec3 M(ue3::Vector const& v) {
    return {v.x / kUnits, v.y / kUnits, v.z / kUnits};
}
sa::Vec3 M(engine::UnrealVector const& v) {
    return {v.x / kUnits, v.y / kUnits, v.z / kUnits};
}
ik::Vec3 U(engine::UnrealVector const& v) {
    return {v.x, v.y, v.z};
}

// UE3's FRotator of a rotation (FMatrix::Rotator): pitch and yaw from the X axis, roll from the Z axis against the unrolled Y.
ue3::Rotator ToRotator(ik::Quat const& q) {
    ik::Vec3 const x = ik::Rotate(q, {1.0, 0.0, 0.0});
    ik::Vec3 const z = ik::Rotate(q, {0.0, 0.0, 1.0});
    ik::Vec3 const y = ik::Rotate(q, {0.0, 1.0, 0.0});
    double const pitch = std::atan2(x.z, std::hypot(x.x, x.y));
    double const yaw = std::atan2(x.y, x.x);
    ik::Vec3 const unrolledY{-std::sin(yaw), std::cos(yaw), 0.0};
    double const roll = std::atan2(ik::Dot(z, unrolledY), ik::Dot(y, unrolledY));
    auto const units = [](double r) { return static_cast<std::int32_t>(std::lround(r * 32768.0 / kPi)); };
    return {units(pitch), units(yaw), units(roll)};
}

std::optional<ik::Transform> ActorTransform(ue3::Object* actor) {
    auto const at = player::Location(actor);
    auto const rot = player::Rotation(actor);
    if (!at || !rot) return std::nullopt;
    ik::Transform t;
    t.translation = {at->x, at->y, at->z};
    t.rotation = engine::skeleton::FromRotator(rot->pitch, rot->yaw, rot->roll);
    return t;
}

// The hand that carries the prop: Shepard's drawn wrist (what the player sees), else the controller's grip in the world.
std::optional<ik::Transform> HandWorld(int hand, SceneFacts const& scene) {
    if (ue3::Object* const pawn = player::Pawn(player::Controller())) {
        if (ue3::Object* const mesh = player::Mesh(pawn)) {
            static ue3::Object const* cachedMesh = nullptr;
            static int cached[2] = {-1, -1};
            if (cachedMesh != mesh) {
                cachedMesh = mesh;
                cached[0] = cached[1] = -1;
                if (auto const ref = engine::skeleton::ReadRefSkeleton(mesh)) {
                    for (std::size_t i = 0; i < ref->names.size(); ++i) {
                        if (ref->names[i] == "LeftWrist") cached[0] = static_cast<int>(i);
                        if (ref->names[i] == "RightWrist") cached[1] = static_cast<int>(i);
                    }
                }
            }
            std::span<engine::skeleton::BoneAtom> const bases = engine::skeleton::SpaceBases(mesh);
            int const index = cached[hand == 0 ? 0 : 1];
            if (index >= 0 && static_cast<std::size_t>(index) < bases.size()) {
                ik::Affine const l2w = engine::skeleton::LocalToWorld(mesh);
                ik::Transform const bone = engine::skeleton::ToTransform(bases[static_cast<std::size_t>(index)]);
                if (auto const rot = ik::RotationOf(l2w, 0.05)) {
                    ik::Transform t;
                    t.translation = ik::TransformPoint(l2w, bone.translation);
                    t.rotation = ik::Normalize((*rot) * bone.rotation);
                    return t;
                }
            }
        }
    }
    vr::controllers::State const pads = vr::controllers::Latest();
    vr::controllers::Hand const& h = hand == 0 ? pads.left : pads.right;
    if (!scene.frameValid || !h.gripValid) return std::nullopt;
    engine::Basis const b = engine::OrientationToWorld(scene.frame, h.grip.orientation);
    ik::Transform t;
    t.translation = U(engine::ToWorld(scene.frame, h.grip.position));
    t.rotation = ik::FromAxes(U(b.forward), U(b.right), U(b.up));
    return t;
}

bool PlaceActor(ue3::Object* actor, ik::Vec3 const& at, ue3::Rotator const& rot) {
    ue3::Function* const setLocation = gSetLocation.Get();
    ue3::Function* const setRotation = gSetRotation.Get();
    if (actor == nullptr || setLocation == nullptr || setRotation == nullptr) return false;
    ue3::Params move(ue3::runtime::Get(), setLocation);
    move.Set("NewLocation", ue3::Vector{static_cast<float>(at.x), static_cast<float>(at.y), static_cast<float>(at.z)});
    ue3::runtime::Call(actor, setLocation, move);
    ue3::Params turn(ue3::runtime::Get(), setRotation);
    turn.Set("NewRotation", rot);
    ue3::runtime::Call(actor, setRotation, turn);
    write_journal::Wrote("SceneAction.prop", actor, 0);
    return move.ReturnBool().value_or(false);
}

void PutPropHome(char const* why) {
    ue3::Object* const prop = gA.prop.Live();
    gA.carrying = false;
    if (prop == nullptr || !gA.moved || !gA.homeValid) {
        gA.moved = false;
        return;
    }
    PlaceActor(prop, {gA.home.x, gA.home.y, gA.home.z}, gA.homeRot);
    gA.moved = false;
    log::Info("scene action: the {} back where it stood ({})", gA.propName, why);
}

bool Pause(bool paused) {
    ue3::Object* const seq = gA.matinee.Live();
    if (seq == nullptr) {
        gA.pausedByUs = false;
        return false;
    }
    if (!gPaused.WriteBool(seq, paused)) return false;  // (journalled by FieldRef)
    gA.pausedByUs = paused;
    return true;
}

// The matinee played through to `t` (not a jump: the tracks' keys between fire, the props equip and unequip, the visibility
// and event tracks act), still held where it was unless resumed after.
bool SetRate(ue3::Object* seq, float rate) {
    float* const r = gPlayRate.In<float>(seq);
    if (r == nullptr) return false;
    *r = rate;
    write_journal::Wrote("SceneAction.playRate", r, sizeof(float));
    return true;
}

// `thenPlay`: resumed after (else held there). Where SetPosition doesn't move it (ME3's scene-group matinees), played fast instead.
bool PlayTo(float t, char const* why, bool thenPlay) {
    ue3::Object* const seq = gA.matinee.Live();
    ue3::Function* const set = gSetPosition.Get();
    if (seq == nullptr) {
        log::Warn("scene action: can't move the matinee to {:.2f} s ({}): it is gone", t, why);
        return false;
    }
    float const was = gPosition.Read<float>(seq).value_or(-1.0f);
    bool called = false;
    if (set != nullptr && AdapterSeeks()) {
        ue3::Params p(ue3::runtime::Get(), set);
        called = p.Set("NewPosition", t) && p.SetBool("bJump", false) && ue3::runtime::Call(seq, set, p);
        write_journal::Wrote("SceneAction.matinee", seq, 0);
    }
    float const now = gPosition.Read<float>(seq).value_or(-1.0f);
    if (called && std::abs(now - t) < 0.05f) {
        gA.estimate = t;
        log::Info("scene action: the matinee played through from {:.2f} to {:.2f} s ({})", was, t, why);
        if (thenPlay) Pause(false);
        return true;
    }
    if (static_cast<double>(t) <= gA.estimate) {
        if (thenPlay) Pause(false);
        return true;
    }
    gA.rateWas = gPlayRate.Read<float>(seq).value_or(1.0f);
    if (!(gA.rateWas > 0.0f) || gA.rateWas > 4.0f) gA.rateWas = 1.0f;
    if (!SetRate(seq, kFastRate)) {
        log::Warn("scene action: can't play the matinee to {:.2f} s ({}): no SetPosition and no PlayRate", t, why);
        if (thenPlay) Pause(false);
        return false;
    }
    gA.fast = true;
    gA.fastTarget = t;
    gA.fastThenPlay = thenPlay;
    Pause(false);
    log::Info("scene action: the matinee doesn't take SetPosition (its place stays {:.2f} s): played through fast ({:.0f}x) from {:.2f} to "
              "{:.2f} s ({})", now, kFastRate, gA.estimate, t, why);
    return true;
}

// Each tick: our count of the matinee's time; a fast play-through ended at its key (held there, or played on at its own rate).
void StepMatineeTime(double dt) {
    ue3::Object* const seq = gA.matinee.Live();
    if (seq == nullptr) return;
    bool const paused = gPaused.ReadBool(seq).value_or(true);
    if (!paused && gPlaying.ReadBool(seq).value_or(false)) gA.estimate += dt * gPlayRate.Read<float>(seq).value_or(1.0f);
    if (gA.homeAfterEquip && gA.estimate >= static_cast<double>(gA.row->equip) + 0.05) {
        gA.homeAfterEquip = false;
        PutPropHome("hidden by the matinee: its own glass is in his hand");
    }
    if (gA.fast && gA.estimate >= static_cast<double>(gA.fastTarget)) {
        gA.fast = false;
        SetRate(seq, gA.rateWas);
        if (!gA.fastThenPlay) Pause(true);
        log::Info("scene action: the matinee reached {:.2f} s (our count {:.2f} s): {}", gA.fastTarget, gA.estimate,
            gA.fastThenPlay ? "it plays on at its own rate" : "held there");
    }
}

// The world prop of the row: the matinee's group of that name, its actor.
void FindProp(ue3::Object* seq) {
    if (gA.row == nullptr || gA.row->propGroup.empty()) return;
    auto const groups = gGroupInst.ElementsOf(seq, 256);
    if (!groups || groups->stride != static_cast<std::int32_t>(sizeof(void*))) return;
    for (std::int32_t i = 0; i < groups->count; ++i) {
        ue3::Object* const inst = *static_cast<ue3::Object**>(groups->At(i));
        if (inst == nullptr || !ue3::runtime::IsAlive(inst)) continue;
        ue3::Object* const group = gInstGroup.Read<ue3::Object*>(inst).value_or(nullptr);
        ue3::Object* const actor = gInstActor.Read<ue3::Object*>(inst).value_or(nullptr);
        if (group == nullptr || actor == nullptr || !ue3::runtime::IsAlive(actor)) continue;
        std::string const name = ue3::runtime::NameText(gGroupName.Read<std::uint64_t>(group).value_or(0));
        if (!SameGroup(name, gA.row->propGroup)) continue;
        auto const at = player::Location(actor);
        auto const rot = player::Rotation(actor);
        if (!at || !rot) continue;
        gA.prop = ue3::Kept(actor);
        gA.propName = ue3::runtime::FullName(actor);
        gA.home = *at;
        gA.homeRot = *rot;
        gA.homeValid = true;
        log::Info("scene action: the world prop is group {}'s {} at ({:.0f}, {:.0f}, {:.0f})", name, gA.propName, at->x, at->y, at->z);
        return;
    }
    log::Info("scene action: no group {} with an actor in the matinee: nothing to take from the world", gA.row->propGroup);
}

// Every playing matinee, matched against the table (each 0.1 s in a scene's first 3 s): the first one of the table, held.
void TryClaim(SceneFacts const& scene, sa::Game game) {
    std::uint64_t const now = GetTickCount64();
    if (scene.serial == gDeclinedScene || scene.sinceS > 3.0 || now - gScanMs < 100) return;
    gScanMs = now;
    ue3::Reflection& r = ue3::runtime::Get();
    ue3::Class* const cls = gSeqInterpClass.Get();
    if (cls == nullptr) return;
    for (std::int32_t i = 0, n = r.ObjectCount(); i < n; ++i) {
        ue3::Object* const o = r.ObjectAt(i);
        if (o == nullptr || !r.IsA(o, cls) || !gPlaying.ReadBool(o).value_or(false) || !r.IsAlive(o)) continue;
        std::string const path = r.FullName(o);
        sa::Row const* const row = sa::Find(game, path);
        if (row == nullptr) continue;
        if (!(row->enabled || gForceOffer) || !sa::Usable(*row)) {
            log::Info("scene action: {} is a {} scene of the table, not enabled{}: the authored animation", path, sa::Name(row->kind),
                sa::Usable(*row) ? "" : " (its keys don't make sense)");
            gDeclinedScene = scene.serial;
            return;
        }
        float const at = gPosition.Read<float>(o).value_or(1e9f);
        if (at >= row->handStart - 0.05f) {
            log::Info("scene action: {} found {:.2f} s in, past Shepard's hand key at {:.2f} s: the authored animation", path, at, row->handStart);
            gDeclinedScene = scene.serial;
            return;
        }
        gA = {};
        gA.row = row;
        gA.forced = gForceOffer;
        gA.scene = scene.serial;
        gA.matinee = ue3::Kept(o);
        gA.startMs = now;
        gA.cutSeen = scene.cut;
        // Held once the matinee's own camera has the view (StepHold): ME3's host draws a cinematic held before its director's first
        // cut on the flat panel, with no world view (research/75 section 7).
        gA.heldAt = gPosition.Read<float>(o).value_or(0.0f);
        gA.estimate = gA.heldAt;
        FindProp(o);
        sa::Begin(gA.core);
        ++gOffers;
        gForceOffer = false;
        log::Info("scene action: {} offered ({}): the matinee held at {:.2f} s, before Shepard's hand key at {:.2f} s (equip {:.2f}, "
                  "effect {:.2f}, put down {:.2f}, end {:.2f}); hand props {}; grab within {:.2f} m, the mouth within {:.2f} m tilted {:.0f} "
                  "deg for {:.1f} s, B or {:.0f} s without a grab: the authored animation", sa::Name(row->kind), path, gA.heldAt,
            row->handStart, row->equip, row->effect, row->putDown, row->end, row->handProps.empty() ? std::string_view("none") : row->handProps,
            gSettings.grabM, gSettings.mouthM, gSettings.tiltDeg, gSettings.holdS, gSettings.offerS);
        return;
    }
}

ue3::FieldRef gViewTarget{"Engine.Camera", "ViewTarget", ue3::kEveryGame};
ue3::FieldRef gViewTargetActor{gViewTarget, "Target"};

// The offer's hold: the matinee runs until its own camera has the view (the director's first cut), at most 1 s and never past
// 0.3 s before Shepard's hand key, then is held. True once held.
bool StepHold() {
    if (gA.pausedByUs || gA.core.phase != sa::Phase::Offer) return gA.pausedByUs;
    bool cameraOfItsOwn = false;
    if (ue3::Object* const controller = player::Controller()) {
        if (ue3::Object* const camera = player::Camera(controller)) {
            if (void* const target = gViewTarget.Address(camera)) {
                ue3::Object* const actor = gViewTargetActor.Read<ue3::Object*>(target).value_or(nullptr);
                cameraOfItsOwn = actor != nullptr && actor != controller && actor != player::Pawn(controller);
            }
        }
    }
    double const latest = std::min(1.0, static_cast<double>(gA.row->handStart) - 0.3);
    if (!cameraOfItsOwn && gA.estimate < latest) return false;
    if (!Pause(true)) {
        log::Warn("scene action: could not hold the matinee: the authored animation plays");
        sa::ForceCancel(gA.core, "could not hold the matinee");
        return false;
    }
    gA.heldAt = static_cast<float>(gA.estimate);
    log::Info("scene action: the matinee held at {:.2f} s ({})", gA.estimate,
        cameraOfItsOwn ? "its own camera has the view" : "its camera never took the view");
    return true;
}

void Haptic(Link const& link, int hand, float seconds, float amplitude, float hz) {
    if (hand < 0 || hand > 1) return;
    if (link.hapticHz != nullptr) {
        link.hapticHz(hand, seconds, amplitude, hz);
    } else if (link.haptic != nullptr) {
        link.haptic(hand, seconds, amplitude);
    }
}

void Forget(char const* why) {
    if (gA.row != nullptr) {
        log::Info("scene action: {} ends ({}; {} grabs, {} put back, phase {})", sa::Name(gA.row->kind), why, gA.core.grabs, gA.core.putBacks,
            sa::Name(gA.core.phase));
    }
    gA = {};
}

// Everything the action changed, put back as the game expects: the prop home, the matinee going on where it is.
void Restore(char const* why) {
    gA.homeAfterEquip = false;
    PutPropHome(why);
    if (gA.fast) {
        gA.fast = false;
        if (ue3::Object* const seq = gA.matinee.Live()) SetRate(seq, gA.rateWas);
    }
    if (gA.pausedByUs) Pause(false);
}

} // namespace

void Tick(double /*deltaSeconds*/, Link const& link) {
    if (!ue3::runtime::Up()) return;
    RefreshSettings();
    SceneFacts scene = AdapterScene();
    // The held view's frame, else the view anchor's (arm IK's own): ME3's host publishes no valid view while a held matinee
    // keeps the gameplay camera in the cinematic mode (research/75 section 7), and arm IK still poses the hands then.
    gFrameSource = scene.frameValid ? "the held view" : "none";
    if (!scene.frameValid && scene.held) {
        if (auto const anchor = view_anchor::Current()) {
            scene.frame = *anchor;
            scene.frameValid = true;
            gFrameSource = "the view anchor";
        }
    }
    gLastScene = scene;
    sa::Game const game = AdapterGame();
    std::uint64_t const now = GetTickCount64();
    if (gA.row == nullptr) {
        if (!scene.on) {
            gDeclinedScene = 0;
            gForceOffer = false;
            return;
        }
        if (On() || gForceOffer) TryClaim(scene, game);
        if (gA.row == nullptr) return;
    }
    ue3::Object* const seq = gA.matinee.Live();
    bool const playing = seq != nullptr && gPlaying.ReadBool(seq).value_or(false);

    sa::Facts f;
    f.scene = scene.on && scene.held && scene.serial == gA.scene && playing && (On() || gA.forced);
    f.withHim = scene.withHim;
    if (scene.cut != gA.cutSeen) {
        gA.cutSeen = scene.cut;
        gA.cutMs = now;
    }
    f.dip = gA.cutMs != 0 && now - gA.cutMs < 400;
    vr::controllers::State const pads = vr::controllers::Latest();
    bool const b = pads.active && pads.right.secondary;
    f.cancel = b && !gA.lastB;
    gA.lastB = b;
    static std::uint64_t lastMs = 0;
    f.dtS = lastMs != 0 ? std::clamp(static_cast<double>(now - lastMs) / 1000.0, 0.0, 0.25) : 0.0;
    lastMs = now;
    if (scene.frameValid && pads.active) {
        vr::controllers::Hand const* hands[2] = {&pads.left, &pads.right};
        for (int h = 0; h < 2; ++h) {
            f.hands[h].valid = hands[h]->gripValid;
            f.hands[h].grip = hands[h]->squeeze;
            if (f.hands[h].valid) f.hands[h].at = M(engine::ToWorld(scene.frame, hands[h]->grip.position));
        }
    }
    // The prop: carried, where the hand has it; else where it stands.
    std::optional<ik::Transform> carried;
    ue3::Object* const prop = gA.prop.Live();
    if (gA.carrying && gA.core.hand >= 0) {
        if (auto const hand = HandWorld(gA.core.hand, scene)) carried = ik::Compose(gA.inHand, *hand);
    }
    if (carried) {
        f.propValid = true;
        f.prop = sa::Vec3{carried->translation.x / kUnits, carried->translation.y / kUnits, carried->translation.z / kUnits};
        f.propUp = ik::Rotate(carried->rotation, {0.0, 0.0, 1.0});
    } else if (prop != nullptr) {
        if (auto const at = player::Location(prop)) {
            f.propValid = true;
            f.prop = M(*at);
            f.propUp = {0.0, 0.0, 1.0};
        }
    }
    if (scene.frameValid) {
        engine::Basis const head = engine::OrientationToWorld(scene.frame, scene.frame.head.orientation);
        f.mouthValid = true;
        f.mouth = sa::Vec3{(scene.frame.headWorld.x - head.up.x * 8.0) / kUnits, (scene.frame.headWorld.y - head.up.y * 8.0) / kUnits,
            (scene.frame.headWorld.z - head.up.z * 8.0) / kUnits};
        f.faceForward = U(head.forward);
    }

    if (f.scene && gA.core.phase == sa::Phase::Offer && !StepHold()) {
        StepMatineeTime(f.dtS);  // (the matinee runs on toward its own camera's first shot)
        return;
    }
    // The prop within reach (bringM): Purgatory's glass stands 1.7 m from Shepard's place, where the animation leans him over the
    // bar; slid at its own height along the line toward the drawn eyes until it is bringM from them (flat), put back after.
    if (!gA.brought && gA.pausedByUs && scene.frameValid && gSettings.bringM > 0.0 && prop != nullptr && gA.homeValid) {
        gA.brought = true;
        double const dx = gA.home.x - scene.frame.headWorld.x, dy = gA.home.y - scene.frame.headWorld.y;
        double const flat = std::hypot(dx, dy);
        double const want = gSettings.bringM * kUnits;
        if (flat > want + 5.0) {
            double const k = want / flat;
            ik::Vec3 const at{scene.frame.headWorld.x + dx * k, scene.frame.headWorld.y + dy * k, gA.home.z};
            PlaceActor(prop, at, gA.homeRot);
            gA.moved = true;
            gA.offerAt = at;
            gA.offerValid = true;
            log::Info("scene action: the {} stood {:.2f} m from the eyes (flat): brought to {:.2f} m, within reach (bringM)", gA.propName,
                flat / kUnits, gSettings.bringM);
            if (auto const placed = player::Location(prop)) f.prop = M(*placed);
        }
    }
    sa::Step step = sa::Advance(gA.core, f, gSettings);
    // The console's requests (a run without controllers), after the tick's own judgement.
    if (step.change == sa::Change::None && gForceCancel) step = sa::ForceCancel(gA.core, "the console");
    if (step.change == sa::Change::None && gForceGrab >= 0) step = sa::ForceGrab(gA.core, gForceGrab);
    if (step.change == sa::Change::None && gForceComplete) {
        if (gA.core.phase == sa::Phase::Offer) {
            step = sa::ForceGrab(gA.core, 1);  // (the drink on the next tick, once the prop is carried)
        } else {
            if (gA.core.phase == sa::Phase::Held) step = sa::ForceComplete(gA.core);
            gForceComplete = false;
        }
    }
    gForceCancel = false;
    gForceGrab = -1;

    switch (step.change) {
    case sa::Change::InRange:
        Haptic(link, step.hand, 0.02f, 0.25f, 160.0f);
        break;
    case sa::Change::Grabbed: {
        std::optional<ik::Transform> const hand = HandWorld(step.hand, scene);
        std::optional<ik::Transform> const at = prop != nullptr ? ActorTransform(prop) : std::nullopt;
        if (hand && at) {
            gA.inHand = ik::Relative(*at, *hand);
            // A console's grab from afar: the prop to the palm (a few centimetres along the hand), not metres away.
            if (ik::Length(gA.inHand.translation) > gSettings.grabM * kUnits * 1.5) gA.inHand.translation = {0.0, 0.0, 0.0};
            gA.carrying = true;
        }
        Haptic(link, step.hand, 0.05f, 0.6f, 120.0f);
        log::Info("scene action: the {} taken with the {} hand ({}; {:.2f} m from the hand){}", gA.propName.empty() ? "prop" : gA.propName,
            step.hand == 0 ? "left" : "right", step.why.empty() ? "a grip" : step.why, gA.core.handToPropM[step.hand == 0 ? 0 : 1],
            gA.carrying ? "" : ": nothing to carry (no world prop or no hand), the gesture is still judged");
        break;
    }
    case sa::Change::PutBack:
        ++gPutBacks;
        if (gA.offerValid && prop != nullptr) {
            gA.carrying = false;
            PlaceActor(prop, gA.offerAt, gA.homeRot);  // where it was offered (still moved: home at the end)
            log::Info("scene action: the {} put back where it was offered ({})", gA.propName, step.why);
        } else {
            PutPropHome(std::string(step.why).c_str());
        }
        break;
    case sa::Change::Drunk: {
        ++gDrinks;
        Haptic(link, step.hand, 0.15f, 0.9f, 80.0f);
        log::Info("scene action: the drink: the {} at the mouth {:.2f} m, tilted {:.0f} deg, for {:.1f} s ({})", gA.propName,
            gA.core.propToMouthM, gA.core.tiltDeg, gA.core.mouthS, step.why.empty() ? "the gesture" : step.why);
        if (step.hand == 1 && gA.row->equip > 0.0f) {
            // The right hand is the matinee's: the game's own effect plays (its hand prop equipped and emptied, the bar's glass
            // hidden by its visibility track), the glass in his hand now the matinee's.
            gA.homeAfterEquip = gA.carrying;  // the carried glass rides the hand until the matinee hides it (its equip key)
            PlayTo(gA.row->effect + 0.02f, "the drink's effect", false);
            gA.swapped = true;
        } else {
            gA.effectAtPutDown = true;  // the left hand keeps the world prop; the effect plays at the put-down
            log::Info("scene action: the left hand drank: the {} stays in it, the game's effect at the put-down", gA.propName);
        }
        break;
    }
    case sa::Change::PutDown:
        gA.homeAfterEquip = false;
        PutPropHome("put down");
        PlayTo(std::max(gA.row->putDown + 0.05f, gA.row->effect + 0.02f), gA.effectAtPutDown ? "the effect and the put-down" : "the put-down",
            true);
        log::Info("scene action: put down ({}): the matinee runs on to its end, the game's own from here", step.why);
        break;
    case sa::Change::Cancelled:
        ++gCancels;
        Restore("cancelled");
        log::Info("scene action: cancelled ({}): the authored animation plays from {:.2f} s", step.why, gA.heldAt);
        break;
    case sa::Change::Ended:
        Restore("the scene ended");
        Forget(std::string(step.why).c_str());
        return;
    default:
        break;
    }
    StepMatineeTime(f.dtS);
    // Carried: the world prop on the hand, each tick.
    if (gA.carrying && carried && prop != nullptr) {
        // (SetLocation's answer is logged once if false: a static actor can't move, and the grab carries nothing visible.)
        static bool toldStatic = false;
        if (!PlaceActor(prop, carried->translation, ToRotator(carried->rotation)) && !toldStatic) {
            toldStatic = true;
            log::Warn("scene action: SetLocation refused to move {} (a static actor?): the prop stays where it stands", gA.propName);
        }
        gA.moved = true;
    }
    // Over: the matinee went on and ended, or the scene moved on (the core went back to idle when the scene ended after a cancel).
    if (gA.core.phase == sa::Phase::Idle ||
        ((gA.core.phase == sa::Phase::Finished || gA.core.phase == sa::Phase::Cancelled) && (!playing || scene.serial != gA.scene))) {
        Forget(!playing ? "the matinee ended" : "another scene");
    }
}

void Shutdown() {
    if (gA.row != nullptr) {
        Restore("the mod is shutting down");
        Forget("the mod is shutting down");
    }
}

bool Claimed() {
    return gA.row != nullptr && sa::HoldsMatinee(gA.core.phase);
}

bool OwnsArms() {
    return gA.row != nullptr && sa::OwnsArms(gA.core.phase);
}

std::string Json() {
    if (gA.row == nullptr) return "null";
    auto const num = [](double v) { return std::isfinite(v) ? std::format("{:.3f}", v) : std::string("null"); };
    ue3::Object* const seq = gA.matinee.Live();
    return std::format("{{\"kind\": \"{}\", \"matinee\": \"{}.{}\", \"phase\": \"{}\", \"hand\": {}, \"heldAt\": {:.2f}, \"position\": {}, "
                       "\"handToPropM\": [{}, {}], \"propToMouthM\": {}, \"tiltDeg\": {:.1f}, \"offerS\": {:.2f}, \"mouthS\": {:.2f}, "
                       "\"carrying\": {}, \"swapped\": {}, \"grabs\": {}, \"putBacks\": {}, \"frame\": \"{}\"}}",
        sa::Name(gA.row->kind), gA.row->package, gA.row->matinee, sa::Name(gA.core.phase), gA.core.hand, gA.heldAt,
        seq != nullptr ? num(gPosition.Read<float>(seq).value_or(NAN)) : std::string("null"), num(gA.core.handToPropM[0]),
        num(gA.core.handToPropM[1]), num(gA.core.propToMouthM), gA.core.tiltDeg, gA.core.offerS, gA.core.mouthS,
        gA.carrying ? "true" : "false", gA.swapped ? "true" : "false", gA.core.grabs, gA.core.putBacks, gFrameSource);
}

std::string Console(std::string_view args) {
    std::istringstream words{std::string(args)};
    std::string verb, arg;
    words >> verb >> arg;
    if (verb.empty() || verb == "status") {
        return std::format("scene actions: {} ([SceneActions] on = {}{}); {} offers, {} drinks, {} cancels, {} put back this session; now {}",
            On() ? "on" : "off", gSettings.on ? 1 : 0, gOverride ? " (overridden by the console)" : "", gOffers, gDrinks, gCancels,
            gPutBacks, Json());
    }
    if (verb == "on" || verb == "off") {
        gOverride = verb == "on";
        return std::format("scene actions {} (mevr action auto: the settings file)", verb);
    }
    if (verb == "auto") {
        gOverride.reset();
        return "scene actions as the settings file says";
    }
    if (verb == "table") {
        std::string out;
        unsigned n = 0, enabled = 0;
        for (sa::Row const& row : sa::Rows()) {
            ++n;
            if (row.enabled) ++enabled;
            if (row.enabled || arg == "all") {
                out += std::format("\n{} {} {}.{} hand {:.2f} equip {:.2f} effect {:.2f} put down {:.2f} end {:.2f} prop {} hand props {}{}",
                    row.game == sa::Game::LE1 ? "LE1" : row.game == sa::Game::LE2 ? "LE2" : "LE3", sa::Name(row.kind), row.package,
                    row.matinee, row.handStart, row.equip, row.effect, row.putDown, row.end, row.propGroup.empty() ? "-" : row.propGroup,
                    row.handProps.empty() ? "-" : row.handProps, row.enabled ? "" : " (off)");
            }
        }
        return std::format("{} rows, {} enabled (`mevr action table all` lists every row){}", n, enabled, out);
    }
    if (verb == "offer") {
        sa::Kind kind = sa::Kind::Drink;
        if (!arg.empty() && !sa::KindFrom(arg, &kind)) return "usage: mevr action offer <drink|press|take|give|salute|handshake>";
        gForceOffer = true;
        gDeclinedScene = 0;
        return std::format("scene action: the next scene whose matinee is a {} row of the table is offered even if it is off", sa::Name(kind));
    }
    if (verb == "where") {
        // The prop and the mouth in the player's tracking space (metres, OpenXR axes): for a recording that reaches for the prop
        // and brings it to the mouth (tools/make-action-recording.py --prop/--mouth).
        if (!gLastScene.frameValid) return "scene action: no held view (no frame)";
        auto const tracking = [](engine::UnrealVector const& w) {
            XrVector3f const t = engine::ToTracking(gLastScene.frame, w);
            return std::format("{:.3f},{:.3f},{:.3f}", t.x, t.y, t.z);
        };
        engine::Basis const head = engine::OrientationToWorld(gLastScene.frame, gLastScene.frame.head.orientation);
        engine::UnrealVector const eyes = gLastScene.frame.headWorld;
        engine::UnrealVector const mouth{eyes.x - head.up.x * 8.0, eyes.y - head.up.y * 8.0, eyes.z - head.up.z * 8.0};
        std::string prop = "none";
        if (ue3::Object* const p = gA.prop.Live()) {
            if (auto const at = player::Location(p)) prop = tracking({at->x, at->y, at->z});
        }
        return std::format("scene action: prop {} mouth {} eyes {} (tracking space, metres){}", prop, tracking(mouth), tracking(eyes),
            gA.row == nullptr ? " (no action now)" : "");
    }
    if (verb == "matinee" || verb == "seek") {
        // A probe: the playing matinees of the table (their place, playing, held), and `seek <t> [jump]` moves the first one.
        ue3::Reflection& r = ue3::runtime::Get();
        ue3::Class* const cls = gSeqInterpClass.Get();
        if (cls == nullptr) return "no SeqAct_Interp class";
        std::string out;
        for (std::int32_t i = 0, n = r.ObjectCount(); i < n; ++i) {
            ue3::Object* const o = r.ObjectAt(i);
            if (o == nullptr || !r.IsA(o, cls) || !r.IsAlive(o)) continue;
            std::string const path = r.FullName(o);
            if (sa::Find(AdapterGame(), path) == nullptr) continue;
            if (verb == "seek" && !arg.empty()) {
                std::string jump;
                words >> jump;
                ue3::Function* const set = gSetPosition.Get();
                ue3::Params p(ue3::runtime::Get(), set);
                bool const setT = p.Set("NewPosition", static_cast<float>(ini::Number(arg).value_or(0.0)));
                bool const setJ = p.SetBool("bJump", jump == "jump");
                bool const called = set != nullptr && ue3::runtime::Call(o, set, p);
                write_journal::Wrote("SceneAction.matinee", o, 0);
                out += std::format("\nseek {} {}: params set {} {}, called {}", arg, jump, setT, setJ, called);
            }
            out += std::format("\n{}: Position {:.3f}, playing {}, paused {}", path, gPosition.Read<float>(o).value_or(-1.0f),
                gPlaying.ReadBool(o).value_or(false), gPaused.ReadBool(o).value_or(false));
            if (verb == "seek") break;
        }
        return out.empty() ? std::string("no matinee of the table loaded") : out;
    }
    if (verb == "grab") {
        gForceGrab = arg == "left" ? 0 : 1;
        return std::format("scene action: the {} hand takes the prop on the next tick", gForceGrab == 0 ? "left" : "right");
    }
    if (verb == "complete") {
        gForceComplete = true;
        return "scene action: the gesture completes on the next tick (from the offer: the right hand takes the prop first)";
    }
    if (verb == "cancel") {
        gForceCancel = true;
        return "scene action: cancelled on the next tick (the authored animation plays)";
    }
    return "usage: mevr action [status | on | off | auto | table [all] | where | offer <kind> | grab [left|right] | complete | cancel]";
}

} // namespace mevr::game::scene_action
