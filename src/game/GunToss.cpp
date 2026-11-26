// SPDX-License-Identifier: MIT
#include "game/GunToss.hpp"

#include "core/Ini.hpp"
#include "core/Log.hpp"
#include "core/ik/GunToss.hpp"
#include "core/ik/Throwing.hpp"
#include "core/vr/Handedness.hpp"
#include "core/vr/SettingsFile.hpp"
#include "engine/SettingsFile.hpp"
#include "game/ArmIk.hpp"
#include "game/GamepadMapping.hpp"
#include "game/GunHand.hpp"
#include "game/HandTargets.hpp"
#include "game/Holsters.hpp"
#include "game/SupportGrip.hpp"
#include "game/Weapon.hpp"
#include "ue3/Handles.hpp"
#include "ue3/Runtime.hpp"

#include <Windows.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <format>
#include <numbers>
#include <optional>
#include <sstream>
#include <utility>
#include <string>
#include <vector>

namespace mevr::game::gun_toss {
namespace {

namespace gt = ik::gun_toss;

ue3::FieldRef gOwner{"Engine.Actor", "Owner", ue3::kEveryGame};
ue3::FunctionRef gTrace{"Engine.Actor.Trace", ue3::kEveryGame};
ue3::ClassRef gPawnClass{"Engine.Pawn", ue3::kEveryGame};

constexpr char kBlock[] =
    "\n"
    "[GunToss]\n"
    "; The gun as a prop (research/89 section 9): let go of the gun with a throw or a flick of the wrist and it flies; squeeze\n"
    "; either grip as it comes to your hand to catch it (the hand that catches it is the gun hand then), or pick it up from where\n"
    "; it fell. Nothing fires while it's out of your hand. Left lying, it goes back to its holster after returnS seconds or once you\n"
    "; are returnDistanceM away. on = 0 turns it off (a let-go then always puts the gun back in its holster). tossSpeedMS: how\n"
    "; fast the hand must move at the let-go (m/s), tossSpinDegS: or how fast the wrist must turn (degrees a second); a slower\n"
    "; let-go puts the gun back in its holster as ever. catchRadiusM: how near the gun's handle a squeezing hand must be;\n"
    "; catchBufferS: how early the squeeze may come. onMoved: an older file's on = 0 (the first build's default) moved to 1 once.\n"
    "on = 1\n"
    "onMoved = 1\n"
    "tossSpeedMS = 1.6\n"
    "tossSpinDegS = 540\n"
    "catchRadiusM = 0.10\n"
    "catchBufferS = 0.15\n"
    "returnS = 4\n"
    "returnDistanceM = 2\n";

constexpr float kGripOn = 0.6f;
constexpr float kGripOff = 0.4f;
constexpr double kSpinWindowS = 0.12;   // the wrist's fastest turn within this before the let-go
constexpr double kSpinPairS = 0.03;     // ...each over at least this long
constexpr std::uint64_t kStaleMs = 300; // no update from arm IK this long (first person gone): the toss is over
constexpr std::uint64_t kSwapWaitMs = 300;  // a catch by the other hand: the holsters wait this long at most for the swap

gt::Settings gSettings;
std::optional<bool> gOverride;  // `mevr guntoss on|off`
std::optional<double> gReturnOverride;  // `mevr guntoss returns <s>`: how long it lies before going back (tests)
std::optional<double> gFreezeAt;        // `mevr guntoss freeze at <s>`: a flight held still from then on (tests)
bool gFrozen = false;
std::uint64_t gSettingsAtMs = 0;
bool gTriedAppend = false;
bool gTriedMove = false;

gt::Machine gMachine;
gt::Gun gGun;
std::uintptr_t gWeaponKey = 0;     // the weapon tossed (another one in hand ends the toss)
std::optional<gt::Step> gLast;     // the last update's
std::uint64_t gLastUpdateMs = 0;
std::uint64_t gSwapUntilMs = 0;    // a catch by the other hand: until the host publishes it (0: none)
bool gSwapToLeft = false;
bool gGunGrip = false;             // the gun hand's grip, latched (role order)
std::array<bool, 2> gGrip{};       // each physical hand's grip, latched
std::array<ik::throwing::MotionHistory, 2> gHistory{};
struct Turn {
    double t = 0.0;
    ik::Quat q;
};
std::array<std::vector<Turn>, 2> gTurns{};
ik::throwing::SampleClock gClock;
std::uint64_t gLastSequence = 0;
std::optional<engine::TrackingFrame> gLastTracking;  // the last update's, for the status's tracking-space places (tests)
std::optional<ik::Vec3> gHandleWorld;                // the middle of the gun's handle, the last update (world)
std::chrono::steady_clock::time_point const gEpoch = std::chrono::steady_clock::now();

// What happened, for the status, the log and the haptics.
struct Counts {
    int tosses = 0;
    int slowLetGoes = 0;
    int catches = 0;
    int otherHandCatches = 0;
    int pickUps = 0;
    int bounces = 0;
    int returns = 0;
    int ended = 0;
};
Counts gPeriod;
Counts gTotal;
std::string gStatus = "not run yet";
std::string gLastEvent = "none";
struct LetGo {
    double speedMS = 0.0;
    double spinDegS = 0.0;
    bool toss = false;
};
std::optional<LetGo> gLastLetGo;
struct Buzz {
    int role = 1;
    float seconds = 0.0f;
    float amplitude = 0.0f;
    float hz = 0.0f;
};
std::vector<Buzz> gBuzzes;
// `mevr guntoss throw|drop`: the next release is a toss with this (metres a second forward along the view, up; degrees a second
// about the gun's side), for tests without controllers.
struct Forced {
    double forward = 0.0;
    double up = 0.0;
    double spinDeg = 0.0;
};
std::optional<Forced> gForced;
bool gForceRelease = false;

double Now() {
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - gEpoch).count();
}

void RefreshSettings() {
    std::uint64_t const now = GetTickCount64();
    if (gSettingsAtMs != 0 && now - gSettingsAtMs < 1000) {
        return;
    }
    gSettingsAtMs = now;
    std::filesystem::path const path = engine::SettingsFile();
    ini::Loaded loaded = vr::settings_file::Load(path);
    if (loaded.exists && loaded.file.find("GunToss") == loaded.file.end() && !gTriedAppend) {
        gTriedAppend = true;
        if (std::string const error = vr::settings_file::Append(path, kBlock); error.empty()) {
            log::Info("gun toss: added the [GunToss] defaults to {}", ini::Utf8(path));
        } else {
            log::Warn("gun toss: couldn't add the [GunToss] defaults to {} ({}); they apply", ini::Utf8(path), error);
        }
    } else if (loaded.exists && !gTriedMove && !ini::Get(loaded.file, "GunToss", "onMoved")) {
        // The first build (2026-11-25) appended on = 0; the owner turned it on by default the same day. Moved once, with the
        // marker in the same write, so a later 0 is the player's (core/vr/SettingsFile MoveDefault).
        gTriedMove = true;
        auto const moved = vr::settings_file::MoveDefault(path, "GunToss", "on", "0", "1", "onMoved");
        if (moved.moved && !moved.from.empty()) {
            log::Info("gun toss: [GunToss] on 0 -> 1 (moved once: the gun as a prop is on by default)");
            loaded = vr::settings_file::Load(path);
        } else if (!moved.error.empty()) {
            log::Warn("gun toss: couldn't move [GunToss] on to 1 in {} ({})", ini::Utf8(path), moved.error);
        }
    }
    gt::Settings s;
    auto const number = [&loaded](char const* key, double low, double high, double& out) {
        if (auto const v = ini::GetNumber(loaded.file, "GunToss", key)) {
            out = std::clamp(*v, low, high);
        }
    };
    if (auto const v = ini::GetNumber(loaded.file, "GunToss", "on")) {
        s.on = *v != 0.0;
    }
    number("tossSpeedMS", 0.3, 10.0, s.tossSpeedMS);
    number("tossSpinDegS", 90.0, 5000.0, s.tossSpinDegS);
    number("catchRadiusM", 0.03, 0.30, s.catchRadiusM);
    number("catchBufferS", 0.0, 0.5, s.catchBufferS);
    number("pickupRadiusM", 0.03, 0.40, s.pickupRadiusM);
    number("returnS", 0.5, 60.0, s.returnS);
    number("returnDistanceM", 0.5, 20.0, s.returnDistanceM);
    number("restitution", 0.0, 0.9, s.restitution);
    number("friction", 0.0, 1.0, s.friction);
    if (gOverride) {
        s.on = *gOverride;
    }
    if (gReturnOverride) {
        s.returnS = *gReturnOverride;
    }
    if (s.on != gSettings.on || gStatus == "not run yet") {
        log::Info("gun toss: {}", s.on ? std::format("on: a let-go of the gun at {:.1f} m/s or a flick at {:.0f} degrees a second "
                                                     "tosses it; a squeeze within {:.0f} cm catches it", s.tossSpeedMS, s.tossSpinDegS,
                                             s.catchRadiusM * 100.0)
                                       : std::string("off ([GunToss] on = 0): a let-go of the gun puts it back in its holster"));
    }
    gSettings = s;
}

bool Latch(bool down, float value) {
    return down ? value > kGripOff : value >= kGripOn;
}

ik::Vec3 V(engine::UnrealVector const& v) {
    return {v.x, v.y, v.z};
}
ik::Vec3 V(ue3::Vector const& v) {
    return {static_cast<double>(v.x), static_cast<double>(v.y), static_cast<double>(v.z)};
}
ue3::Vector U(ik::Vec3 v) {
    return {static_cast<float>(v.x), static_cast<float>(v.y), static_cast<float>(v.z)};
}

// The world's first surface on the line, as the pawn's Actor.Trace with actors sees it (pawns and the player's own things
// passed over: the gun lands on a crate, not on a squadmate or in its own holster).
std::optional<gt::Hit> TraceWorld(ue3::Object* tracer, ik::Vec3 from, ik::Vec3 to) {
    ue3::Function* const fn = gTrace.Get();
    double const length = ik::Length(to - from);
    if (fn == nullptr || tracer == nullptr || !(length > 0.05)) {
        return std::nullopt;
    }
    ik::Vec3 const dir = (to - from) * (1.0 / length);
    ik::Vec3 start = from;
    ue3::Class* const pawnClass = gPawnClass.Get();
    for (int attempt = 0; attempt < 3; ++attempt) {
        ue3::Params p(ue3::runtime::Get(), fn);
        if (!p.Valid()) {
            return std::nullopt;
        }
        p.Set("TraceStart", U(start));
        p.Set("TraceEnd", U(to));
        p.SetBool("bTraceActors", true);
        if (!ue3::runtime::Call(tracer, fn, p)) {
            return std::nullopt;
        }
        ue3::Object* const actor = p.Return<ue3::Object*>().value_or(nullptr);
        if (actor == nullptr) {
            return std::nullopt;
        }
        std::optional<ue3::Vector> const hit = p.Get<ue3::Vector>("HitLocation");
        std::optional<ue3::Vector> const normal = p.Get<ue3::Vector>("HitNormal");
        if (!hit || !normal) {
            return std::nullopt;
        }
        ik::Vec3 const at = V(*hit);
        bool const pawn = pawnClass != nullptr && ue3::runtime::Get().IsA(actor, pawnClass);
        bool const own = actor == tracer || gOwner.Read<ue3::Object*>(actor).value_or(nullptr) == tracer;
        if (pawn || own) {
            ik::Vec3 const next = at + dir * 2.0;
            if (ik::Dot(to - next, dir) <= 0.5) {
                return std::nullopt;
            }
            start = next;
            continue;
        }
        ik::Vec3 n = V(*normal);
        double const nl = ik::Length(n);
        if (!(nl > 0.5)) {
            return std::nullopt;
        }
        n = n * (1.0 / nl);
        if (ik::Dot(n, dir) > 0.0) {
            n = n * -1.0;
        }
        return gt::Hit{at, n};
    }
    return std::nullopt;
}

// The wrist's fastest turn (world axes, radians a second) in the last kSpinWindowS of `turns`.
ik::Vec3 Spin(std::vector<Turn> const& turns) {
    ik::Vec3 best;
    double bestRate = 0.0;
    if (turns.size() < 2) {
        return best;
    }
    double const newest = turns.back().t;
    for (std::size_t j = turns.size(); j-- > 0;) {
        if (newest - turns[j].t > kSpinWindowS) {
            break;
        }
        for (std::size_t i = j; i-- > 0;) {
            double const dt = turns[j].t - turns[i].t;
            if (dt < kSpinPairS) {
                continue;
            }
            ik::Quat d = ik::Normalize(turns[j].q * ik::Conjugate(turns[i].q));
            if (d.w < 0.0) {
                d = {-d.x, -d.y, -d.z, -d.w};
            }
            double const s = std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
            double const angle = 2.0 * std::atan2(s, d.w);
            double const rate = angle / dt;
            if (s > 1e-9 && rate > bestRate) {
                bestRate = rate;
                best = ik::Vec3{d.x, d.y, d.z} * (rate / s);
            }
            break;  // the nearest pair this far apart is this sample's
        }
    }
    return best;
}

void QueueBuzz(int physical, bool gunInLeft, float seconds, float amplitude, float hz) {
    gBuzzes.push_back({vr::handedness::RoleOfBody(physical, gunInLeft), seconds, amplitude, hz});
}

char const* HandName(int physical) {
    return physical == 0 ? "left" : "right";
}

void End(char const* why) {
    if (gMachine.Active()) {
        ++gPeriod.ended;
        ++gTotal.ended;
        gLastEvent = why;
        log::Info("gun toss: over: {}", why);
    }
    gMachine.Reset();
    gLast.reset();
    gSwapUntilMs = 0;
    weapon::SetOutOfHand(false);
}

} // namespace

void Update(Frame const& f) {
    RefreshSettings();
    std::uint64_t const nowMs = GetTickCount64();
    gLastUpdateMs = nowMs;
    vr::controllers::State const& roles = f.controllers;
    vr::controllers::State const physical = vr::handedness::Physical(roles);
    bool const gunInLeft = roles.gunInLeft;
    double const upm = f.tracking.unitsPerMeter > 0.0 ? f.tracking.unitsPerMeter : engine::kUnitsPerMeter;

    // Each hand's place and turn in the world, once per new controller sample.
    if (roles.active && roles.sequence != gLastSequence) {
        gLastSequence = roles.sequence;
        if (std::optional<double> const t = gClock.Update(roles.sequence, Now())) {
            for (int h : {0, 1}) {
                vr::controllers::Hand const& hand = h == 0 ? physical.left : physical.right;
                if (!hand.gripValid) {
                    gHistory[static_cast<std::size_t>(h)].Reset();
                    gTurns[static_cast<std::size_t>(h)].clear();
                    continue;
                }
                ik::Vec3 const at = V(engine::ToWorld(f.tracking, hand.grip.position)) * (1.0 / upm);
                if (gHistory[static_cast<std::size_t>(h)].Add(*t, at)) {
                    gTurns[static_cast<std::size_t>(h)].clear();
                }
                std::vector<Turn>& turns = gTurns[static_cast<std::size_t>(h)];
                turns.push_back({*t, hand_targets::WorldRotation(f.tracking, hand.grip.orientation)});
                if (turns.size() > 32) {
                    turns.erase(turns.begin(), turns.begin() + static_cast<std::ptrdiff_t>(turns.size() - 32));
                }
            }
        }
    }
    for (int h : {0, 1}) {
        vr::controllers::Hand const& hand = h == 0 ? physical.left : physical.right;
        gGrip[static_cast<std::size_t>(h)] = roles.active && Latch(gGrip[static_cast<std::size_t>(h)], hand.squeeze);
    }
    bool const wasGunGrip = gGunGrip;
    gGunGrip = roles.active && Latch(gGunGrip, roles.right.squeeze);
    bool const released = (wasGunGrip && !gGunGrip) || std::exchange(gForceRelease, false);
    int const gunPhysical = gunInLeft ? 0 : 1;

    // The weapon the game still has drawn: another one (a switch) or none (put away) ends a toss.
    bool const weaponOut = holsters::WeaponInHand() && weapon::Key() != 0 && (gWeaponKey == 0 || weapon::Key() == gWeaponKey);
    if (gMachine.Active() && (!f.firstPerson || !f.canCarry)) {
        End(!f.firstPerson ? "first person went away (a scene, a menu, third person)" : "the gun's bones went away");
    }

    // The let-go: a toss, or the holsters' as ever.
    if (released && !gMachine.Active()) {
        std::optional<weapon::Grip> const grip = weapon::RightHandGrip();
        bool const eligible = gSettings.on && f.firstPerson && f.canCarry && weaponOut && holsters::SlotsLive() &&
            !holsters::RightHandInSlot() && !support_grip::Held() && grip && f.drawnCarrier;
        double speed = 0.0;
        ik::Vec3 velocity;
        ik::Vec3 spin;
        ik::throwing::MotionHistory const& history = gHistory[static_cast<std::size_t>(gunPhysical)];
        if (history.Count() >= 2) {
            ik::throwing::Release const r = ik::throwing::EstimateRelease(history, history.Newest().t);
            if (r.valid) {
                velocity = r.velocity;
                speed = r.speed;
            }
        }
        spin = Spin(gTurns[static_cast<std::size_t>(gunPhysical)]);
        bool const forced = gForced.has_value();
        if (gForced) {
            engine::Basis const head = engine::OrientationToWorld(f.tracking, f.tracking.head.orientation);
            ik::Vec3 const ahead = ik::Normalize({head.forward.x, head.forward.y, 0.0}, {1.0, 0.0, 0.0});
            velocity = ahead * gForced->forward + ik::Vec3{0.0, 0.0, gForced->up};
            speed = ik::Length(velocity);
            ik::Vec3 const side = ik::Normalize(ik::Cross({0.0, 0.0, 1.0}, ahead), {0.0, 1.0, 0.0});
            spin = side * (gForced->spinDeg * std::numbers::pi / 180.0);
            gForced.reset();
        }
        double const spinDeg = ik::Length(spin) * 180.0 / std::numbers::pi;
        bool const toss = eligible && (forced || gt::IsToss(speed, spinDeg, gSettings));
        if (gSettings.on && eligible) {
            gLastLetGo = LetGo{speed, spinDeg, toss};
        }
        if (toss) {
            auto const componentRotation = ik::RotationOf(f.componentToWorld);
            double const componentScale = ik::Length(ik::TransformDirection(f.componentToWorld, {1.0, 0.0, 0.0}));
            vr::controllers::Hand const& hand = gunPhysical == 0 ? physical.left : physical.right;
            if (componentRotation && componentScale > 1e-6 && hand.gripValid) {
                gt::Release release;
                release.carrier.rotation = ik::Normalize(*componentRotation * f.drawnCarrier->rotation);
                release.carrier.translation = ik::TransformPoint(f.componentToWorld, f.drawnCarrier->translation);
                release.carrier.scale = f.drawnCarrier->scale * componentScale;
                release.handGrip = V(engine::ToWorld(f.tracking, hand.grip.position));
                release.velocity = velocity * upm;
                release.spin = spin;
                release.hand = gunPhysical;
                gGun.barrel = grip->barrel;
                gGun.up = grip->up;
                gGun.muzzle = grip->muzzle;
                if (gMachine.Toss(gGun, release, upm, gSettings)) {
                    gWeaponKey = weapon::Key();
                    ++gPeriod.tosses;
                    ++gTotal.tosses;
                    gLastEvent = std::format("tossed from the {} hand at {:.1f} m/s, turning {:.0f} degrees a second", HandName(gunPhysical),
                        speed, spinDeg);
                    log::Info("gun toss: the gun leaves the {} hand at {:.2f} m/s ({:.2f} {:.2f} {:.2f}), its wrist turning {:.0f} degrees "
                              "a second{}: it flies (catch it with a squeeze of either grip, or pick it up where it falls)",
                        HandName(gunPhysical), speed, velocity.x, velocity.y, velocity.z, spinDeg, forced ? " (mevr guntoss)" : "");
                    QueueBuzz(gunPhysical, gunInLeft, 0.03f, 0.25f, 160.0f);
                }
            }
        } else if (gSettings.on && eligible) {
            ++gPeriod.slowLetGoes;
            ++gTotal.slowLetGoes;
        }
    }

    // The flight, the catch, the return.
    if (gMachine.Active()) {
        gt::Input in;
        in.deltaSeconds = f.deltaSeconds;
        in.unitsPerMeter = upm;
        in.player = V(f.tracking.headWorld);
        in.weaponOut = weaponOut;
        bool const otherCanHold = gun_hand::EitherHand();
        for (int h : {0, 1}) {
            vr::controllers::Hand const& hand = h == 0 ? physical.left : physical.right;
            gt::Hand& to = in.hands[static_cast<std::size_t>(h)];
            to.valid = roles.active && hand.gripValid && (h == gunPhysical || otherCanHold);
            to.grip = V(engine::ToWorld(f.tracking, hand.grip.position));
            to.gripDown = gGrip[static_cast<std::size_t>(h)];
        }
        // `mevr guntoss freeze at <s>` (tests): the flight held still from that moment, for snapshots of it in the air.
        if (gFreezeAt && gMachine.FlightSeconds() >= *gFreezeAt && gMachine.CurrentPhase() == gt::Phase::Flying) {
            if (!gFrozen) {
                gFrozen = true;
                log::Info("gun toss: the flight held still {:.2f} s in (mevr guntoss freeze)", gMachine.FlightSeconds());
            }
            in.deltaSeconds = 0.0;
        }
        ue3::Object* const pawn = f.pawn;
        gt::Step const step = gMachine.Update(in, [pawn](ik::Vec3 from, ik::Vec3 to) { return TraceWorld(pawn, from, to); }, gSettings);
        switch (step.event) {
        case gt::Event::Bounced:
            ++gPeriod.bounces;
            ++gTotal.bounces;
            break;
        case gt::Event::Rested:
            gLastEvent = std::format("it lies {:.1f} m from you after {} bounces", ik::Length(V(f.tracking.headWorld) - step.carrier.translation) / upm,
                gMachine.Bounces());
            log::Info("gun toss: the gun lies still after {:.2f} s and {} bounces; it goes back to its holster in {:.0f} s or once you are "
                      "{:.1f} m away (pick it up with a squeeze)", gMachine.FlightSeconds(), gMachine.Bounces(), gSettings.returnS,
                gSettings.returnDistanceM);
            break;
        case gt::Event::Caught:
        case gt::Event::PickedUp: {
            bool const air = step.event == gt::Event::Caught;
            ++(air ? gPeriod.catches : gPeriod.pickUps);
            ++(air ? gTotal.catches : gTotal.pickUps);
            bool const other = step.hand != gunPhysical;
            if (other) {
                ++gPeriod.otherHandCatches;
                ++gTotal.otherHandCatches;
                gun_hand::CaughtBy(step.hand == 0);
                gSwapToLeft = step.hand == 0;
                gSwapUntilMs = nowMs + kSwapWaitMs;
            }
            gLastEvent = std::format("{} by the {} hand", air ? "caught" : "picked up", HandName(step.hand));
            log::Info("gun toss: {} by the {} hand after {:.2f} s{}", air ? "caught" : "picked up", HandName(step.hand), gMachine.FlightSeconds(),
                other ? ": it is the gun hand now" : "");
            QueueBuzz(step.hand, gunInLeft, 0.05f, 0.7f, 120.0f);
            break;
        }
        case gt::Event::Return:
            ++gPeriod.returns;
            ++gTotal.returns;
            gLastEvent = "back to its holster";
            log::Info("gun toss: the gun goes back to its holster ({}): the holsters put it away as for any let-go",
                !gMachine.Lying() ? "too long in the air" : "left lying, or you walked away from it");
            break;
        case gt::Event::Done:
            if (step.hand < 0) {
                ++gPeriod.ended;
                ++gTotal.ended;
                gLastEvent = weaponOut ? "over" : "the game put the gun away";
                log::Info("gun toss: over ({})", weaponOut ? "eased into the hand" : "the game put the gun away");
            }
            break;
        default:
            break;
        }
        if (step.event == gt::Event::Bounced && step.bounceSpeedMS > 0.8) {
            // A tap in the hand nearer the gun as it hits (the sound is the game's, if any).
            double const dl = ik::Length(in.hands[0].grip - step.carrier.translation);
            double const dr = ik::Length(in.hands[1].grip - step.carrier.translation);
            QueueBuzz(dl < dr ? 0 : 1, gunInLeft, 0.02f, static_cast<float>(std::clamp(step.bounceSpeedMS * 0.08, 0.05, 0.3)), 200.0f);
        }
        gLast = gMachine.Active() ? std::optional<gt::Step>(step) : std::nullopt;
        if (gLast) {
            gt::Segment const handle = gt::Handle(gGun, gLast->carrier);
            gHandleWorld = (handle.a + handle.b) * 0.5;
        }
    } else {
        gLast.reset();
        gHandleWorld.reset();
    }
    gLastTracking = f.tracking;
    if (!gMachine.Active()) {
        gWeaponKey = 0;
    }
    weapon::SetOutOfHand(gMachine.Active());
    if (gSwapUntilMs != 0 && (gunInLeft == gSwapToLeft || nowMs >= gSwapUntilMs)) {
        gSwapUntilMs = 0;
    }
    gStatus = !gSettings.on        ? std::string("off ([GunToss] on = 0)")
        : gMachine.Active()        ? std::format("{} ({:.1f} s since the toss, {} bounces)", gt::PhaseName(gMachine.CurrentPhase()),
                                         gMachine.FlightSeconds(), gMachine.Bounces())
        : !f.firstPerson           ? std::string("standing by: not first person")
        : !f.canCarry              ? std::string("standing by: the gun's bones aren't known on this skeleton")
        : weaponOut                ? std::string("ready: in the hand")
                                   : std::string("ready: no gun drawn");
}

std::optional<Pose> Prop() {
    if (!gLast || !gMachine.Active()) {
        return std::nullopt;
    }
    return Pose{gLast->carrier, gLast->weight};
}

bool OutOfHand() {
    return gMachine.OutOfHand();
}

bool HoldsForHolsters() {
    // Going back (lying too long, or the player gone): the holsters go on with the grip open, and their let-go return puts it
    // away; it lies where it is until the game has.
    return (gMachine.OutOfHand() && gMachine.CurrentPhase() != gt::Phase::Returning) || gSwapUntilMs != 0;
}

void Tick(double /*deltaSeconds*/, Haptics const& haptics) {
    if (gMachine.Active() && GetTickCount64() - gLastUpdateMs > kStaleMs) {
        End("first person went away (arm IK stopped driving the hands)");
    }
    if (haptics.pulseHz != nullptr) {
        for (Buzz const& b : gBuzzes) {
            haptics.pulseHz(b.role, b.seconds, b.amplitude, b.hz);
        }
    }
    gBuzzes.clear();
}

void AdjustPad(gamepad::Options& options) {
    if (gMachine.OutOfHand()) {
        options.rightTrigger = false;  // nothing fires while the gun flies or lies
    }
}

std::string Command(std::string const& args) {
    std::istringstream words(args);
    std::string verb;
    words >> verb;
    if (verb == "on" || verb == "off") {
        gOverride = verb == "on";
        gSettingsAtMs = 0;
        RefreshSettings();
        return std::format("gun toss: {} (until mevr guntoss auto)", verb);
    }
    if (verb == "auto") {
        gOverride.reset();
        gSettingsAtMs = 0;
        RefreshSettings();
        return std::format("gun toss: back to [GunToss] on ({})", gSettings.on ? "on" : "off");
    }
    if (verb == "freeze") {
        std::string what;
        double at = 0.0;
        words >> what >> at;
        if (what == "at" && at >= 0.0) {
            gFreezeAt = at;
            gFrozen = false;
            return std::format("gun toss: the next flight is held still {:.2f} s in (until mevr guntoss freeze off)", at);
        }
        gFreezeAt.reset();
        gFrozen = false;
        return "gun toss: flights run freely";
    }
    if (verb == "end") {
        End("mevr guntoss end: the gun is back in the hand");
        return "gun toss: ended (the gun is the hand's again)";
    }
    if (verb == "returns") {
        std::string value;
        words >> value;
        if (value == "auto" || value.empty()) {
            gReturnOverride.reset();
        } else if (std::optional<double> const s = ini::Number(value)) {
            gReturnOverride = std::clamp(*s, 0.5, 600.0);
        }
        gSettingsAtMs = 0;
        RefreshSettings();
        return std::format("gun toss: a gun left lying goes back to its holster after {:.1f} s{}", gSettings.returnS,
            gReturnOverride ? " (until mevr guntoss returns auto)" : "");
    }
    if (verb == "throw" || verb == "drop") {
        // The next let-go of the gun (or now, if the grip is already open) is a toss with this velocity: forward along the view's
        // facing at `speed`, `up` upward, spinning about the gun's side (world Y) at `spin` degrees a second.
        double speed = 0.0;
        double spin = 0.0;
        double up = 0.0;
        if (verb == "throw") {
            words >> speed >> spin >> up;
            if (!words && speed == 0.0) {
                speed = 2.5;
                up = 2.0;
            }
        }
        gForced = Forced{speed, up, spin};
        gForceRelease = !gGunGrip;
        return std::format("gun toss: the {} let-go of the gun is a toss at {:.1f} m/s, {:.1f} m/s up, turning {:.0f} degrees a second",
            gGunGrip ? "next" : "this tick's", speed, up, spin);
    }
    if (verb.empty() || verb == "status") {
        std::string text = std::format("gun toss: {}\n  last: {}; tosses {}, slow let-goes {}, catches {} ({} by the other hand), pick-ups {}, "
                                       "bounces {}, back to the holster {}, ended {}", gStatus, gLastEvent, gTotal.tosses, gTotal.slowLetGoes,
            gTotal.catches, gTotal.otherHandCatches, gTotal.pickUps, gTotal.bounces, gTotal.returns, gTotal.ended);
        if (gLastLetGo) {
            text += std::format("\n  the last let-go: {:.2f} m/s, {:.0f} degrees a second: {}", gLastLetGo->speedMS, gLastLetGo->spinDegS,
                gLastLetGo->toss ? "a toss" : "the holsters'");
        }
        if (gLast) {
            ik::Vec3 const& p = gLast->carrier.translation;
            text += std::format("\n  the gun at {:.0f} {:.0f} {:.0f}, weight {:.2f}, {:.2f} m/s", p.x, p.y, p.z, gLast->weight, gLast->speedMS);
            if (gLastTracking && gHandleWorld) {
                // Where a replayed hand must be to take it (tracking space, metres: make-walk-recording.py's rat@/lat@).
                XrVector3f const h = engine::ToTracking(*gLastTracking, {gHandleWorld->x, gHandleWorld->y, gHandleWorld->z});
                text += std::format("\n  its handle in tracking space {:.4f} {:.4f} {:.4f}", h.x, h.y, h.z);
            }
        }
        return text;
    }
    return "mevr guntoss [status | on | off | auto | throw <m/s forward> [spin deg/s] [m/s up] | drop | end | returns <s>|auto | "
           "freeze at <s> | freeze off]";
}

std::string StatusJson() {
    std::string where = "null";
    if (gLast) {
        ik::Vec3 const& p = gLast->carrier.translation;
        where = std::format("[{:.1f}, {:.1f}, {:.1f}]", p.x, p.y, p.z);
    }
    return std::format("{{\"on\": {}, \"phase\": \"{}\", \"outOfHand\": {}, \"at\": {}, \"weight\": {:.3f}, \"flightS\": {:.2f}, "
                       "\"bounces\": {}, \"tosses\": {}, \"slowLetGoes\": {}, \"catches\": {}, \"otherHandCatches\": {}, \"pickUps\": {}, "
                       "\"returns\": {}, \"ended\": {}, \"status\": \"{}\", \"last\": \"{}\"}}",
        gSettings.on ? "true" : "false", gt::PhaseName(gMachine.CurrentPhase()), gMachine.OutOfHand() ? "true" : "false", where,
        gLast ? gLast->weight : 0.0, gMachine.FlightSeconds(), gMachine.Bounces(), gTotal.tosses, gTotal.slowLetGoes, gTotal.catches,
        gTotal.otherHandCatches, gTotal.pickUps, gTotal.returns, gTotal.ended, gStatus, gLastEvent);
}

void LogStats() {
    if (gSettings.on || gPeriod.tosses > 0) {
        log::Info("    gun toss: {}; tosses {}, slow let-goes {}, catches {} ({} by the other hand), pick-ups {}, bounces {}, back to the "
                  "holster {}, ended {}", gStatus, gPeriod.tosses, gPeriod.slowLetGoes, gPeriod.catches, gPeriod.otherHandCatches,
            gPeriod.pickUps, gPeriod.bounces, gPeriod.returns, gPeriod.ended);
    }
    gPeriod = {};
}

void Shutdown() {
    End("the mod is unloading");
    gOverride.reset();
    gBuzzes.clear();
    for (auto& h : gHistory) {
        h.Reset();
    }
    for (auto& t : gTurns) {
        t.clear();
    }
    gClock.Reset();
}

} // namespace mevr::game::gun_toss
