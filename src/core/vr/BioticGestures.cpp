// SPDX-License-Identifier: MIT
#include "core/vr/BioticGestures.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>

namespace mevr::vr::biotics {
namespace {

XrVector3f Cross(XrVector3f a, XrVector3f b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
// q v q*.
XrVector3f Rotate(XrQuaternionf q, XrVector3f v) {
    XrVector3f const u{q.x, q.y, q.z};
    XrVector3f const t = Cross(u, v);
    XrVector3f const t2{2.0f * t.x, 2.0f * t.y, 2.0f * t.z};
    XrVector3f const c = Cross(u, t2);
    return {v.x + q.w * t2.x + c.x, v.y + q.w * t2.y + c.y, v.z + q.w * t2.z + c.z};
}
float Length(XrVector3f a) {
    return std::sqrt(a.x * a.x + a.y * a.y + a.z * a.z);
}
// The head's forward (-Z) flattened onto the floor; straight ahead (-Z) when the head looks straight up or down.
XrVector3f FlatForward(XrQuaternionf q) {
    XrVector3f const f = Rotate(q, {0.0f, 0.0f, -1.0f});
    float const l = std::sqrt(f.x * f.x + f.z * f.z);
    return l > 1e-4f ? XrVector3f{f.x / l, 0.0f, f.z / l} : XrVector3f{0.0f, 0.0f, -1.0f};
}

// The newest sample at or before `time` (the oldest if none is that old); null with no samples.
Sample const* At(State const& state, double time) {
    if (state.count == 0) return nullptr;
    Sample const* found = &state.samples[0];
    for (int i = 0; i < state.count; ++i) {
        if (state.samples[static_cast<std::size_t>(i)].time <= time) found = &state.samples[static_cast<std::size_t>(i)];
    }
    return found;
}

bool SameLabel(std::string_view label, std::string_view candidate) {
    auto equal = [](std::string_view a, std::string_view b) {
        return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) {
            return std::tolower(static_cast<unsigned char>(x)) == std::tolower(static_cast<unsigned char>(y));
        });
    };
    if (candidate.empty()) return false;
    if (equal(label, candidate)) return true;
    // "SFXPower_Singularity" and "TK_Lift" also answer to their last word.
    if (auto const underscore = label.rfind('_'); underscore != std::string_view::npos) {
        return equal(label.substr(underscore + 1), candidate);
    }
    return false;
}

constexpr double kLiftWindowS = 0.15;     // the lift's and the slam's speed over this
constexpr double kLiftLowWithinS = 0.5;   // where the hand was low (high) within this
constexpr double kPullWindowS = 0.12;
constexpr double kPullStartWithinS = 0.4;

}  // namespace

int Index(Gesture gesture) {
    switch (gesture) {
    case Gesture::Lift: return 0;
    case Gesture::Push: return 1;
    case Gesture::Pull: return 2;
    case Gesture::Shield: return 3;
    case Gesture::Slam: return 4;
    case Gesture::FistLift: return 5;
    case Gesture::FistPush: return 6;
    case Gesture::FistPull: return 7;
    case Gesture::FistSlam: return 8;
    case Gesture::None: break;
    }
    return -1;
}

Gesture FromIndex(int index) {
    switch (index) {
    case 0: return Gesture::Lift;
    case 1: return Gesture::Push;
    case 2: return Gesture::Pull;
    case 3: return Gesture::Shield;
    case 4: return Gesture::Slam;
    case 5: return Gesture::FistLift;
    case 6: return Gesture::FistPush;
    case 7: return Gesture::FistPull;
    case 8: return Gesture::FistSlam;
    default: break;
    }
    return Gesture::None;
}

char const* Name(Gesture gesture) {
    switch (gesture) {
    case Gesture::Lift: return "lift";
    case Gesture::Push: return "push";
    case Gesture::Pull: return "pull";
    case Gesture::Shield: return "shield";
    case Gesture::Slam: return "slam";
    case Gesture::FistLift: return "fistlift";
    case Gesture::FistPush: return "fistpush";
    case Gesture::FistPull: return "fistpull";
    case Gesture::FistSlam: return "fistslam";
    case Gesture::None: break;
    }
    return "none";
}

char const* KindName(Kind kind) {
    return kind == Kind::Tech ? "tech" : "biotics";
}

char const* KindTitle(Kind kind) {
    return kind == Kind::Tech ? "Tech" : "Biotics";
}

char const* Key(Gesture gesture, Kind kind) {
    bool const tech = kind == Kind::Tech;
    switch (gesture) {
    case Gesture::Lift: return tech ? "techLift" : "bioticLift";
    case Gesture::Push: return tech ? "techPush" : "bioticPush";
    case Gesture::Pull: return tech ? "techPull" : "bioticPull";
    case Gesture::Shield: return tech ? "techShield" : "bioticShield";
    case Gesture::Slam: return tech ? "techSlam" : "bioticSlam";
    case Gesture::FistLift: return tech ? "techFistLift" : "bioticFistLift";
    case Gesture::FistPush: return tech ? "techFistPush" : "bioticFistPush";
    case Gesture::FistPull: return tech ? "techFistPull" : "bioticFistPull";
    case Gesture::FistSlam: return tech ? "techFistSlam" : "bioticFistSlam";
    case Gesture::None: break;
    }
    return "";
}

char const* HowTo(Gesture gesture) {
    switch (gesture) {
    case Gesture::Lift: return "palm up, low: raise it fast";
    case Gesture::Push: return "push your hand toward them";
    case Gesture::Pull: return "arm out: yank it back to you";
    case Gesture::Shield: return "hand on your chest: squeeze the grip";
    case Gesture::Slam: return "palm down, high: bring it down fast";
    case Gesture::FistLift: return "a fist, low: raise it fast";
    case Gesture::FistPush: return "a fist: punch toward them";
    case Gesture::FistPull: return "a fist, arm out: yank it back to you";
    case Gesture::FistSlam: return "a fist, high: bring it down fast";
    case Gesture::None: break;
    }
    return "";
}

bool NeedsFocus(Gesture gesture) {
    return gesture != Gesture::Shield && gesture != Gesture::None;
}

bool IsFist(Gesture gesture) {
    return gesture == Gesture::FistLift || gesture == Gesture::FistPush || gesture == Gesture::FistPull || gesture == Gesture::FistSlam;
}

Gesture Fisted(Gesture gesture) {
    switch (gesture) {
    case Gesture::Lift: return Gesture::FistLift;
    case Gesture::Push: return Gesture::FistPush;
    case Gesture::Pull: return Gesture::FistPull;
    case Gesture::Slam: return Gesture::FistSlam;
    default: break;
    }
    return gesture;
}

XrVector3f ShieldCentre(XrPosef const& head, Settings const& settings) {
    XrVector3f const f = FlatForward(head.orientation);
    return {head.position.x + f.x * settings.shieldAheadM, head.position.y - settings.shieldBelowM,
        head.position.z + f.z * settings.shieldAheadM};
}

XrVector3f LeftPalmNormal(XrPosef const& grip) {
    return Rotate(grip.orientation, {1.0f, 0.0f, 0.0f});
}

Step StepGestures(State& state, Input const& in, Settings const& s) {
    Step out;
    if (!in.tracked) {
        // The hand lost: everything starts over (no motion across the gap).
        double const lastCast = state.lastCast;
        double const lastMotion = state.lastMotion;
        double const lastShield = state.lastShield;
        Gesture const last = state.last;
        state = {};
        state.lastCast = lastCast;
        state.lastMotion = lastMotion;
        state.lastShield = lastShield;
        state.last = last;
        return out;
    }
    XrVector3f const forward = FlatForward(in.head.orientation);
    Sample now;
    now.time = in.time;
    now.hand = in.hand.position;
    now.below = in.head.position.y - in.hand.position.y;
    now.ahead = (in.hand.position.x - in.head.position.x) * forward.x + (in.hand.position.z - in.head.position.z) * forward.z;
    now.palmUp = LeftPalmNormal(in.hand).y;
    now.focus = in.focus;
    now.grip = in.grip;
    now.gripFree = in.gripFree;
    if (state.count == static_cast<int>(state.samples.size())) {
        std::rotate(state.samples.begin(), state.samples.begin() + 1, state.samples.end());
        --state.count;
    }
    state.samples[static_cast<std::size_t>(state.count++)] = now;
    out.palmUp = now.palmUp;
    out.below = now.below;
    out.ahead = now.ahead;
    Sample const* const latest = &state.samples[static_cast<std::size_t>(state.count - 1)];

    // The trigger's hold and the fist layer's fist, for the grace (a motion let go partway, research/88 section 13).
    if (in.focus && !state.focusOn) state.focusSince = in.time;
    state.focusOn = in.focus;
    if (in.focus) state.lastFocus = in.time;
    bool const fistNow = in.grip > 0.6f && in.gripFree;
    bool const layerFist = fistNow && (in.focus || !s.requireTrigger);  // the shield's squeeze (no trigger) is no fist here
    if (layerFist && !state.fistOn) state.fistSince = in.time;
    state.fistOn = layerFist;
    if (layerFist) state.lastFist = in.time;
    bool const fistRecent = s.focusGraceS > 0.0f && !fistNow && in.time - state.lastFist <= s.focusGraceS;

    // The hand's shape through a motion's window: a fist (the grip held as the window began and now, ours to read; or a fist
    // with the focus, held from before the window, opened within the grace) is the fist layer's; open (no grip at the window's
    // start nor now, and no such fist within the grace) the open hand's; anything else (closed midway) none.
    enum class Shape { None, Open, Fist };
    auto shape = [&](double window) {
        Sample const* const start = At(state, in.time - window);
        if (start == nullptr) return Shape::None;
        if (fistNow) {
            if (start->grip > 0.6f && start->gripFree) return Shape::Fist;
        } else if (fistRecent && state.fistSince <= in.time - window && state.lastFist - state.fistSince >= s.focusMinS) {
            return Shape::Fist;  // opened partway: the grace
        }
        if (start->grip < 0.3f && in.grip < 0.3f && !fistRecent) return Shape::Open;
        return Shape::None;
    };
    // The motions' cooldown among themselves; the shield's is its own (a shield never holds back a push, nor a push the shield).
    bool const cooling = in.time - state.lastMotion < s.cooldownS;
    auto switching = [&](Gesture gesture) {
        return state.last != Gesture::None && state.last != gesture && in.time - state.lastMotion < s.switchS;
    };
    // The focus held through the motion: now and where its window starts (pulled as the motion began is enough); or let go
    // partway (the grace: held at least focusMinS, from before the motion's window, let go at most focusGraceS ago).
    auto focused = [&](double window) {
        if (!s.requireTrigger) return true;
        Sample const* const start = At(state, in.time - window);
        if (start == nullptr) return false;
        if (in.focus) return start->focus;
        return s.focusGraceS > 0.0f && in.time - state.lastFocus <= s.focusGraceS && state.focusSince <= in.time - window &&
               state.lastFocus - state.focusSince >= s.focusMinS;
    };
    auto fire = [&](Gesture gesture) {
        out.fired = gesture;
        state.lastCast = in.time;
        if (gesture == Gesture::Shield) {
            state.lastShield = in.time;
        } else {
            state.last = gesture;
            state.lastMotion = in.time;
        }
    };
    // A gesture with a power on it (Input::live): one without spends nothing (a fist drawn back to punch is a fist pull).
    auto live = [&](Gesture gesture) {
        int const i = Index(gesture);
        return i >= 0 && ((in.live >> i) & 1u) != 0;
    };
    // A motion that matched: cast, or say why not. True when this tick is spent. `armed` is spent unless the trigger wasn't
    // held (then the same motion casts once it has been held through the window: pulled as the motion starts).
    auto matched = [&](Gesture gesture, double window, bool& armed) {
        if (!focused(window)) {
            out.unfocused = gesture;
            return false;
        }
        armed = false;  // reported once a motion, whatever follows
        if (!live(gesture)) {
            out.unassigned = gesture;  // no cooldown, no arm's return: the next motion is free
            return false;
        }
        if (cooling || switching(gesture)) {
            out.refused = gesture;
            return false;
        }
        fire(gesture);
        if (s.requireTrigger && !in.focus) {
            out.graced = true;
            out.releasedS = static_cast<float>(in.time - state.lastFocus);
        }
        if (IsFist(gesture) && !fistNow) {
            out.graced = true;
            out.releasedS = std::max(out.releasedS, static_cast<float>(in.time - state.lastFist));
        }
        return true;
    };
    // The wind-up: the motion furthest on its way to casting, among those that would cast now.
    auto consider = [&](Gesture gesture, float progress, double window) {
        if (!(progress > 0.0f) || !live(gesture) || !focused(window) || cooling || switching(gesture)) return;
        progress = std::min(progress, 1.0f);
        if (progress > out.progress) {
            out.progress = progress;
            out.building = gesture;
        }
    };

    // The shield: the grip alone, the hand still on the chest, held a moment (the owner, 2026-11-25).
    XrVector3f const centre = ShieldCentre(in.head, s);
    XrVector3f const d{in.hand.position.x - centre.x, in.hand.position.y - centre.y, in.hand.position.z - centre.z};
    out.shieldDistanceM = Length(d);
    bool const inShield = out.shieldDistanceM <= s.shieldRadiusM;
    if (!inShield && state.inShield) state.shieldLeft = in.time;
    state.inShield = inShield;
    out.inShield = inShield;
    // The trigger held now or a moment ago: the chest is a push's or a punch's start, never the shield's.
    bool const focusNear = s.requireTrigger && in.time - state.lastFocus <= s.shieldFocusClearS;
    bool const onChest = inShield || (s.shieldWindowS > 0.0f && in.time - state.shieldLeft <= s.shieldWindowS);
    out.shieldOffered = onChest && !focusNear;
    out.shieldEntered = out.shieldOffered && !state.shieldOffered;
    state.shieldOffered = out.shieldOffered;
    float handSpeed = 0.0f;  // over the last 0.1 s
    if (Sample const* const before = At(state, in.time - 0.1); before != nullptr && before != latest) {
        XrVector3f const moved{now.hand.x - before->hand.x, now.hand.y - before->hand.y, now.hand.z - before->hand.z};
        handSpeed = Length(moved) / static_cast<float>(std::max(in.time - before->time, 1e-3));
    }
    bool const still = handSpeed <= s.shieldStillMS;
    bool const wasDown = state.gripDown;
    if (state.gripDown ? in.grip < 0.3f : in.grip > 0.6f) state.gripDown = !state.gripDown;
    bool const gripPressed = state.gripDown && !wasDown;
    if (gripPressed && in.gripFree && out.shieldOffered) {
        if (still) {
            state.shieldPending = true;
            state.shieldSqueezedAt = in.time;
        } else {
            out.shieldDropped = "the hand was moving (a motion from the chest, not the shield)";
        }
    }
    if (state.shieldPending) {
        char const* why = !state.gripDown       ? "the grip let go before the hold"
                          : !in.gripFree        ? "the squeeze went to something else"
                          : focusNear           ? "the trigger came: a fist, not the shield"
                          : !onChest            ? "the hand left the chest"
                          : !still              ? "the hand moved off (a motion from the chest, not the shield)"
                                                : nullptr;
        if (why != nullptr) {
            state.shieldPending = false;
            out.shieldDropped = why;
        } else if (in.time - state.shieldSqueezedAt >= s.shieldHoldS) {
            state.shieldPending = false;
            if (!live(Gesture::Shield)) {
                out.unassigned = Gesture::Shield;
            } else if (in.time - state.lastShield < s.cooldownS) {
                out.refused = Gesture::Shield;
            } else {
                fire(Gesture::Shield);
                return out;
            }
        } else if (live(Gesture::Shield) && in.time - state.lastShield >= s.cooldownS) {
            // The hold's own wind-up.
            out.building = Gesture::Shield;
            out.progress = std::clamp(static_cast<float>((in.time - state.shieldSqueezedAt) / std::max(s.shieldHoldS, 1e-3f)), 0.0f, 1.0f);
        }
    }

    // The push (its own detector).
    bool pushArmed = true;
    if (in.pushProgress > 0.0f) {
        if (Shape const hand = shape(kPullWindowS); hand != Shape::None) {
            consider(hand == Shape::Fist ? Gesture::FistPush : Gesture::Push, in.pushProgress, kPullWindowS);
        }
    }
    if (in.pushFired) {
        Shape const hand = shape(kPullWindowS);
        if (hand != Shape::None && matched(hand == Shape::Fist ? Gesture::FistPush : Gesture::Push, kPullWindowS, pushArmed)) return out;
    }

    // The pull: the arm was out, the hand comes in fast, mostly level.
    if (Sample const* const before = At(state, in.time - kPullWindowS); before != nullptr && before != latest) {
        double const dt = std::max(in.time - before->time, 1e-3);
        float const speed = static_cast<float>((before->ahead - now.ahead) / dt);
        if (!state.pullArmed && speed < s.pullSpeedMS * 0.4f) state.pullArmed = true;
        float farthest = -1e9f;
        float farthestY = now.hand.y;
        for (int i = 0; i < state.count; ++i) {
            Sample const& sample = state.samples[static_cast<std::size_t>(i)];
            if (in.time - sample.time <= kPullStartWithinS && sample.ahead > farthest) {
                farthest = sample.ahead;
                farthestY = sample.hand.y;
            }
        }
        float const travel = farthest - now.ahead;
        float const drop = std::abs(farthestY - now.hand.y);
        Shape const hand = shape(kPullWindowS);
        if (state.pullArmed && hand != Shape::None && farthest >= s.pullReachM && speed > 0.0f && travel > 0.0f &&
            drop < std::max(travel, 0.03f)) {
            consider(hand == Shape::Fist ? Gesture::FistPull : Gesture::Pull, std::min(speed / s.pullSpeedMS, travel / s.pullTravelM),
                kPullWindowS);
        }
        if (state.pullArmed && hand != Shape::None && farthest >= s.pullReachM && travel >= s.pullTravelM &&
            speed >= s.pullSpeedMS && drop < travel) {
            if (matched(hand == Shape::Fist ? Gesture::FistPull : Gesture::Pull, kPullWindowS, state.pullArmed)) return out;
        }
    }

    // The lift and the slam: low with the palm up raised fast, or high with the palm down brought down fast.
    if (Sample const* const before = At(state, in.time - kLiftWindowS); before != nullptr && before != latest) {
        double const dt = std::max(in.time - before->time, 1e-3);
        float const speed = static_cast<float>((now.hand.y - before->hand.y) / dt);  // + up
        Shape const hand = shape(kLiftWindowS);
        bool const fist = hand == Shape::Fist;  // a fist's palm faces anywhere: no palm rule
        // The main direction over the window: up or down more than across (a rising or falling punch is a punch).
        float const across = std::hypot(now.hand.x - before->hand.x, now.hand.z - before->hand.z);
        float const rise = now.hand.y - before->hand.y;
        bool const upright = rise >= s.liftUpright * across;
        bool const downright = -rise >= s.liftUpright * across;
        float lowest = 1e9f;
        float highest = -1e9f;
        for (int i = 0; i < state.count; ++i) {
            Sample const& sample = state.samples[static_cast<std::size_t>(i)];
            if (in.time - sample.time > kLiftLowWithinS) continue;
            if (sample.below >= s.liftLowM && (fist || sample.palmUp >= s.liftPalmUp)) lowest = std::min(lowest, sample.hand.y);
            if (sample.below <= s.slamHighM && (fist || sample.palmUp <= -s.liftPalmUp)) highest = std::max(highest, sample.hand.y);
        }
        if (state.slamArmed && hand != Shape::None && highest > -1e8f && -speed > 0.0f && downright &&
            (fist || now.palmUp <= -s.liftPalmUp * 0.6f)) {
            consider(fist ? Gesture::FistSlam : Gesture::Slam, std::min(-speed / s.slamSpeedMS, (highest - now.hand.y) / s.slamTravelM),
                kLiftWindowS);
        }
        if (state.liftArmed && hand != Shape::None && lowest < 1e8f && speed > 0.0f && upright &&
            (fist || now.palmUp >= s.liftPalmUp * 0.6f)) {
            consider(fist ? Gesture::FistLift : Gesture::Lift, std::min(speed / s.liftSpeedMS, (now.hand.y - lowest) / s.liftTravelM),
                kLiftWindowS);
        }
        if (!state.slamArmed && -speed < s.slamSpeedMS * 0.4f) state.slamArmed = true;
        if (state.slamArmed && hand != Shape::None && highest > -1e8f && highest - now.hand.y >= s.slamTravelM &&
            -speed >= s.slamSpeedMS && downright && (fist || now.palmUp <= -s.liftPalmUp * 0.6f)) {
            if (matched(fist ? Gesture::FistSlam : Gesture::Slam, kLiftWindowS, state.slamArmed)) return out;
        }
        if (!state.liftArmed && speed < s.liftSpeedMS * 0.4f) state.liftArmed = true;
        if (state.liftArmed && hand != Shape::None && lowest < 1e8f && now.hand.y - lowest >= s.liftTravelM &&
            speed >= s.liftSpeedMS && upright && (fist || now.palmUp >= s.liftPalmUp * 0.6f)) {
            if (matched(fist ? Gesture::FistLift : Gesture::Lift, kLiftWindowS, state.liftArmed)) return out;
        }
    }
    return out;
}

// ---- What the hand shows ---------------------------------------------------------------------------------------------------

Look StepLook(LookState& state, LookInput const& in) {
    Look out;
    // Each gesture's readiness: its power enabled and its cooldown run out. A shared cooldown (ME2, ME3) is one: the longest.
    float sharedLeft = 0.0f;
    bool anyEnabled = false;
    for (Slot const& slot : in.slots) {
        if (slot.present) {
            sharedLeft = std::max(sharedLeft, std::clamp(slot.cooldown, 0.0f, 1.0f));
            anyEnabled = anyEnabled || slot.enabled;
        }
    }
    std::array<bool, kGestures> ready{};
    std::array<float, kGestures> fill{};
    for (int g = 0; g < kGestures; ++g) {
        Slot const& slot = in.slots[static_cast<std::size_t>(g)];
        float const left = in.shared ? sharedLeft : std::clamp(slot.cooldown, 0.0f, 1.0f);
        fill[static_cast<std::size_t>(g)] = slot.present ? 1.0f - left : 0.0f;
        ready[static_cast<std::size_t>(g)] = slot.present && slot.enabled && left <= 0.0f;
    }
    // A tick and a flare the moment one is ready again (not at the first look: nothing was cooling then).
    for (int g = 0; g < kGestures; ++g) {
        std::size_t const i = static_cast<std::size_t>(g);
        bool const present = in.slots[i].present;
        if (present && fill[i] < 1.0f) state.cooled[i] = true;  // its cooldown ran (or the shared one did)
        if (state.seen && ready[i] && !state.wasReady[i] && present && state.cooled[i]) {
            out.readyNow |= 1u << g;
        }
        if (ready[i] || !present) state.cooled[i] = false;
        state.wasReady[i] = ready[i];
    }
    if (in.shared && out.readyNow != 0) {
        out.readyNow = 1u;  // one cooldown: one tick
    }
    state.seen = true;
    if (out.readyNow != 0) {
        state.flareAt = in.time;
    }
    // The glow: an ember while cooling, rising with the recharge, full when ready; eased (0.12 s), and only while primed.
    float best = 0.0f;
    bool anyReady = false;
    for (int g = 0; g < kGestures; ++g) {
        std::size_t const i = static_cast<std::size_t>(g);
        if (in.slots[i].present && in.slots[i].enabled) {
            best = std::max(best, fill[i]);
            anyReady = anyReady || ready[i];
        }
    }
    float const want = !in.primed || !anyEnabled ? 0.0f : anyReady ? 1.0f : 0.18f + 0.42f * best;
    float const dt = static_cast<float>(std::clamp(in.time - state.lastTime, 0.0, 0.1));
    state.lastTime = in.time;
    float const k = 1.0f - std::exp(-dt / 0.12f);
    state.glow += (want - state.glow) * k;
    if (std::abs(want - state.glow) < 1e-3f) state.glow = want;
    out.glow = state.glow;
    float const since = static_cast<float>(in.time - state.flareAt);
    out.flare = since >= 0.0f && since < 0.35f ? 1.0f - since / 0.35f : 0.0f;
    // The ring, only while primed: one for a shared cooldown, else a segment per gesture with a power.
    if (in.primed) {
        if (in.shared) {
            if (anyEnabled || sharedLeft > 0.0f) {
                out.ring = 1;
                out.fill[0] = 1.0f - sharedLeft;
                out.ready[0] = anyReady;
                out.gesture[0] = -1;
            }
        } else {
            for (int g = 0; g < kGestures && out.ring < kRingMax; ++g) {
                std::size_t const i = static_cast<std::size_t>(g);
                if (!in.slots[i].present) continue;
                std::size_t const r = static_cast<std::size_t>(out.ring++);
                out.fill[r] = fill[i];
                out.ready[r] = ready[i];
                out.gesture[r] = g;
            }
        }
    }
    return out;
}

// ---- The assignment ------------------------------------------------------------------------------------------------------

std::vector<char const*> const& AutoCandidates(Game game, Gesture gesture, Kind kind) {
    if (kind == Kind::Tech) {
        // research/88 section 15, the owner's choice of 2026-12-01 ("by what the hand does"): the push zaps (Overload); the fist
        // punch throws a fireball (Incinerate; ME1 Sabotage's beacon); the pull draws their shields in (Energy Drain; ME1 AI
        // Hacking turns them to your side); the fist yank seizes their systems (AI Hacking; ME3 Sabotage; ME1 Neural Shock); the
        // lift raises a drone from the palm (Combat Drone, else ME3's Defense Drone); the fist lift freezes them (Cryo Blast, as the
        // biotics' fist lift holds them in Stasis); the slam sets something down (ME3 Sentry Turret, else Decoy; ME1 Damping's
        // beacon); the fist slam ME2's Neural Shock; the grip at the chest the armour (Tech Armor, else Geth Shield Boost or
        // Defense Matrix; ME1 Shield Boost). The labels as each roster gives them: ME1's 2DA labels, ME2's base names, ME3's
        // PowerName (its Sabotage is "Hacking", its Defense Drone "ProtectorDrone", its Defense Matrix "GethShieldBoost"); ME2's
        // Cryo Blast, Energy Drain and Tech Armor are "CryoFreeze", "ShieldJack", "PowerArmor". Checked against the game files'
        // power census (every power class's default PowerName and BaseName, research/86 section 2; research/88 section 15).
        static std::vector<char const*> const kTechLe1[kGestures] = {{}, {"EL_EMP_Delivery"}, {"DC_Hacking"}, {"AR_ShieldBoost"},
            {"EL_Damping_Delivery"}, {}, {"DC_Sabotage_Delivery"}, {"MD_Shock"}, {}};
        static std::vector<char const*> const kTechLe2[kGestures] = {{"CombatDrone"}, {"Overload"}, {"ShieldJack"},
            {"PowerArmor", "GethShieldBoost"}, {}, {"CryoFreeze"}, {"Incinerate"}, {"AIHacking"}, {"NeuralShock"}};
        static std::vector<char const*> const kTechLe3[kGestures] = {{"CombatDrone", "ProtectorDrone"}, {"Overload"}, {"EnergyDrain"},
            {"TechArmor", "GethShieldBoost"}, {"SentryTurret", "Decoy"}, {"CryoBlast"}, {"Incinerate"}, {"Hacking"}, {}};
        static std::vector<char const*> const kNoTech;
        int const t = Index(gesture);
        if (t < 0) return kNoTech;
        switch (game) {
        case Game::LE1: return kTechLe1[t];
        case Game::LE2: return kTechLe2[t];
        case Game::LE3: return kTechLe3[t];
        }
        return kNoTech;
    }
    // research/88 section 3. ME1 (BIOG_2DA_Talents_X labels): Lift, Throw, Barrier, and Singularity on the pull it has no
    // power for (it draws enemies in; the owner, 2026-11-23); no Slam in ME1. ME2 and ME3: no Lift, so Singularity (it lifts
    // what it holds) takes the lift; Slam is the slam (the owner: the lift's inverse).
    // The fist layer (research/88 section 9), by what each power does (research/86's attack shapes): the fist punch charges or
    // throws a bolt (Biotic Charge, else Warp, else Flare); the fist yank drains or seizes (Reave, Dark Channel, Dominate); the
    // fist slam hits the ground around or ahead (Nova, else Shockwave); the fist lift holds them up (Stasis, else Shockwave,
    // whose columns lift what they pass). ME1 has Warp and Stasis left.
    static std::vector<char const*> const kNone;
    static std::vector<char const*> const kLe1[kGestures] = {{"TK_Lift"}, {"TK_Throw"}, {"SD_Singularity"}, {"KF_Barrier"}, {},
        {"KF_Stasis"}, {"SD_Warp"}, {}, {}};
    static std::vector<char const*> const kLe2[kGestures] = {{"Singularity"}, {"Throw"}, {"Pull"}, {"Barrier"}, {"Slam"},
        {"Stasis", "Shockwave"}, {"BioticCharge", "Charge", "Warp", "Flare"}, {"Reave", "Dominate"}, {"Shockwave"}};
    static std::vector<char const*> const kLe3[kGestures] = {{"Singularity"}, {"Throw"}, {"Pull"}, {"Barrier"}, {"Slam"},
        {"Stasis", "Shockwave"}, {"BioticCharge", "Charge", "Warp", "Flare"}, {"Reave", "DarkChannel", "Dominate"},
        {"Nova", "Shockwave"}};
    int const i = Index(gesture);
    if (i < 0) return kNone;
    switch (game) {
    case Game::LE1: return kLe1[i];
    case Game::LE2: return kLe2[i];
    case Game::LE3: return kLe3[i];
    }
    return kNone;
}

int Resolve(std::string_view setting, Game game, Gesture gesture, std::vector<std::string> const& roster,
    std::vector<std::string> const& taken, Kind kind) {
    auto trimmed = setting;
    while (!trimmed.empty() && std::isspace(static_cast<unsigned char>(trimmed.front()))) trimmed.remove_prefix(1);
    while (!trimmed.empty() && std::isspace(static_cast<unsigned char>(trimmed.back()))) trimmed.remove_suffix(1);
    auto find = [&](std::string_view label, bool skipTaken) {
        for (std::size_t i = 0; i < roster.size(); ++i) {
            if (!SameLabel(roster[i], label)) continue;
            if (skipTaken && std::any_of(taken.begin(), taken.end(), [&](std::string const& t) { return t == roster[i]; })) continue;
            return static_cast<int>(i);
        }
        return -1;
    };
    if (SameLabel(trimmed, "none") || trimmed == "0") return -1;
    if (!trimmed.empty() && !SameLabel(trimmed, "auto")) return find(trimmed, false);
    for (char const* candidate : AutoCandidates(game, gesture, kind)) {
        if (int const i = find(candidate, true); i >= 0) return i;
    }
    return -1;
}

bool Assignment::Any() const {
    return std::any_of(index.begin(), index.end(), [](int i) { return i >= 0; });
}

Assignment ResolveAll(std::array<std::string, kGestures> const& settings, Game game, std::vector<std::string> const& roster,
    Kind kind) {
    Assignment out;
    std::vector<std::string> taken;
    // Explicit labels first, so auto never takes a power the player gave another gesture; auto in kResolveOrder.
    for (int pass = 0; pass < 2; ++pass) {
        for (Gesture const gesture : kResolveOrder) {
            int const g = Index(gesture);
            std::string_view const setting = settings[static_cast<std::size_t>(g)];
            bool const automatic = setting.empty() || SameLabel(setting, "auto");
            if ((pass == 0) == automatic) continue;
            int const i = Resolve(setting, game, FromIndex(g), roster, taken, kind);
            out.index[static_cast<std::size_t>(g)] = i;
            if (i >= 0) taken.push_back(roster[static_cast<std::size_t>(i)]);
        }
    }
    return out;
}

}  // namespace mevr::vr::biotics
