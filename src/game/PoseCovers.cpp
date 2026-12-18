// SPDX-License-Identifier: MIT
#include "game/PoseCovers.hpp"

#include "core/Log.hpp"
#include "engine/BonePose.hpp"
#include "game/CameraShake.hpp"
#include "game/Player.hpp"
#if defined(MEVR_GAME_LE3)
#include "game/MountedGun.hpp"
#endif
#include "ue3/Handles.hpp"
#include "ue3/Runtime.hpp"

#include <Windows.h>

#include <algorithm>
#include <array>
#include <format>
#include <optional>
#include <vector>

namespace mevr::game::pose_covers {
namespace {

namespace bp = engine::bone_pose;

constexpr int kMaxControlsPerList = 32;
constexpr int kMaxNodes = 4096;
constexpr std::int32_t kMaxChildren = 64;
constexpr ULONGLONG kRefindMs = 2000;  // the controls looked up again (a look-at controller can be made later)

ue3::ClassRef gAnimTree{"Engine.AnimTree", ue3::kEveryGame};
ue3::ClassRef gLookAtClass{"Engine.SkelControlLookAt", ue3::kEveryGame};
ue3::ClassRef gBlendBase{"Engine.AnimNodeBlendBase", ue3::kEveryGame};
ue3::ClassRef gLocomotion{"SFXGame.BioAnimNodeLocomotion", ue3::kEveryGame};  // ME2, ME3 (ME1 has none: resolves to nothing)
// The power cast's own node (research/76 section 14): ME1's player tree (BIOG_Player_O) has one, `Power`; ME2's
// (BIOG_General_Player_O) six, `Power-NoCover`, `Power-LowCover`... each under a BioAnimNodeBlendAdditivePower `PowerAdd`
// whose BasePose is that node's Idle. ME3's player tree has none (its powers are custom actions).
ue3::ClassRef gPowerBlend{"SFXGame.BioAnimNodeBlendByPower", ue3::kEveryGame};
// The body's camera shakes (2026-12-11): ME1's player tree (BIOG_Player_O) begins with three, CameraShake1 > 2 > 3 (children
// primary, Additive, BasePose; research/71 section 2.1). A shot plays its shake (the sniper rifle's FX_SniperFire1-3) in Additive
// at weight 0.5 for under 0.1 s, which moves Root and the Camera bone back (4-5 cm on the sniper rifle, 1 cm on the assault rifle).
ue3::ClassRef gShakeNode{"SFXGame.BioAnimNodeCameraShake", ue3::kEveryGame};
#if defined(MEVR_GAME_LE3)
// ME3 casts a power as a custom action (SFXPowerCustomActionBase) whose body stance plays in the player tree's custom slots
// (BIOG_Combat_Player_O: `Custom_FullBody`, `Custom_Std_Upper`, `Custom_Crouching_Upper`, the cover slots...; children Source,
// Channel 0..2). While one runs (and a moment after, its blend out) every slot composes with its channels' weight on Source.
// The Biotic Charge moves the pawn through its action: never covered (the dash's own rule, research/86 section 9).
ue3::ClassRef gSlot{"Engine.AnimNodeSlot", ue3::kEveryGame};
ue3::ClassRef gPowerAction{"SFXGame.SFXPowerCustomActionBase", ue3::kEveryGame};
ue3::FieldRef gActionId{"SFXGame.BioPawn", "CurrentCustomAction", ue3::kEveryGame};
ue3::FunctionRef gGetAction{"SFXGame.BioPawn.GetCurrentCustomAction", ue3::kEveryGame};
constexpr ULONGLONG kCastBlendOutMs = 600;  // the slots stay covered this long after the power's action ends
ULONGLONG gCastActionMs = 0;                // the last tick a power's action ran
std::string gCastActionClass;               // its class (the log)
#endif
ue3::FieldRef gAnimations{"Engine.SkeletalMeshComponent", "Animations", ue3::kEveryGame};
ue3::FieldRef gLists{"Engine.AnimTree", "SkelControlLists", ue3::kEveryGame};
ue3::FieldRef gControlHead{gLists, "ControlHead"};
ue3::FieldRef gNextControl{"Engine.SkelControlBase", "NextControl", ue3::kEveryGame};
ue3::FieldRef gControlName{"Engine.SkelControlBase", "ControlName", ue3::kEveryGame};
ue3::FieldRef gStrength{"Engine.SkelControlBase", "ControlStrength", ue3::kEveryGame};
ue3::FieldRef gTickTag{"Engine.AnimNode", "NodeTickTag", ue3::kEveryGame};
ue3::FieldRef gChildren{"Engine.AnimNodeBlendBase", "Children", ue3::kEveryGame};
ue3::FieldRef gChildName{gChildren, "Name"};
ue3::FieldRef gChildAnim{gChildren, "Anim"};
ue3::FieldRef gChildWeight{gChildren, "Weight"};
ue3::FieldRef gNodeName{"Engine.AnimNode", "NodeName", ue3::kEveryGame};  // the blends' names in the log

enum class Switch { Auto, On, Off };
struct Part {
    Switch sw = Switch::Auto;
    ue3::Kept tree;  // the tree the objects below were found in
    ULONGLONG foundMs = 0;
    std::vector<ue3::Kept> objects;  // controls (look-at) or locomotion nodes (steps)
    std::vector<std::array<std::int8_t, bp::kMaxCoverChildren>> to;  // steps: each node's moves
    bool published = false;
    bool loggedFound = false;
    std::size_t loggedCount = static_cast<std::size_t>(-1);
    std::uint64_t coveredLogged = 0;
};
Part gLook;
Part gSteps;
bool gStepsConvoWalk = false;
Part gCast;
Part gShake;

std::string NameOf(ue3::Object const* object) {
    ue3::Reflection& r = ue3::runtime::Get();
    return r.NameText(r.ClassOf(object));
}

std::vector<ue3::Kept> FindLookAts(ue3::Object* tree) {
    std::vector<ue3::Kept> out;
    auto const lists = gLists.ElementsOf(tree);
    if (!lists) return out;
    for (std::int32_t i = 0; i < lists->count; ++i) {
        int depth = 0;
        for (ue3::Object* control = gControlHead.Read<ue3::Object*>(lists->At(i)).value_or(nullptr);
             control != nullptr && depth < kMaxControlsPerList;
             control = gNextControl.Read<ue3::Object*>(control).value_or(nullptr), ++depth) {
            if (!ue3::runtime::IsAlive(control)) continue;
            if (ue3::IsA(control, gLookAtClass) && out.size() < static_cast<std::size_t>(bp::kMaxCoverControls) &&
                std::none_of(out.begin(), out.end(), [&](ue3::Kept const& k) { return k.Raw() == control; })) {
                out.emplace_back(control);
            }
        }
    }
    return out;
}

using Moves = std::array<std::int8_t, bp::kMaxCoverChildren>;
using ChildNames = std::vector<std::string>;

// The tree's blend nodes of one class and, per child, where its weight goes (-1: keep), from the children's names (`rule`: a
// node whose rule moves nothing isn't covered).
template <class Rule>
void FindBlends(ue3::Object* tree, Part& part, ue3::ClassRef& cls, Rule const& rule) {
    part.objects.clear();
    part.to.clear();
    if (cls.Get() == nullptr) return;
    std::vector<ue3::Object const*> visited;
    std::vector<ue3::Object*> stack{tree};
    while (!stack.empty() && visited.size() < static_cast<std::size_t>(kMaxNodes)) {
        ue3::Object* const node = stack.back();
        stack.pop_back();
        if (node == nullptr || std::find(visited.begin(), visited.end(), node) != visited.end()) continue;
        visited.push_back(node);
        if (!ue3::runtime::IsAlive(node) || !ue3::IsA(node, gBlendBase)) continue;
        std::optional<ue3::Elements> const children = gChildren.ElementsOf(node, kMaxChildren);
        if (!children) continue;
        if (ue3::IsA(node, cls) && part.objects.size() < static_cast<std::size_t>(bp::kMaxCoverBlends) &&
            children->count <= bp::kMaxCoverChildren) {
            ChildNames names;
            for (std::int32_t i = 0; i < children->count; ++i) {
                names.push_back(ue3::runtime::NameText(gChildName.Read<ue3::Name>(children->At(i)).value_or(ue3::Name{})));
            }
            Moves to{};
            to.fill(-1);
            rule(names, to);
            if (std::any_of(to.begin(), to.end(), [](std::int8_t t) { return t >= 0; })) {
                part.objects.emplace_back(node);
                part.to.push_back(to);
            }
        }
        for (std::int32_t i = 0; i < children->count; ++i) {
            stack.push_back(gChildAnim.Read<ue3::Object*>(children->At(i)).value_or(nullptr));
        }
    }
}

int ChildIndex(ChildNames const& names, char const* name) {
    for (std::size_t i = 0; i < names.size(); ++i) {
        if (names[i] == name) return static_cast<int>(i);
    }
    return -1;
}

void MoveChild(Moves& to, ChildNames const& names, char const* from, char const* onto) {
    int const f = ChildIndex(names, from);
    int const o = ChildIndex(names, onto);
    if (f >= 0 && o >= 0 && f != o) to[static_cast<std::size_t>(f)] = static_cast<std::int8_t>(o);
}

// The explore tree's locomotion nodes: on foot, Start and SkidTurn onto Moving, Stop onto Idle; during a held sequel
// conversation walk (where SFXModule_Locomotion stays inactive), Idle/Start/Stop/SkidTurn all compose onto Moving while
// SequelWalk advances the walk sequence's position at the player's walk speed.
void FindLocomotion(ue3::Object* tree, Part& part, bool convoWalk) {
    FindBlends(tree, part, gLocomotion, [convoWalk](ChildNames const& names, Moves& to) {
        if (convoWalk) {
            MoveChild(to, names, "Idle", "Moving");
            MoveChild(to, names, "Start", "Moving");
            MoveChild(to, names, "Stop", "Moving");
            MoveChild(to, names, "SkidTurn", "Moving");
        } else {
            MoveChild(to, names, "Start", "Moving");
            MoveChild(to, names, "SkidTurn", "Moving");
            MoveChild(to, names, "Stop", "Idle");
        }
    });
}

// The power cast's nodes (research/76 section 14): Casting, Release and Using onto Idle, so the pose composes as if no power
// played (on ME2 the PowerAdd additive is then its Idle less its BasePose, the same sequence: nothing). The tree ticks the cast
// as the game wants outside the compose, so its notifies (the release, OnAnimCastingBegin/End) and its timing are the game's.
void FindPowerNodes(ue3::Object* tree, Part& part) {
#if defined(MEVR_GAME_LE3)
    FindBlends(tree, part, gSlot, [](ChildNames const& names, Moves& to) {
        for (std::size_t i = 0; i < names.size(); ++i) {
            if (names[i].starts_with("Channel")) MoveChild(to, names, names[i].c_str(), "Source");
        }
    });
#else
    FindBlends(tree, part, gPowerBlend, [](ChildNames const& names, Moves& to) {
        MoveChild(to, names, "Casting", "Idle");
        MoveChild(to, names, "Release", "Idle");
        MoveChild(to, names, "Using", "Idle");
    });
#endif
}

// The body's camera shakes: each BioAnimNodeCameraShake composes with its Additive's weight on primary, the tree's own state
// between shakes (primary 1, Additive 0). The shake still plays as the game has it; nothing of it reaches the pose.
void FindShakeNodes(ue3::Object* tree, Part& part) {
    FindBlends(tree, part, gShakeNode, [](ChildNames const& names, Moves& to) { MoveChild(to, names, "Additive", "primary"); });
}

// Whether the cast's nodes are covered this tick: ME1 and ME2 always (their power nodes compose nothing but a cast); ME3 while
// a power's custom action runs, but the Biotic Charge (its slots also play the other actions: a reload, a melee, a vault).
bool CastCovered(ue3::Object* pawn) {
#if defined(MEVR_GAME_LE3)
    ULONGLONG const now = GetTickCount64();
    std::int32_t const id = pawn != nullptr ? gActionId.Read<std::int32_t>(pawn).value_or(0) : 0;
    ue3::Function* const fn = gGetAction.Get();
    if (id != 0 && fn != nullptr) {
        ue3::Params p(ue3::runtime::Get(), fn);
        if (p.Valid() && ue3::runtime::Call(pawn, fn, p) && p.ReturnBool() == true) {
            ue3::Object* const action = p.Get<ue3::Object*>("pAction").value_or(nullptr);
            if (action != nullptr && ue3::runtime::IsAlive(action) && ue3::IsA(action, gPowerAction)) {
                std::string const cls = NameOf(action);
                if (cls.find("BioticCharge") == std::string::npos) {
                    if (cls != gCastActionClass) {
                        gCastActionClass = cls;
                        log::Info("pose covers: the power cast's poses: {} runs: the custom slots compose without it", cls);
                    }
                    gCastActionMs = now;
                }
            }
        }
    }
    return gCastActionMs != 0 && now - gCastActionMs <= kCastBlendOutMs;
#else
    (void)pawn;
    return true;
#endif
}

bool BaseOffsets(bp::Covers& c) {
    ue3::PropertyInfo const* const animations = gAnimations.Get();
    ue3::PropertyInfo const* const tag = gTickTag.Get();
    ue3::PropertyInfo const* const strength = gStrength.Get();
    ue3::PropertyInfo const* const children = gChildren.Get();
    ue3::PropertyInfo const* const inner = gChildren.Inner();
    ue3::PropertyInfo const* const weight = gChildWeight.Get();
    if (animations == nullptr || tag == nullptr || strength == nullptr || children == nullptr || inner == nullptr || weight == nullptr ||
        inner->elementSize <= 0 || weight->offset + 4 > inner->elementSize) {
        return false;
    }
    c.animationsOffset = static_cast<std::uint32_t>(animations->offset);
    c.tickTagOffset = static_cast<std::uint32_t>(tag->offset);
    c.strengthOffset = static_cast<std::uint32_t>(strength->offset);
    c.childrenOffset = static_cast<std::uint32_t>(children->offset);
    c.childStride = static_cast<std::uint32_t>(inner->elementSize);
    c.weightOffset = static_cast<std::uint32_t>(weight->offset);
    return true;
}

void Release(Part& part, bp::CoverOwner owner, char const* what, char const* why) {
    if (part.published) {
        bp::ClearCovers(owner);
        log::Info("pose covers: {} as the game composes it again ({})", what, why);
    }
    part.published = false;
    part.tree = ue3::Kept();
    part.objects.clear();
    part.to.clear();
}

// `moving` false: the nodes are published but nothing of them moves this tick (ME3's slots between casts).
void Step(Part& part, bp::CoverOwner owner, bool wanted, ue3::Object* mesh, ue3::Object* tree, char const* what, bool moving = true) {
    if (part.sw == Switch::Off) wanted = false;
    if (!wanted || mesh == nullptr || tree == nullptr) {
        Release(part, owner, what, part.sw == Switch::Off ? "mevr pose covers ... off: the broken run" : "not in first person");
        return;
    }
    ULONGLONG const now = GetTickCount64();
    if (tree != part.tree.Live() || now - part.foundMs > kRefindMs) {
        part.tree = ue3::Kept(tree);
        part.foundMs = now;
        if (owner == bp::CoverOwner::LookAt) {
            part.objects = FindLookAts(tree);
        } else if (owner == bp::CoverOwner::Cast) {
            FindPowerNodes(tree, part);
        } else if (owner == bp::CoverOwner::Shake) {
            FindShakeNodes(tree, part);
        } else {
            FindLocomotion(tree, part, gStepsConvoWalk);
        }
        if (part.objects.size() != part.loggedCount) {
            part.loggedCount = part.objects.size();
            std::string names;
            for (ue3::Kept const& k : part.objects) {
                ue3::Object* const o = k.Live();
                if (o == nullptr) continue;
                names += std::format("{}{} '{}'", names.empty() ? "" : ", ", NameOf(o),
                    owner == bp::CoverOwner::LookAt ? ue3::runtime::NameText(gControlName.Read<ue3::Name>(o).value_or(ue3::Name{}))
                                                    : ue3::runtime::NameText(gNodeName.Read<ue3::Name>(o).value_or(ue3::Name{})));
            }
            log::Info("pose covers: {}: {} found on the player's tree{}{}", what, part.objects.size(), names.empty() ? "" : ": ", names);
        }
    }
    bp::Covers c;
    if (part.objects.empty() || !BaseOffsets(c)) {
        if (part.published) bp::ClearCovers(owner);
        part.published = false;
        return;
    }
    c.mesh = mesh;
    c.tree = tree;
    for (std::size_t i = 0; i < part.objects.size(); ++i) {
        ue3::Object* const o = part.objects[i].Live();
        if (o == nullptr) {
            part.foundMs = 0;  // re-scan next tick
            continue;
        }
        if (owner == bp::CoverOwner::LookAt) {
            c.controls[static_cast<std::size_t>(c.controlCount++)] = o;
            continue;
        }
        std::optional<ue3::Elements> const children = gChildren.ElementsOf(o, kMaxChildren);
        if (!children || children->count > bp::kMaxCoverChildren) {
            part.foundMs = 0;  // look again next tick
            continue;
        }
        bp::CoverBlend& b = c.blends[static_cast<std::size_t>(c.blendCount++)];
        b.node = o;
        b.children = children->data;
        b.childCount = children->count;
        b.to = part.to[i];
        if (!moving) b.to.fill(-1);
    }
    bp::PublishCovers(owner, c);
    if (!part.published) {
        log::Info("pose covers: {} covered (research/76 Phase 1: no authored Shepard in first person)", what);
    }
    part.published = true;
}

char const* SwitchName(Switch s) {
    return s == Switch::On ? "on" : s == Switch::Off ? "off" : "auto";
}

std::string StatsText(bp::CoverOwner owner, Part const& part) {
    bp::CoverStats const s = bp::GetCoverStats(owner);
    return std::format("{} ({}; {} found): {} calls, {} covered (last {:.2f}), {} kept the call's, {} rejected{}{}{}", part.published ? "on" : "off",
        SwitchName(part.sw), part.objects.size(), s.calls, s.covered, s.lastMoved, s.overridden, s.rejected,
        s.lastReject != nullptr ? std::format(" (last: {})", s.lastReject) : std::string(), s.inside > 0 ? ", TICKED INSIDE" : "",
        s.broken ? ", STOPPED" : "");
}

} // namespace

void Tick(bool firstPerson, bool stepsWanted, bool convoWalk) {
    if (!ue3::runtime::Up()) return;
    ue3::Object* const controller = player::Controller();
    ue3::Object* pawn = controller != nullptr ? player::Pawn(controller) : nullptr;
#if defined(MEVR_GAME_LE3)
    // A manned mounted gun (research/le3-mounted-guns.md section 14.2): the controller's pawn is the gun, whose own look-at controls
    // (oSkelControlGun, oSkelControlShield) are what turn its model; covering them as "the player's look-at chain" froze the drawn
    // gun at its centre while the grips swung it. The covers are the player's body's: the gun's driver while it is posed, else none.
    if (pawn != nullptr && !player::IsBioPawn(pawn)) pawn = mounted_gun::BodyPawn();
#endif
    ue3::Object* const mesh = pawn != nullptr && ue3::runtime::IsAlive(pawn) ? player::Mesh(pawn) : nullptr;
    ue3::Object* tree = mesh != nullptr ? gAnimations.Read<ue3::Object*>(mesh).value_or(nullptr) : nullptr;
    if (tree != nullptr && (!ue3::runtime::IsAlive(tree) || !ue3::IsA(tree, gAnimTree))) tree = nullptr;
    Step(gLook, bp::CoverOwner::LookAt, firstPerson || gLook.sw == Switch::On, mesh, tree, "the player's look-at chain");
    bool const wantConvoWalk = convoWalk && !stepsWanted;
    if (wantConvoWalk != gStepsConvoWalk) {
        gStepsConvoWalk = wantConvoWalk;
        gSteps.foundMs = 0;  // rebuild locomotion blend redirection immediately
    }
    Step(gSteps, bp::CoverOwner::Steps, stepsWanted || wantConvoWalk || gSteps.sw == Switch::On, mesh, tree,
        wantConvoWalk ? "the explore walk in a held conversation" : "the explore start, stop and skid steps");
    bool const castWanted = (firstPerson || gCast.sw == Switch::On) && gCast.sw != Switch::Off;
    Step(gCast, bp::CoverOwner::Cast, castWanted, mesh, tree, "the power cast's poses", castWanted && CastCovered(pawn));
    // With the body's view shake off ([Comfort] viewShake = 0, game/CameraShake), its additive is off the pose too.
    bool const shakeWanted = ((firstPerson && camera_shake::BodyShakeOff()) || gShake.sw == Switch::On) && gShake.sw != Switch::Off;
    Step(gShake, bp::CoverOwner::Shake, shakeWanted, mesh, tree, "the body's camera shakes");
}

void Shutdown() {
    Release(gLook, bp::CoverOwner::LookAt, "the player's look-at chain", "unload");
    Release(gSteps, bp::CoverOwner::Steps, "the explore start, stop and skid steps", "unload");
    Release(gCast, bp::CoverOwner::Cast, "the power cast's poses", "unload");
    Release(gShake, bp::CoverOwner::Shake, "the body's camera shakes", "unload");
}

std::string Command(std::string const& rest) {
    // `mevr pose covers [lookat|steps|cast|shake] [on|off|auto]`
    std::string which;
    std::string value;
    std::size_t const space = rest.find(' ');
    which = rest.substr(0, space);
    if (space != std::string::npos) value = rest.substr(space + 1);
    if (which == "on" || which == "off" || which == "auto") {
        value = which;
        which.clear();
    }
    Switch const s = value == "on" ? Switch::On : value == "off" ? Switch::Off : Switch::Auto;
    if (!value.empty()) {
        if (which.empty() || which == "lookat") gLook.sw = s;
        if (which.empty() || which == "steps") gSteps.sw = s;
        if (which.empty() || which == "cast") gCast.sw = s;
        if (which.empty() || which == "shake") gShake.sw = s;
    }
    return std::format("pose covers: look-at {}; steps {}; cast {}; shake {}", StatsText(bp::CoverOwner::LookAt, gLook),
        StatsText(bp::CoverOwner::Steps, gSteps), StatsText(bp::CoverOwner::Cast, gCast), StatsText(bp::CoverOwner::Shake, gShake));
}

void LogStats() {
    log::Info("    pose covers: look-at {}; steps {}; cast {}; shake {}", StatsText(bp::CoverOwner::LookAt, gLook),
        StatsText(bp::CoverOwner::Steps, gSteps), StatsText(bp::CoverOwner::Cast, gCast), StatsText(bp::CoverOwner::Shake, gShake));
}

} // namespace mevr::game::pose_covers
