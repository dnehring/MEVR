// SPDX-License-Identifier: MIT
#include "game/PoseCovers.hpp"

#include "core/Log.hpp"
#include "engine/BonePose.hpp"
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

enum class Switch { Auto, On, Off };
struct Part {
    Switch sw = Switch::Auto;
    ue3::Object const* tree = nullptr;  // the tree the objects below were found in
    ULONGLONG foundMs = 0;
    std::vector<ue3::Object*> objects;  // controls (look-at) or locomotion nodes (steps)
    std::vector<std::array<std::int8_t, bp::kMaxCoverChildren>> to;  // steps: each node's moves
    bool published = false;
    bool loggedFound = false;
    std::size_t loggedCount = static_cast<std::size_t>(-1);
    std::uint64_t coveredLogged = 0;
};
Part gLook;
Part gSteps;

std::string NameOf(ue3::Object const* object) {
    ue3::Reflection& r = ue3::runtime::Get();
    return r.NameText(r.ClassOf(object));
}

std::vector<ue3::Object*> FindLookAts(ue3::Object* tree) {
    std::vector<ue3::Object*> out;
    auto const lists = gLists.ElementsOf(tree);
    if (!lists) return out;
    for (std::int32_t i = 0; i < lists->count; ++i) {
        int depth = 0;
        for (ue3::Object* control = gControlHead.Read<ue3::Object*>(lists->At(i)).value_or(nullptr);
             control != nullptr && depth < kMaxControlsPerList;
             control = gNextControl.Read<ue3::Object*>(control).value_or(nullptr), ++depth) {
            if (ue3::IsA(control, gLookAtClass) && out.size() < static_cast<std::size_t>(bp::kMaxCoverControls) &&
                std::find(out.begin(), out.end(), control) == out.end()) {
                out.push_back(control);
            }
        }
    }
    return out;
}

// The explore tree's locomotion nodes and, per child, where its weight goes (-1: keep): Start and SkidTurn onto Moving, Stop
// onto Idle (by the children's names).
void FindLocomotion(ue3::Object* tree, Part& part) {
    part.objects.clear();
    part.to.clear();
    if (gLocomotion.Get() == nullptr) return;
    std::vector<ue3::Object const*> visited;
    std::vector<ue3::Object*> stack{tree};
    while (!stack.empty() && visited.size() < static_cast<std::size_t>(kMaxNodes)) {
        ue3::Object* const node = stack.back();
        stack.pop_back();
        if (node == nullptr || std::find(visited.begin(), visited.end(), node) != visited.end()) continue;
        visited.push_back(node);
        if (!ue3::IsA(node, gBlendBase)) continue;
        std::optional<ue3::Elements> const children = gChildren.ElementsOf(node, kMaxChildren);
        if (!children) continue;
        if (ue3::IsA(node, gLocomotion) && part.objects.size() < static_cast<std::size_t>(bp::kMaxCoverBlends) &&
            children->count <= bp::kMaxCoverChildren) {
            std::array<std::int8_t, bp::kMaxCoverChildren> to{};
            to.fill(-1);
            int idle = -1, start = -1, moving = -1, stop = -1, skid = -1;
            for (std::int32_t i = 0; i < children->count; ++i) {
                std::string const name = ue3::runtime::NameText(gChildName.Read<ue3::Name>(children->At(i)).value_or(ue3::Name{}));
                if (name == "Idle") idle = i;
                else if (name == "Start") start = i;
                else if (name == "Moving") moving = i;
                else if (name == "Stop") stop = i;
                else if (name == "SkidTurn") skid = i;
            }
            if (moving >= 0 && start >= 0) to[static_cast<std::size_t>(start)] = static_cast<std::int8_t>(moving);
            if (moving >= 0 && skid >= 0) to[static_cast<std::size_t>(skid)] = static_cast<std::int8_t>(moving);
            if (idle >= 0 && stop >= 0) to[static_cast<std::size_t>(stop)] = static_cast<std::int8_t>(idle);
            if (std::any_of(to.begin(), to.end(), [](std::int8_t t) { return t >= 0; })) {
                part.objects.push_back(node);
                part.to.push_back(to);
            }
        }
        for (std::int32_t i = 0; i < children->count; ++i) {
            stack.push_back(gChildAnim.Read<ue3::Object*>(children->At(i)).value_or(nullptr));
        }
    }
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
    part.tree = nullptr;
    part.objects.clear();
    part.to.clear();
}

void Step(Part& part, bp::CoverOwner owner, bool wanted, ue3::Object* mesh, ue3::Object* tree, char const* what) {
    if (part.sw == Switch::Off) wanted = false;
    if (!wanted || mesh == nullptr || tree == nullptr) {
        Release(part, owner, what, part.sw == Switch::Off ? "mevr pose covers ... off: the broken run" : "not in first person");
        return;
    }
    ULONGLONG const now = GetTickCount64();
    if (tree != part.tree || now - part.foundMs > kRefindMs) {
        part.tree = tree;
        part.foundMs = now;
        if (owner == bp::CoverOwner::LookAt) {
            part.objects = FindLookAts(tree);
        } else {
            FindLocomotion(tree, part);
        }
        if (part.objects.size() != part.loggedCount) {
            part.loggedCount = part.objects.size();
            std::string names;
            for (ue3::Object* o : part.objects) {
                names += std::format("{}{} '{}'", names.empty() ? "" : ", ", NameOf(o),
                    owner == bp::CoverOwner::LookAt ? ue3::runtime::NameText(gControlName.Read<ue3::Name>(o).value_or(ue3::Name{}))
                                                    : std::string());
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
        ue3::Object* const o = part.objects[i];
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

void Tick(bool firstPerson, bool stepsWanted) {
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
    if (tree != nullptr && !ue3::IsA(tree, gAnimTree)) tree = nullptr;
    Step(gLook, bp::CoverOwner::LookAt, firstPerson || gLook.sw == Switch::On, mesh, tree, "the player's look-at chain");
    Step(gSteps, bp::CoverOwner::Steps, stepsWanted || gSteps.sw == Switch::On, mesh, tree,
        "the explore start, stop and skid steps");
}

void Shutdown() {
    Release(gLook, bp::CoverOwner::LookAt, "the player's look-at chain", "unload");
    Release(gSteps, bp::CoverOwner::Steps, "the explore start, stop and skid steps", "unload");
}

std::string Command(std::string const& rest) {
    // `mevr pose covers [lookat|steps] [on|off|auto]`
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
    }
    return std::format("pose covers: look-at {}; steps {}", StatsText(bp::CoverOwner::LookAt, gLook),
        StatsText(bp::CoverOwner::Steps, gSteps));
}

void LogStats() {
    log::Info("    pose covers: look-at {}; steps {}", StatsText(bp::CoverOwner::LookAt, gLook), StatsText(bp::CoverOwner::Steps, gSteps));
}

} // namespace mevr::game::pose_covers
