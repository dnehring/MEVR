// SPDX-License-Identifier: MIT
#pragma once

// Held visibility for an eye render whose occlusion dropped out (plugin/RenderLevers, [Performance] heldVisibility;
// research/125 section 7d).
//
// In a fight on ME2 and ME3 an eye's scene render now and then draws everything in its frustum: Umbra reports thousands
// more instances visible than the render before (ME3 about 7,650 draws an eye against 2,600), the render thread pays
// about 1.2 us a draw and the frame is late. The rule: an eye's render marks visible only what Umbra reports AND that eye's
// previous render marked, plus a budget of instances new to it (the larger of a floor and a share of what it held). An
// ordinary render reports few new instances and passes untouched; a burst's flood of new ones is cut to the budget, so
// the eye keeps the set it had a frame ago while Umbra recovers, and a real reveal fills in at the budget's pace.
// Nothing is held across a jump of the view (a cut, a teleport), a stale eye (no render for a while), or the first
// render: those admit everything.
//
// Render thread only (the instance call runs inside the eye's Umbra resolve); no allocation after construction.

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <utility>

namespace mevr::vr::held_visibility {

// An open-addressing set of pointers with a fixed capacity (a power of two); Add refuses past half full.
class PointerSet {
public:
    explicit PointerSet(std::size_t capacity) : slots_(new void*[capacity]), mask_(capacity - 1) { Clear(); }

    void Clear() {
        std::memset(slots_.get(), 0, (mask_ + 1) * sizeof(void*));
        count_ = 0;
    }
    bool Add(void* key) {
        if (key == nullptr || count_ >= (mask_ + 1) / 2) {
            return false;
        }
        std::size_t slot = Slot(key);
        while (slots_[slot] != nullptr) {
            if (slots_[slot] == key) {
                return true;
            }
            slot = (slot + 1) & mask_;
        }
        slots_[slot] = key;
        ++count_;
        return true;
    }
    bool Has(void* key) const {
        if (key == nullptr) {
            return false;
        }
        std::size_t slot = Slot(key);
        while (slots_[slot] != nullptr) {
            if (slots_[slot] == key) {
                return true;
            }
            slot = (slot + 1) & mask_;
        }
        return false;
    }
    std::size_t Count() const { return count_; }
    void Swap(PointerSet& other) {
        slots_.swap(other.slots_);
        std::swap(mask_, other.mask_);
        std::swap(count_, other.count_);
    }

private:
    std::size_t Slot(void* key) const {
        std::uint64_t h = reinterpret_cast<std::uintptr_t>(key) * 0x9E3779B97F4A7C15ull;
        h ^= h >> 31;
        return static_cast<std::size_t>(h) & mask_;
    }
    std::unique_ptr<void*[]> slots_;
    std::size_t mask_;
    std::size_t count_ = 0;
};

struct Rules {
    int newFloor = 300;        // new instances an eye render may always admit
    float newShare = 0.25f;    // ... or this share of what it held, if more
    float jumpUnits = 150.0f;  // the view moved further than this (UU) since the eye's last render: a cut, hold nothing
    float jumpCos = 0.8f;      // ... or turned more than acos(this) (about 37 degrees)
    double staleMs = 250.0;    // the eye's last render is older than this: hold nothing
};

// The menu's choices over [Performance] heldVisibility, heldVisibilityFloor and heldVisibilitySharePct (Advanced >
// Performance > Experiments, "Draw burst limit"; research/125 sections 7f-7g): off (0), standard (2 at Rules' budget, the
// sequels' default) or strict (2 at this budget: ME3's fight bursts nearly gone, more new instances a frame late).
inline constexpr int kStrictFloor = 100;
inline constexpr int kStrictSharePct = 10;
inline constexpr int kStandardSharePct = 25;   // Rules::newShare as a percentage
static_assert(static_cast<int>(Rules{}.newShare * 100.0f + 0.5f) == kStandardSharePct);

// The menu's choice for the keys' values: "off" (the lever 0, or 1 that only counts), "strict" (a budget no larger than
// strict's), else "standard".
constexpr char const* MenuChoice(int lever, int floor, int sharePct) {
    if (lever < 2) {
        return "off";
    }
    return floor <= kStrictFloor && sharePct <= kStrictSharePct ? "strict" : "standard";
}

// What one eye render did (the instance calls that mark visibility).
struct RenderCounts {
    int reported = 0;   // instances Umbra reported visible
    int held = 0;       // ... that the eye's previous render had marked
    int fresh = 0;      // ... new to it and admitted within the budget
    int refused = 0;    // ... new to it past the budget: not marked (only when holding)
    bool holding = false;   // this render held its previous set (false: first, stale, a jump, or measuring only)
};

// The new instances a render holding `held` may admit.
constexpr int Budget(Rules const& rules, std::size_t held) {
    int const share = static_cast<int>(static_cast<float>(held) * rules.newShare);
    return share > rules.newFloor ? share : rules.newFloor;
}

// The view's place and facing, for the jump test.
struct ViewPose {
    float origin[3] = {};
    float forward[3] = {};
    bool valid = false;
};

constexpr bool Jumped(Rules const& rules, ViewPose const& before, ViewPose const& now) {
    if (!before.valid || !now.valid) {
        return true;
    }
    float const dx = now.origin[0] - before.origin[0];
    float const dy = now.origin[1] - before.origin[1];
    float const dz = now.origin[2] - before.origin[2];
    if (dx * dx + dy * dy + dz * dz > rules.jumpUnits * rules.jumpUnits) {
        return true;
    }
    float const dot = now.forward[0] * before.forward[0] + now.forward[1] * before.forward[1] + now.forward[2] * before.forward[2];
    return dot < rules.jumpCos;
}

// One eye's sets. Begin a render, ask Admit for each reported instance, End it.
class Eye {
public:
    // 16K slots (128 KB a set, cleared each render): room for 8,192 instances; an ME3 burst reports about 3,000.
    explicit Eye(std::size_t capacity = std::size_t{1} << 14) : held_(capacity), current_(capacity) {}

    // A render of this eye begins at `nowMs`. hold: the lever holds (false: it only measures, refusing nothing).
    void Begin(Rules const& rules, ViewPose const& pose, double nowMs, bool hold) {
        bool const fresh = haveLast_ && nowMs - lastMs_ <= rules.staleMs && !Jumped(rules, lastPose_, pose);
        held_.Swap(current_);
        current_.Clear();
        if (!fresh) {
            held_.Clear();
        }
        counts_ = {};
        counts_.holding = hold && fresh && held_.Count() > 0;
        budget_ = Budget(rules, held_.Count());
        measuring_ = fresh && held_.Count() > 0;
        lastPose_ = pose;
        lastMs_ = nowMs;
        haveLast_ = true;
    }

    // Whether a reported instance is marked visible in this render.
    bool Admit(void* primitive) {
        ++counts_.reported;
        if (!measuring_) {   // nothing held: everything passes, and becomes the next render's set
            current_.Add(primitive);
            return true;
        }
        if (held_.Has(primitive)) {
            ++counts_.held;
            current_.Add(primitive);
            return true;
        }
        if (!counts_.holding || counts_.fresh < budget_) {
            ++counts_.fresh;
            current_.Add(primitive);
            return true;
        }
        ++counts_.refused;
        return false;
    }

    RenderCounts const& Counts() const { return counts_; }
    // This render was compared with a held set (false: the first, stale, after a jump, or nothing held).
    bool Compared() const { return measuring_; }
    int BudgetNow() const { return budget_; }
    std::size_t HeldCount() const { return held_.Count(); }

    // Forget everything (the lever turned off, a level change): the next render holds nothing.
    void Reset() {
        if (!haveLast_ && held_.Count() == 0 && current_.Count() == 0) {
            return;   // already forgotten: no clearing a megabyte each render while the lever is off
        }
        held_.Clear();
        current_.Clear();
        haveLast_ = false;
        measuring_ = false;
        counts_ = {};
    }

private:
    PointerSet held_;      // what the eye's previous render marked visible
    PointerSet current_;   // what this render has marked so far
    RenderCounts counts_;
    int budget_ = 0;
    bool measuring_ = false;
    ViewPose lastPose_;
    double lastMs_ = 0.0;
    bool haveLast_ = false;
};

}  // namespace mevr::vr::held_visibility
