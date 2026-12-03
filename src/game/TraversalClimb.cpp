// SPDX-License-Identifier: MIT
#include "game/TraversalClimb.hpp"

#include "core/Ini.hpp"
#include "core/Log.hpp"
#include "core/vr/Controllers.hpp"
#include "core/vr/TestRequest.hpp"
#include "engine/SettingsFile.hpp"
#include "engine/XrToUnreal.hpp"
#include "game/ViewAnchor.hpp"
#include "game/WorldTrace.hpp"

#include <Windows.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <sstream>

namespace mevr::game::traversal::climb {
namespace {

enum class State : std::uint8_t { Idle, Requested, Running, Settling };

char const* Name(State s) {
    switch (s) {
    case State::Idle: return "idle";
    case State::Requested: return "requested";
    case State::Running: return "running";
    case State::Settling: return "settling";
    }
    return "?";
}

constexpr double kUnitsPerMeter = 100.0;
constexpr double kRequestTimeoutS = 0.6;  // the game's action starts within a tick or two of TryUseLadder (OnUse is synchronous)
constexpr double kSettleTimeoutS = 1.5;   // walking again after the action's end, at most this long
constexpr double kFallbackNodeAboveFloor = 90.0;  // [verify] a nav node over its floor when the trace finds none

double Now() {
    return static_cast<double>(GetTickCount64()) * 0.001;
}

// Settings (2 s cache; console overrides on top).
tv::ClimbSettings gSettings;
std::optional<tv::Climb> gClimbOverride;
std::uint64_t gSettingsMs = 0;
std::string gSettingsText;

State gState = State::Idle;
tv::ClimbPhase gPhase = tv::ClimbPhase::Approach;
tv::ClimbHands gHands;
tv::Dip gDip;
std::optional<Ladder> gNear;        // the ladder near the pawn this tick (idle)
std::uintptr_t gRouteId = 0;
tv::Route gRoute;
bool gFaceTraced = false;
std::optional<Ladder> gClimbing;    // the ladder of the climb in progress
tv::Route gClimbRoute;
int gSide = -1;                     // the hand that started it (-1: the console's grab)
double gRequestAt = 0.0, gRunAt = 0.0, gEndAt = 0.0;
bool gInterrupted = false;
bool gPaceSet = false;
double gPace = 1.0;
double gStartZ = 0.0, gLastZ = 0.0, gLastZAt = 0.0;
double gPulledM = 0.0, gClimbedM = 0.0;
double gNativeSpeedMS = 1.2;        // [verify] the loop's speed at dilation 1; re-measured from each paced or ridden climb
double gLetGoAt = -1.0;
float gBlack = 0.0f;
int gGrabAsk = -1;                  // `mevr traversal climb grab`: the next armed tick counts as that hand's grab
std::array<double, 2> gBuzzAt{-1.0, -1.0};
std::uint64_t gRuleMs = 0, gNearMs = 0;
bool gRuleNow = false;
std::vector<WorldSegment> gSegments;
std::string gNote = "idle";
std::string gLastClimb;            // the last climb's summary
bool gSummaryPending = false;
struct Counts {
    unsigned entered = 0, grabs = 0, refusedGrabs = 0, commits = 0, refusedCommits = 0, notStarted = 0, climbs = 0,
             interrupted = 0, capped = 0;
} gCounts;

void RefreshSettings() {
    std::uint64_t const now = GetTickCount64();
    if (gSettingsMs != 0 && now - gSettingsMs < 2000) {
        return;
    }
    gSettingsMs = now;
    ini::Loaded const loaded = vr::settings_file::Load(engine::SettingsFile());
    tv::ClimbSettings s;
    auto const number = [&](char const* key) { return ini::GetNumber(loaded.file, "Traversal", key); };
    if (auto const v = ini::Get(loaded.file, "Traversal", "climb")) s.climb = tv::ParseClimb(*v).value_or(s.climb);
    if (auto const v = ini::Get(loaded.file, "Traversal", "climbLetGo")) s.letGo = tv::ParseLetGo(*v).value_or(s.letGo);
    if (auto const v = number("dipPace")) s.dipPace = std::clamp(*v, 1.0, 12.0);
    if (auto const v = number("dipMaxS")) s.dipMaxS = std::clamp(*v, 0.3, 10.0);
    if (auto const v = number("climbFadeS")) s.fadeS = std::clamp(*v, 0.0, 1.0);
    if (auto const v = number("climbReachM")) s.climbReachM = std::clamp(*v, 0.3, 3.0);
    if (auto const v = number("grabM")) s.grabM = std::clamp(*v, 0.02, 0.3);
    if (auto const v = number("rungSpacingM")) s.rungSpacingM = std::clamp(*v, 0.15, 0.6);
    if (auto const v = number("firstRungM")) s.firstRungM = std::clamp(*v, 0.05, 0.8);
    if (auto const v = number("ladderWidthM")) s.widthM = std::clamp(*v, 0.2, 1.2);
    if (auto const v = number("ladderFaceM")) s.faceM = std::clamp(*v, 0.0, 2.0);
    if (auto const v = number("railAboveM")) s.railAboveM = std::clamp(*v, 0.0, 1.5);
    if (auto const v = number("maxPace")) s.maxPace = std::clamp(*v, 1.0, 4.0);
    if (auto const v = number("holdPace")) s.holdPace = std::clamp(*v, 0.005, 0.5);
    if (auto const v = number("hangS")) s.hangS = std::clamp(*v, 1.0, 60.0);
    if (auto const v = number("climbWalkIn")) s.refuseWalkIn = *v == 0.0;  // 0: the game's walk-in refused (the decision); 1 kept
    if (gClimbOverride) s.climb = *gClimbOverride;
    std::string const text = std::format("climb {} (dip pace {:.1f}, at most {:.1f} s black, fade {:.2f} s), reach {:.2f} m, grab {:.2f} m, "
                                         "rungs every {:.2f} m from {:.2f} m, width {:.2f} m, face {:.2f} m, rails {:.2f} m over the landing for a grip from the top, paced up to {:.1f}x (hold {:.2f}, "
                                         "let go: {} after {:.0f} s), the game's walk-in {}",
        tv::Name(s.climb), s.dipPace, s.dipMaxS, s.fadeS, s.climbReachM, s.grabM, s.rungSpacingM, s.firstRungM, s.widthM, s.faceM, s.railAboveM,
        s.maxPace, s.holdPace, tv::Name(s.letGo), s.hangS, s.refuseWalkIn ? "refused" : "kept");
    if (text != gSettingsText) {
        gSettingsText = text;
        log::Info("traversal climb: [Traversal] {}", text);
    }
    gSettings = s;
}

void Haptic(Link const& link, int side, float seconds, float amplitude) {
    if (link.haptic != nullptr && side >= 0 && side < 2) {
        link.haptic(side, seconds, amplitude);
    }
}

// Two short buzzes (a refusal): one now, the second 0.12 s later (Tick plays it).
void Refusal(Link const& link, int side) {
    int const s = side >= 0 ? side : 1;
    Haptic(link, s, 0.04f, 0.6f);
    gBuzzAt[static_cast<std::size_t>(s)] = Now() + 0.12;
}

std::optional<double> Floor(Adapter const& a, tv::Vec3 at) {
    ue3::Object* const tracer = a.tracer != nullptr ? a.tracer() : nullptr;
    if (tracer == nullptr) {
        return std::nullopt;
    }
    return world_trace::FloorZ(tracer, {static_cast<float>(at.x), static_cast<float>(at.y), static_cast<float>(at.z)}, 40.0, 260.0);
}

// The route of a ladder: the core's from the two nodes, the floors under them (traced), the face (one trace into the ladder).
tv::Route RouteOf(Adapter const& a, Ladder const& l, tv::ClimbSettings const& s, bool& faceTraced) {
    tv::Route r = tv::LadderRoute(l.approach, l.exit, s, kUnitsPerMeter, kFallbackNodeAboveFloor);
    std::optional<double> const approachFloor = l.approachFloor ? l.approachFloor : Floor(a, l.approach);
    std::optional<double> const exitFloor = l.exitFloor ? l.exitFloor : Floor(a, l.exit);
    std::optional<double> const bottom = r.fromTop ? exitFloor : approachFloor;
    std::optional<double> const top = r.fromTop ? approachFloor : exitFloor;
    if (bottom) r.bottomFloor = *bottom;
    if (top) r.topFloor = *top;
    faceTraced = false;
    ue3::Object* const tracer = a.tracer != nullptr ? a.tracer() : nullptr;
    double const flat = tv::LengthXY(r.top - r.bottom);
    if (tracer != nullptr && flat > 10.0) {
        // At chest height over the bottom floor, from the bottom node toward the top node: the ladder's face (or the wall it's on).
        double const z = r.bottomFloor + 1.2 * kUnitsPerMeter;
        ue3::Vector const from{static_cast<float>(r.bottom.x), static_cast<float>(r.bottom.y), static_cast<float>(z)};
        tv::Vec3 const end = r.bottom + r.toLadder * flat;
        ue3::Vector const to{static_cast<float>(end.x), static_cast<float>(end.y), static_cast<float>(z)};
        if (auto const hit = world_trace::Along(tracer, from, to, false)) {
            double const d = std::hypot(static_cast<double>(hit->location.x) - r.bottom.x, static_cast<double>(hit->location.y) - r.bottom.y);
            if (d > 10.0 && d < flat) {
                r.faceDistance = d;
                faceTraced = true;
            }
        }
    }
    return r;
}

std::string RouteText(tv::Route const& r, bool traced) {
    return std::format("{} m tall ({} rungs every {:.2f} m), the face {:.2f} m from the bottom node ({}), {:.2f} m wide, the floors {:.0f} / {:.0f}",
        r.Height() / kUnitsPerMeter, tv::RungCount(r), r.rungSpacing / kUnitsPerMeter, r.faceDistance / kUnitsPerMeter,
        traced ? "traced" : "assumed", r.width / kUnitsPerMeter, r.bottomFloor, r.topFloor);
}

void SetPace(Adapter const& a, double pace) {
    if (a.setPace == nullptr) {
        return;
    }
    if (gPaceSet && std::abs(pace - gPace) < 0.005) {
        return;
    }
    if (a.setPace(pace)) {
        gPaceSet = true;
        gPace = pace;
    }
}

void RestorePace(Adapter const& a) {
    if (gPaceSet && a.restorePace != nullptr) {
        a.restorePace();
    }
    gPaceSet = false;
    gPace = 1.0;
}

void EndClimb(Adapter const& a, char const* how) {
    RestorePace(a);
    double const tookS = gEndAt > 0.0 && gRunAt > 0.0 ? gEndAt - gRunAt : 0.0;
    gLastClimb = std::format("{} {} ({}): {:.2f} m climbed in {:.2f} s, {} ({}), pace {:.1f}{}{}", gClimbing ? gClimbing->name : "?",
        tv::Name(gClimbRoute.kind), tv::Name(gSettings.climb), gClimbedM, tookS, how, gInterrupted ? "interrupted" : "its end",
        gSettings.climb == tv::Climb::Dip ? gSettings.dipPace : 1.0, "", "");
    gSummaryPending = true;  // logged after this tick's dip update (the black's length is known once it fades back)
    gState = State::Idle;
    gClimbing.reset();
    gHands.ReleaseAll();
    gNote = "idle";
}

} // namespace

tv::ClimbSettings ReadSettings() {
    RefreshSettings();
    return gSettings;
}

bool Active() {
    return gState != State::Idle || gDip.Active();
}

bool NativeStartRule() {
    return gRuleNow && GetTickCount64() - gRuleMs < 250 && gSettings.refuseWalkIn;
}

bool RefuseNativeStart() {
    return NativeStartRule() && GetTickCount64() - gNearMs < 250;
}

std::vector<WorldSegment> const& WorldSegments() {
    return gSegments;
}

float Tick(Adapter const& a, Link const& link, tv::ClimbSettings const& s, tv::Settings const& vault, tv::Cue& cue) {
    gSettings = s;
    double const now = Now();
    std::uint64_t const nowMs = GetTickCount64();
    bool const scene = !link.menuOpen && !link.authoredSeated;
    gRuleNow = link.headTrackedView && scene && s.climb != tv::Climb::Use && vault.enabled;
    gRuleMs = nowMs;
    for (std::size_t side = 0; side < 2; ++side) {
        if (gBuzzAt[side] > 0.0 && now >= gBuzzAt[side]) {
            Haptic(link, static_cast<int>(side), 0.04f, 0.6f);
            gBuzzAt[side] = -1.0;
        }
    }
    std::optional<tv::Vec3> const pawn = a.pawn != nullptr ? a.pawn() : std::nullopt;
    std::optional<engine::TrackingFrame> const frame = view_anchor::Current();

    // The hands, in the world.
    std::array<tv::ClimbHand, 2> hands{};
    vr::controllers::State const controllers = vr::controllers::Latest();
    if (frame && controllers.active) {
        vr::controllers::Hand const* const in[2] = {&controllers.left, &controllers.right};
        for (std::size_t side = 0; side < 2; ++side) {
            if (!in[side]->gripValid) {
                continue;
            }
            engine::UnrealVector const w = engine::ToWorld(*frame, in[side]->grip.position);
            hands[side].tracked = true;
            hands[side].palm = {w.x, w.y, w.z};
            hands[side].heightM = in[side]->grip.position.y;
            hands[side].grip = in[side]->squeeze;
        }
    }

    // ---- Discovery (no climb of ours under way) ----
    gNear.reset();
    gSegments.clear();
    char const* why = nullptr;
    if (gState == State::Idle && gRuleNow && pawn && a.nearest != nullptr) {
        gNear = a.nearest(*pawn, (std::max)(s.climbReachM * 1.6, 1.6) * kUnitsPerMeter);
        if (gNear) {
            gNearMs = nowMs;
            if (gNear->id != gRouteId) {
                gRouteId = gNear->id;
                gRoute = RouteOf(a, *gNear, s, gFaceTraced);
                log::Info("traversal climb: a ladder near: {} ({}), {}", gNear->name, tv::Name(gRoute.kind), RouteText(gRoute, gFaceTraced));
            }
            // Hand contact takes the rails only: the rungs' heights are guessed (rungSpacingM), and a guessed rung between two real
            // bars stopped the drawn hand on nothing (the owner, 2026-12-03).
            for (tv::Segment const& seg : tv::Segments(gRoute, *pawn, 2.5 * kUnitsPerMeter)) {
                if (seg.rail) {
                    gSegments.push_back({seg.a, seg.b, seg.rail});
                }
            }
            why = a.guard != nullptr ? a.guard() : nullptr;
        }
    }
    bool const armed = gState == State::Idle && gNear && why == nullptr && gRoute.Valid();
    tv::ClimbHandsResult const res = gHands.Step(hands, gState == State::Idle ? gRoute : gClimbRoute, pawn.value_or(tv::Vec3{}), armed,
        now, s);
    for (std::size_t side = 0; side < 2; ++side) {
        if (res.entered[side]) {
            ++gCounts.entered;
            Haptic(link, static_cast<int>(side), 0.015f, 0.3f);  // the light tick: a palm on a rung or rail
        }
        if (res.refused[side]) {
            ++gCounts.refusedGrabs;
            Refusal(link, static_cast<int>(side));
            log::Info("traversal climb: the {} hand's grip at {} didn't take ({})", side == 0 ? "left" : "right",
                gNear ? gNear->name : "?", res.why);
        }
    }
    int grabbed = res.grabbed[0] ? 0 : res.grabbed[1] ? 1 : -1;
    if (gGrabAsk >= 0 && armed) {
        grabbed = gGrabAsk;
        gGrabAsk = -1;
        gSide = -1;
    } else if (grabbed >= 0) {
        gSide = grabbed;
    }

    // ---- The start ----
    if (grabbed >= 0 && armed) {
        ++gCounts.grabs;
        Haptic(link, grabbed, 0.03f, 0.8f);  // the firm click
        char const* const refused = a.commit != nullptr ? a.commit(*gNear) : "no adapter";
        if (refused != nullptr) {
            ++gCounts.refusedCommits;
            Refusal(link, grabbed);
            gHands.ReleaseAll();
            gNote = std::string("refused: ") + refused;
            log::Info("traversal climb: a grip on {} refused: {}", gNear->name, refused);
        } else {
            ++gCounts.commits;
            gState = State::Requested;
            gRequestAt = now;
            gClimbing = gNear;
            gClimbRoute = gRoute;
            gInterrupted = false;
            gPulledM = gClimbedM = 0.0;
            gLetGoAt = -1.0;
            gNote = "asked the game";
            log::Info("traversal climb: {} grip on {}: asked the game's climb ({})", gGrabAsk >= 0 || gSide < 0 ? "the console's" :
                (grabbed == 0 ? "the left hand's" : "the right hand's"), gNear->name, tv::Name(gRoute.kind));
        }
    } else if (gGrabAsk >= 0 && gState == State::Idle && !gNear) {
        log::Info("traversal climb: the console's grab: no ladder near");
        gGrabAsk = -1;
    } else if (gGrabAsk >= 0 && gState == State::Idle && why != nullptr) {
        log::Info("traversal climb: the console's grab refused: {}", why);
        gGrabAsk = -1;
    }

    // ---- The game's climb ----
    Observed const obs = a.observe != nullptr ? a.observe() : Observed{};
    if (gState == State::Requested) {
        if (obs.runs && tv::IsLadder(obs.kind)) {
            gState = State::Running;
            gRunAt = now;
            gClimbRoute.kind = obs.kind;
            gStartZ = gLastZ = pawn ? pawn->z : 0.0;
            gLastZAt = now;
            if (s.climb == tv::Climb::Dip) {
                gDip.Start(now);
                SetPace(a, s.dipPace);
            }
            gNote = std::format("climbing ({})", tv::Name(obs.kind));
            log::Info("traversal climb: the game's {} began {:.2f} s after the grip ({})", tv::Name(obs.kind), now - gRequestAt,
                tv::Name(s.climb));
        } else if (now - gRequestAt > kRequestTimeoutS || (obs.ended && !obs.requested)) {
            ++gCounts.notStarted;
            if (a.cancel != nullptr) a.cancel();
            Refusal(link, gSide);
            gState = State::Idle;
            gClimbing.reset();
            gHands.ReleaseAll();
            gNote = "the game didn't start the climb (facing away from the ladder's top, someone on it, or blocked)";
            log::Info("traversal climb: {}", gNote);
        }
    } else if (gState == State::Running) {
        double const z = pawn ? pawn->z : gLastZ;
        double const sign = gClimbRoute.kind == tv::Kind::LadderUp ? 1.0 : -1.0;
        gClimbedM = (std::max)(0.0, sign * (z - gStartZ) / kUnitsPerMeter);
        if (obs.stage == 2 && now > gLastZAt && gPace > 0.05) {
            double const speed = std::abs(z - gLastZ) / kUnitsPerMeter / (now - gLastZAt) / (gPaceSet ? gPace : 1.0);
            if (std::isfinite(speed) && speed > 0.1 && speed < 6.0) {
                gNativeSpeedMS += (speed - gNativeSpeedMS) * 0.2;
            }
        }
        gLastZ = z;
        gLastZAt = now;
        if (s.climb == tv::Climb::Paced) {
            // Up the ladder: a holding hand's controller going down pulls; down the ladder: going up.
            double const progress = sign * res.pullM;
            if (progress > 0.0) gPulledM += progress;
            bool const holding = gHands.Holding();
            if (!holding && gLetGoAt < 0.0) gLetGoAt = now;
            if (holding) gLetGoAt = -1.0;
            double pace = 1.0;
            if (obs.stage == 2) {
                bool const ride = !holding && gLetGoAt >= 0.0 && (now - gLetGoAt > s.hangS || s.letGo == tv::LetGo::Ride);
                pace = ride ? 1.0 : tv::ClimbPace(gPulledM, gClimbedM, gNativeSpeedMS, s);
            }
            SetPace(a, pace);
        }
        gPhase = tv::Advance(gPhase, {obs.runs, obs.stage, gHands.Holding(), obs.ended, obs.interrupted, false}, s.climb);
        if (obs.ended || !obs.runs) {
            RestorePace(a);
            gState = State::Settling;
            gEndAt = now;
            gInterrupted = obs.interrupted;
            if (gInterrupted) ++gCounts.interrupted;
            gNote = gInterrupted ? "the game's climb was interrupted" : "the game's climb ended";
        }
    } else if (gState == State::Settling) {
        if ((obs.recovered && now - gEndAt > 0.05) || now - gEndAt > kSettleTimeoutS) {
            ++gCounts.climbs;
            EndClimb(a, obs.recovered ? "walking again" : "settle timeout");
        }
    }
    if (gState == State::Idle) {
        gPhase = tv::ClimbPhase::Approach;
    }
    bool const running = gState == State::Requested || gState == State::Running;
    bool const wasCapped = gDip.Capped();
    gBlack = gDip.Update(now, running || gState == State::Settling, gState == State::Idle, gInterrupted && gState == State::Settling, s);
    if (gSummaryPending && !(gDip.Active() && gBlack >= 0.999f && gSettings.climb == tv::Climb::Dip)) {
        gSummaryPending = false;
        if (gSettings.climb == tv::Climb::Dip) {
            gLastClimb += std::format(", black {:.2f} s{}", gDip.BlackS(), gDip.Capped() ? " (the cap)" : "");
        }
        log::Info("traversal climb: {}", gLastClimb);
    }
    if (gDip.Capped() && !wasCapped) {
        ++gCounts.capped;
        log::Info("traversal climb: the dip's cap ({:.1f} s): the view comes back on the ladder", s.dipMaxS);
    }

    // ---- The cue: "Grip ladder" on the face where a grip would act (A doesn't: 2026-12-03, "Use ladder" read as A) ----
    if (vault.cue && gState == State::Idle && gNear && why == nullptr && frame && pawn) {
        tv::Vec3 const approach = gRoute.fromTop ? gRoute.top : gRoute.bottom;
        if (tv::LengthXY(*pawn - approach) <= s.climbReachM * kUnitsPerMeter * 1.5) {
            double const z = gRoute.fromTop ? gRoute.topFloor + 0.2 * kUnitsPerMeter : gRoute.bottomFloor + 1.5 * kUnitsPerMeter;
            tv::Vec3 const at = gRoute.FaceCentre(z);
            tv::Vec3 const exit = gRoute.fromTop ? gRoute.bottom : gRoute.top;
            cue.visible = true;
            cue.kind = tv::Kind::LadderGrip;
            cue.position = engine::ToTracking(*frame, {at.x, at.y, at.z});
            cue.exit = engine::ToTracking(*frame, {exit.x, exit.y, exit.z + 80.0});
            cue.exitValid = true;
            cue.heightDeg = vault.cueHeightDeg;
            cue.serial = static_cast<std::uint32_t>(gNear->id & 0xFFFFFFFFu);
        }
    }
    cue.blink = (std::max)(cue.blink, gBlack);
    return gBlack;
}

std::string StatusJson() {
    namespace json = vr::test_request;
    std::string hands;
    for (int side = 0; side < 2; ++side) {
        auto const& h = gHands[side];
        hands += std::format("{}{{\"holding\":{},\"onRung\":{},\"closed\":{}}}", side ? "," : "", h.holding ? "true" : "false",
            h.onRung ? "true" : "false", h.closed ? "true" : "false");
    }
    return std::format("{{\"climb\":{},\"state\":{},\"phase\":{},\"near\":{},\"route\":{},\"hands\":[{}],\"black\":{},\"pace\":{},"
                       "\"nativeSpeedMS\":{},\"climbedM\":{},\"pulledM\":{},\"segments\":{},\"walkInRefused\":{},\"note\":{},\"last\":{},"
                       "\"counts\":{{\"entered\":{},\"grabs\":{},\"refusedGrabs\":{},\"commits\":{},\"refusedCommits\":{},\"notStarted\":{},"
                       "\"climbs\":{},\"interrupted\":{},\"capped\":{}}}}}",
        json::JsonString(tv::Name(gSettings.climb)), json::JsonString(Name(gState)), json::JsonString(tv::Name(gPhase)),
        json::JsonString(gNear ? gNear->name : gClimbing ? gClimbing->name : ""),
        json::JsonString(gRouteId != 0 ? RouteText(gRoute, gFaceTraced) : ""), hands, json::JsonNumber(gBlack),
        json::JsonNumber(gPaceSet ? gPace : 1.0), json::JsonNumber(gNativeSpeedMS), json::JsonNumber(gClimbedM),
        json::JsonNumber(gPulledM), gSegments.size(), NativeStartRule() ? "true" : "false", json::JsonString(gNote),
        json::JsonString(gLastClimb), gCounts.entered, gCounts.grabs, gCounts.refusedGrabs, gCounts.commits, gCounts.refusedCommits,
        gCounts.notStarted, gCounts.climbs, gCounts.interrupted, gCounts.capped);
}

std::string Command(std::string const& args, Adapter const& a, Link const& link) {
    (void)link;
    std::istringstream words(args);
    std::string verb, value;
    words >> verb >> value;
    verb = ini::Lower(verb);
    value = ini::Lower(value);
    if (verb.empty() || verb == "status") {
        return StatusJson();
    }
    if (verb == "ini") {
        gClimbOverride.reset();
        gSettingsMs = 0;
        RefreshSettings();
        return std::format("traversal climb: {} (from the ini)", tv::Name(gSettings.climb));
    }
    if (auto const c = tv::ParseClimb(verb)) {
        gClimbOverride = *c;
        gSettingsMs = 0;
        RefreshSettings();
        return std::format("traversal climb: {} for this session", tv::Name(*c));
    }
    if (verb == "grab") {
        gGrabAsk = value == "left" ? 0 : 1;
        return std::format("traversal climb: the next tick grips the ladder near with the {} hand (as a grip on a rung would)",
            gGrabAsk == 0 ? "left" : "right");
    }
    if (verb == "reach") {
        // Where the rungs of the ladder near are in tracking space (the view's frame now): a replay's `rat@X@Y@Z` puts the right
        // controller's grip there (tools/make-walk-recording.py), the scripted grip on a rung of the fake headset's run.
        std::optional<engine::TrackingFrame> const frame = view_anchor::Current();
        if (!frame || gRouteId == 0) {
            return "traversal climb: no view frame or no ladder near (stand within reach of one first)";
        }
        std::string out;
        int const rungs = tv::RungCount(gRoute);
        for (int i = 0; i < rungs; ++i) {
            tv::Segment const seg = tv::RungAt(gRoute, i);
            tv::Vec3 const mid = (seg.a + seg.b) * 0.5;
            double const over = (mid.z - (gRoute.fromTop ? gRoute.topFloor : gRoute.bottomFloor)) / kUnitsPerMeter;
            if (over < -1.2 || over > 2.3) continue;
            XrVector3f const t = engine::ToTracking(*frame, {mid.x, mid.y, mid.z});
            out += std::format("{}rung {} ({:.2f} m over the floor): {:.3f}@{:.3f}@{:.3f}", out.empty() ? "" : "; ", i, over, t.x, t.y, t.z);
        }
        if (gRoute.fromTop && gSettings.railAboveM > 0.0) {
            for (int side = 0; side < 2; ++side) {
                tv::Segment const rail = tv::RailAbove(gRoute, side, gSettings.railAboveM * kUnitsPerMeter);
                tv::Vec3 const at = rail.a + (rail.b - rail.a) * 0.8;  // 0.8 of the way up the extension
                XrVector3f const t = engine::ToTracking(*frame, {at.x, at.y, at.z});
                out += std::format("; rail {} above the landing ({:.2f} m over it): {:.3f}@{:.3f}@{:.3f}", side,
                    (at.z - gRoute.topFloor) / kUnitsPerMeter, t.x, t.y, t.z);
            }
        }
        return std::format("traversal climb: {} (head at {:.3f}@{:.3f}@{:.3f}): {}", gNear ? gNear->name : "the ladder",
            frame->head.position.x, frame->head.position.y, frame->head.position.z, out.empty() ? "no rung in reach" : out);
    }
    if (verb == "ladders") {
        if (a.all == nullptr) return "traversal climb: this game's adapter lists no ladders";
        std::optional<tv::Vec3> const pawn = a.pawn != nullptr ? a.pawn() : std::nullopt;
        std::vector<Ladder> const all = a.all();
        std::string out = std::format("traversal climb: {} ladder nodes", all.size());
        for (std::size_t i = 0; i < all.size(); ++i) {
            Ladder const& l = all[i];
            out += std::format("\n  {} {}: ({:.0f}, {:.0f}, {:.0f}) -> ({:.0f}, {:.0f}, {:.0f}), {:+.2f} m{}", i, l.name, l.approach.x,
                l.approach.y, l.approach.z, l.exit.x, l.exit.y, l.exit.z, (l.exit.z - l.approach.z) / kUnitsPerMeter,
                pawn ? std::format(", {:.1f} m from the pawn", tv::Length(l.approach - *pawn) / kUnitsPerMeter) : std::string());
        }
        return out;
    }
    if (verb == "route") {
        std::optional<tv::Vec3> const pawn = a.pawn != nullptr ? a.pawn() : std::nullopt;
        if (!pawn || a.nearest == nullptr) {
            return "traversal climb: no pawn or no adapter";
        }
        double const within = value.empty() ? 30.0 : std::atof(value.c_str());
        std::optional<Ladder> const l = a.nearest(*pawn, within * kUnitsPerMeter);
        if (!l) {
            return std::format("traversal climb: no ladder within {:.0f} m at the pawn's level", within);
        }
        bool traced = false;
        tv::Route const r = RouteOf(a, *l, gSettings, traced);
        return std::format("traversal climb: {} ({}) at ({:.0f}, {:.0f}, {:.0f}) -> ({:.0f}, {:.0f}, {:.0f}), {:.1f} m from the pawn: {}",
            l->name, tv::Name(r.kind), l->approach.x, l->approach.y, l->approach.z, l->exit.x, l->exit.y, l->exit.z,
            tv::LengthXY(l->approach - *pawn) / kUnitsPerMeter, RouteText(r, traced));
    }
    return "usage: mevr traversal climb [status | dip | paced | ride | use | ini | grab [left|right] | route [withinM] | reach]";
}

void Shutdown(Adapter const& a) {
    RestorePace(a);
    gState = State::Idle;
    gDip.Reset();
    gHands.Reset();
    gClimbing.reset();
    gNear.reset();
    gRouteId = 0;
    gSegments.clear();
    gGrabAsk = -1;
    gBlack = 0.0f;
    gClimbOverride.reset();
    gSettingsMs = 0;
    gSettingsText.clear();
    gNote = "idle";
}

} // namespace mevr::game::traversal::climb
