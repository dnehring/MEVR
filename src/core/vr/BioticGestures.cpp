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
    case Gesture::None: break;
    }
    return "none";
}

char const* Key(Gesture gesture) {
    switch (gesture) {
    case Gesture::Lift: return "bioticLift";
    case Gesture::Push: return "bioticPush";
    case Gesture::Pull: return "bioticPull";
    case Gesture::Shield: return "bioticShield";
    case Gesture::Slam: return "bioticSlam";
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
    case Gesture::None: break;
    }
    return "";
}

bool NeedsFocus(Gesture gesture) {
    return gesture != Gesture::Shield && gesture != Gesture::None;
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
        Gesture const last = state.last;
        state = {};
        state.lastCast = lastCast;
        state.lastMotion = lastMotion;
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
    if (state.count == static_cast<int>(state.samples.size())) {
        std::rotate(state.samples.begin(), state.samples.begin() + 1, state.samples.end());
        --state.count;
    }
    state.samples[static_cast<std::size_t>(state.count++)] = now;
    out.palmUp = now.palmUp;
    out.below = now.below;
    out.ahead = now.ahead;
    Sample const* const latest = &state.samples[static_cast<std::size_t>(state.count - 1)];

    bool const open = in.grip < 0.3f;  // no fist (the trigger is the focus)
    bool const cooling = in.time - state.lastCast < s.cooldownS;
    auto switching = [&](Gesture gesture) {
        return state.last != Gesture::None && state.last != gesture && in.time - state.lastMotion < s.switchS;
    };
    // The focus held through the motion: now and where its window starts (pulled as the motion began is enough).
    auto focused = [&](double window) {
        if (!s.requireTrigger) return true;
        Sample const* const start = At(state, in.time - window);
        return in.focus && start != nullptr && start->focus;
    };
    auto fire = [&](Gesture gesture) {
        out.fired = gesture;
        state.lastCast = in.time;
        state.last = gesture;
        if (gesture != Gesture::Shield) state.lastMotion = in.time;
    };
    // A motion that matched: cast, or say why not. True when this tick is spent. `armed` is spent unless the trigger wasn't
    // held (then the same motion casts once it has been held through the window: pulled as the motion starts).
    auto matched = [&](Gesture gesture, double window, bool& armed) {
        if (!focused(window)) {
            out.unfocused = gesture;
            return false;
        }
        armed = false;
        if (cooling || switching(gesture)) {
            out.refused = gesture;
            return false;
        }
        fire(gesture);
        return true;
    };

    // The shield: the chest point, then the grip.
    XrVector3f const centre = ShieldCentre(in.head, s);
    XrVector3f const d{in.hand.position.x - centre.x, in.hand.position.y - centre.y, in.hand.position.z - centre.z};
    out.shieldDistanceM = Length(d);
    bool const inShield = out.shieldDistanceM <= s.shieldRadiusM;
    if (inShield && !state.inShield) out.shieldEntered = true;
    if (!inShield && state.inShield) state.shieldLeft = in.time;
    state.inShield = inShield;
    out.inShield = inShield;
    bool const wasDown = state.gripDown;
    if (state.gripDown ? in.grip < 0.3f : in.grip > 0.6f) state.gripDown = !state.gripDown;
    bool const gripPressed = state.gripDown && !wasDown;
    if (gripPressed && in.gripFree && (inShield || in.time - state.shieldLeft <= s.shieldWindowS)) {
        if (cooling) {
            out.refused = Gesture::Shield;
        } else {
            fire(Gesture::Shield);
            return out;
        }
    }

    // The push (its own detector).
    bool pushArmed = true;
    if (in.pushFired && matched(Gesture::Push, kPullWindowS, pushArmed)) return out;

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
        if (state.pullArmed && open && farthest >= s.pullReachM && travel >= s.pullTravelM && speed >= s.pullSpeedMS &&
            drop < travel) {
            if (matched(Gesture::Pull, kPullWindowS, state.pullArmed)) return out;
        }
    }

    // The lift and the slam: low with the palm up raised fast, or high with the palm down brought down fast.
    if (Sample const* const before = At(state, in.time - kLiftWindowS); before != nullptr && before != latest) {
        double const dt = std::max(in.time - before->time, 1e-3);
        float const speed = static_cast<float>((now.hand.y - before->hand.y) / dt);  // + up
        float lowest = 1e9f;
        float highest = -1e9f;
        for (int i = 0; i < state.count; ++i) {
            Sample const& sample = state.samples[static_cast<std::size_t>(i)];
            if (in.time - sample.time > kLiftLowWithinS) continue;
            if (sample.below >= s.liftLowM && sample.palmUp >= s.liftPalmUp) lowest = std::min(lowest, sample.hand.y);
            if (sample.below <= s.slamHighM && sample.palmUp <= -s.liftPalmUp) highest = std::max(highest, sample.hand.y);
        }
        if (!state.slamArmed && -speed < s.slamSpeedMS * 0.4f) state.slamArmed = true;
        if (state.slamArmed && open && highest > -1e8f && highest - now.hand.y >= s.slamTravelM && -speed >= s.slamSpeedMS &&
            now.palmUp <= -s.liftPalmUp * 0.6f) {
            if (matched(Gesture::Slam, kLiftWindowS, state.slamArmed)) return out;
        }
        if (!state.liftArmed && speed < s.liftSpeedMS * 0.4f) state.liftArmed = true;
        if (state.liftArmed && open && lowest < 1e8f && now.hand.y - lowest >= s.liftTravelM && speed >= s.liftSpeedMS &&
            now.palmUp >= s.liftPalmUp * 0.6f) {
            if (matched(Gesture::Lift, kLiftWindowS, state.liftArmed)) return out;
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
        if (state.seen && ready[i] && !state.wasReady[i] && in.slots[i].present) {
            out.readyNow |= 1u << g;
        }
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

std::vector<char const*> const& AutoCandidates(Game game, Gesture gesture) {
    // research/88 section 3. ME1 (BIOG_2DA_Talents_X labels): Lift, Throw, Barrier, and Singularity on the pull it has no
    // power for (it draws enemies in; the owner, 2026-11-23); no Slam in ME1. ME2 and ME3: no Lift, so Singularity (it lifts
    // what it holds) takes the lift; Slam is the slam (the owner: the lift's inverse).
    static std::vector<char const*> const kNone;
    static std::vector<char const*> const kLe1[kGestures] = {{"TK_Lift"}, {"TK_Throw"}, {"SD_Singularity"}, {"KF_Barrier"}, {}};
    static std::vector<char const*> const kLe2[kGestures] = {{"Singularity"}, {"Throw"}, {"Pull"}, {"Barrier"}, {"Slam"}};
    static std::vector<char const*> const kLe3[kGestures] = {{"Singularity"}, {"Throw"}, {"Pull"}, {"Barrier"}, {"Slam"}};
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
    std::vector<std::string> const& taken) {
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
    for (char const* candidate : AutoCandidates(game, gesture)) {
        if (int const i = find(candidate, true); i >= 0) return i;
    }
    return -1;
}

bool Assignment::Any() const {
    return std::any_of(index.begin(), index.end(), [](int i) { return i >= 0; });
}

Assignment ResolveAll(std::array<std::string, kGestures> const& settings, Game game, std::vector<std::string> const& roster) {
    Assignment out;
    std::vector<std::string> taken;
    // Explicit labels first, so auto never takes a power the player gave another gesture.
    for (int pass = 0; pass < 2; ++pass) {
        for (int g = 0; g < kGestures; ++g) {
            std::string_view const setting = settings[static_cast<std::size_t>(g)];
            bool const automatic = setting.empty() || SameLabel(setting, "auto");
            if ((pass == 0) == automatic) continue;
            int const i = Resolve(setting, game, FromIndex(g), roster, taken);
            out.index[static_cast<std::size_t>(g)] = i;
            if (i >= 0) taken.push_back(roster[static_cast<std::size_t>(i)]);
        }
    }
    return out;
}

}  // namespace mevr::vr::biotics
