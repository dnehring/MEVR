// SPDX-License-Identifier: MIT
#include "core/vr/SceneAction.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <iterator>

namespace mevr::vr::scene_action {
namespace {

#include "core/vr/SceneActionTable.inc"

constexpr double kPi = 3.14159265358979323846;

bool Finite(Vec3 v) {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

char Lower(char c) {
    return static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
}

bool EndsWithNoCase(std::string_view text, std::string_view tail) {
    if (tail.size() > text.size()) return false;
    std::string_view const end = text.substr(text.size() - tail.size());
    for (std::size_t i = 0; i < tail.size(); ++i) {
        if (Lower(end[i]) != Lower(tail[i])) return false;
    }
    return true;
}

bool EqualNoCase(std::string_view a, std::string_view b) {
    return a.size() == b.size() && EndsWithNoCase(a, b);
}

} // namespace

std::string_view Name(Kind kind) {
    switch (kind) {
    case Kind::Drink: return "drink";
    case Kind::Press: return "press";
    case Kind::Take: return "take";
    case Kind::Give: return "give";
    case Kind::Salute: return "salute";
    case Kind::Handshake: return "handshake";
    }
    return "?";
}

bool KindFrom(std::string_view text, Kind* out) {
    for (Kind const k : {Kind::Drink, Kind::Press, Kind::Take, Kind::Give, Kind::Salute, Kind::Handshake}) {
        if (EqualNoCase(text, Name(k))) {
            if (out != nullptr) *out = k;
            return true;
        }
    }
    return false;
}

std::span<Row const> Rows() {
    return {std::begin(kRows), std::end(kRows)};
}

Row const* Find(Game game, std::string_view objectPath) {
    for (Row const& row : Rows()) {
        if (row.game != game || objectPath.size() < row.package.size() + row.matinee.size() + 1) continue;
        if (!EndsWithNoCase(objectPath, row.matinee)) continue;
        std::string_view const before = objectPath.substr(0, objectPath.size() - row.matinee.size());
        if (before.empty() || before.back() != '.') continue;
        std::string_view const head = before.substr(0, before.size() - 1);
        if (!EndsWithNoCase(head, row.package)) continue;
        // The package is a whole name ("X BioD_A.TheWorld..." or "BioD_A.TheWorld..."), not the end of a longer one.
        std::size_t const at = head.size() - row.package.size();
        if (at != 0 && head[at - 1] != ' ' && head[at - 1] != '.') continue;
        return &row;
    }
    return nullptr;
}

bool Usable(Row const& row) {
    float const t[] = {row.handStart, row.equip, row.effect, row.putDown, row.end};
    for (float const v : t) {
        if (!std::isfinite(v) || v < 0.0f) return false;
    }
    return row.handStart < row.equip && row.equip <= row.effect && row.effect <= row.putDown && row.putDown <= row.end &&
           !row.package.empty() && !row.matinee.empty();
}

std::string_view Name(Phase phase) {
    switch (phase) {
    case Phase::Idle: return "idle";
    case Phase::Offer: return "offer";
    case Phase::Held: return "held";
    case Phase::Done: return "done";
    case Phase::Ending: return "ending";
    }
    return "?";
}

std::string_view Name(Change change) {
    switch (change) {
    case Change::None: return "none";
    case Change::Offered: return "offered";
    case Change::InRange: return "in range";
    case Change::Grabbed: return "grabbed";
    case Change::PutBack: return "put back";
    case Change::Drunk: return "drunk";
    case Change::PutDown: return "put down";
    case Change::Cancelled: return "cancelled";
    case Change::Ended: return "ended";
    }
    return "?";
}

bool OwnsArms(Phase phase) {
    return phase != Phase::Idle;
}

bool HoldsMatinee(Phase phase) {
    return phase == Phase::Offer || phase == Phase::Held || phase == Phase::Done;
}

bool EndsAtOnce(Phase phase) {
    return phase == Phase::Ending;
}

bool ShowsAuthored(Phase /*phase*/) {
    return false;  // the rule: in no phase does Shepard's authored animation play on the body the player sees
}

namespace {

Vec3 Flat(Vec3 v) {
    return {v.x, v.y, 0.0};
}

// The point `p` over the prop's own surface: its height there, the prop's own height over its surface kept.
std::optional<Vec3> OnSurface(Vec3 p, Vec3 home, double homeSurface, SurfaceAt const& surfaceAt) {
    if (!surfaceAt) return std::nullopt;
    std::optional<double> const z = surfaceAt({p.x, p.y, homeSurface});
    if (!z || !std::isfinite(*z) || std::abs(*z - homeSurface) > 0.06) return std::nullopt;
    return Vec3{p.x, p.y, *z + (home.z - homeSurface)};
}

} // namespace

Placement OfferPlace(Vec3 eyes, Vec3 right, Vec3 home, std::optional<double> homeSurface, Settings const& settings,
    SurfaceAt const& surfaceAt) {
    Placement out;
    out.at = home;
    if (!Finite(eyes) || !Finite(home) || settings.reachM <= 0.0) {
        out.how = "not moved (no reach)";
        return out;
    }
    Vec3 const toHome = Flat(home - eyes);
    double const flat = ik::Length(toHome);
    if (flat <= settings.reachM + 0.05) {
        out.how = "already within reach";
        return out;
    }
    if (!homeSurface || !std::isfinite(*homeSurface)) {
        out.how = "not moved (no surface found under it)";
        return out;
    }
    Vec3 const forward = toHome * (1.0 / flat);
    Vec3 side = ik::Normalize(Flat(right), {0.0, 0.0, 0.0});
    if (!Finite(side) || ik::Length(side) < 0.5) side = {0.0, 0.0, 0.0};
    // At reachM from the chest, a little to the hand's side (still reachM away: the point turned, not pushed out).
    Vec3 const dir = ik::Normalize(forward * settings.reachM + side * settings.sideM, forward);
    Vec3 const want = Flat(eyes) + dir * settings.reachM;
    if (auto const on = OnSurface(want, home, *homeSurface, surfaceAt)) {
        out.move = true;
        out.at = *on;
        out.how = "on its surface within reach";
        return out;
    }
    // Short of the surface's edge: along the way to where it stands, the first point on the surface, then 4 cm in.
    Vec3 const toward = Flat(home) - want;
    double const span = ik::Length(toward);
    if (span > 1e-6) {
        Vec3 const step = toward * (1.0 / span);
        for (double d = 0.02; d < span; d += 0.02) {
            if (!OnSurface(want + step * d, home, *homeSurface, surfaceAt)) continue;
            double const in = std::min(d + 0.04, span);
            if (auto const on = OnSurface(want + step * in, home, *homeSurface, surfaceAt)) {
                out.move = true;
                out.at = *on;
                out.how = "the surface's edge nearest the reach";
                return out;
            }
        }
    }
    out.how = "not moved (no surface between the reach and where it stands)";
    return out;
}

Placement PutDownPlace(Vec3 hand, Vec3 home, std::optional<double> homeSurface, Vec3 fallback, SurfaceAt const& surfaceAt) {
    Placement out;
    out.move = true;
    out.at = fallback;
    out.how = "where it was offered";
    if (!Finite(hand) || !homeSurface || !std::isfinite(*homeSurface)) return out;
    if (hand.z - *homeSurface > 0.35 || hand.z < *homeSurface - 0.06) return out;
    if (auto const on = OnSurface(hand, home, *homeSurface, surfaceAt)) {
        out.at = *on;
        out.how = "on its surface where the hand let go";
    }
    return out;
}

bool AtMouth(Vec3 prop, Vec3 mouth, Vec3 faceForward, Vec3 propUp, Settings const& settings, double* tiltDeg) {
    if (tiltDeg != nullptr) *tiltDeg = 0.0;
    if (!Finite(prop) || !Finite(mouth) || !Finite(faceForward) || !Finite(propUp)) return false;
    Vec3 const up = ik::Normalize(propUp, {0.0, 0.0, 0.0});
    Vec3 const forward = ik::Normalize(faceForward, {0.0, 0.0, 0.0});
    if (ik::Length(up) < 0.5 || ik::Length(forward) < 0.5) return false;
    // The top tipped toward the face: the up axis's part along the way back from in front of the face (-forward).
    double const toward = std::clamp(-ik::Dot(up, forward), -1.0, 1.0);
    double const tilt = std::asin(toward) * (180.0 / kPi);
    if (tiltDeg != nullptr) *tiltDeg = tilt;
    return ik::Length(prop - mouth) <= settings.mouthM && tilt >= settings.tiltDeg;
}

Step Begin(State& state) {
    State fresh;
    fresh.gripDown[0] = state.gripDown[0];
    fresh.gripDown[1] = state.gripDown[1];
    fresh.phase = Phase::Offer;
    state = fresh;
    return {Change::Offered, -1, {}};
}

Step ForceGrab(State& state, int hand) {
    if (state.phase != Phase::Offer || hand < 0 || hand > 1) return {};
    state.phase = Phase::Held;
    state.hand = hand;
    state.mouthS = 0.0;
    ++state.grabs;
    return {Change::Grabbed, hand, "the console"};
}

Step ForceComplete(State& state) {
    if (state.phase == Phase::Offer) ForceGrab(state, 1);
    if (state.phase != Phase::Held) return {};
    state.phase = Phase::Done;
    state.doneS = 0.0;
    state.drunk = true;
    return {Change::Drunk, state.hand, "the console"};
}

Step ForceCancel(State& state, std::string_view why) {
    if (state.phase != Phase::Offer && state.phase != Phase::Held) return {};
    state.phase = Phase::Ending;
    state.drunk = false;
    int const hand = state.hand;
    state.hand = -1;
    return {Change::Cancelled, hand, why};
}

Step Advance(State& state, Facts const& facts, Settings const& settings) {
    double const dt = std::isfinite(facts.dtS) ? std::clamp(facts.dtS, 0.0, 0.25) : 0.0;
    // Each grip's edges (hysteresis), whatever the phase: a squeeze held from before the offer is no grab.
    bool squeezed[2] = {false, false};
    bool released[2] = {false, false};
    for (int h = 0; h < 2; ++h) {
        HandFacts const& hand = facts.hands[h];
        bool const down = hand.valid && (state.gripDown[h] ? hand.grip > settings.gripOff : hand.grip >= settings.gripOn);
        squeezed[h] = down && !state.gripDown[h];
        released[h] = !down && state.gripDown[h];
        state.gripDown[h] = down;
        state.handToPropM[h] = hand.valid && facts.propValid ? ik::Length(hand.at - facts.prop) : std::nan("");
    }
    state.propToMouthM = facts.propValid && facts.mouthValid ? ik::Length(facts.prop - facts.mouth) : std::nan("");

    if (state.phase == Phase::Idle) return {};
    if (!facts.scene) {
        bool const acting = state.phase != Phase::Idle;
        state.phase = Phase::Idle;
        state.hand = -1;
        return acting ? Step{Change::Ended, -1, "the scene ended"} : Step{};
    }
    if (state.phase == Phase::Ending) return {};  // the module ends the scene; the core waits for it to be gone
    if (facts.dip) return {};  // under a dip from black nothing is judged (nor timed)

    switch (state.phase) {
    case Phase::Offer: {
        if (facts.cancel) return ForceCancel(state, "B");
        state.offerS += dt;
        if (settings.offerS > 0.0 && state.offerS >= settings.offerS) return ForceCancel(state, "no grab in offerS");
        if (!facts.withHim || !facts.propValid) {
            state.inRange[0] = state.inRange[1] = false;
            return {};
        }
        Step step;
        for (int h = 0; h < 2; ++h) {
            double const d = state.handToPropM[h];
            bool const reach = std::isfinite(d) && d <= settings.grabM;
            bool const stays = std::isfinite(d) && d <= settings.rangeLeaveM;
            bool const entered = reach && !state.inRange[h];
            state.inRange[h] = state.inRange[h] ? stays : reach;
            if (squeezed[h] && reach) {
                state.phase = Phase::Held;
                state.hand = h;
                state.mouthS = 0.0;
                ++state.grabs;
                state.inRange[0] = state.inRange[1] = false;
                return {Change::Grabbed, h, {}};
            }
            if (entered && step.change == Change::None) step = {Change::InRange, h, {}};
        }
        return step;
    }
    case Phase::Held: {
        if (facts.cancel) return ForceCancel(state, "B");
        int const h = state.hand;
        if (h < 0 || h > 1 || released[h] || !facts.hands[h].valid || !facts.withHim) {
            state.phase = Phase::Offer;
            state.hand = -1;
            state.mouthS = 0.0;
            ++state.putBacks;
            return {Change::PutBack, h, !facts.withHim ? "the view left him" : "let go away from the mouth"};
        }
        double tilt = 0.0;
        bool const at = facts.propValid && facts.mouthValid &&
                        AtMouth(facts.prop, facts.mouth, facts.faceForward, facts.propUp, settings, &tilt);
        state.tiltDeg = tilt;
        state.mouthS = at ? state.mouthS + dt : 0.0;
        if (at && state.mouthS >= settings.holdS) {
            state.phase = Phase::Done;
            state.doneS = 0.0;
            state.drunk = true;
            return {Change::Drunk, h, {}};
        }
        return {};
    }
    case Phase::Done: {
        int const h = state.hand;
        state.doneS += dt;
        bool const timedOut = settings.drunkS > 0.0 && state.doneS >= settings.drunkS;
        if (h < 0 || h > 1 || released[h] || !facts.hands[h].valid || timedOut || facts.cancel) {
            state.phase = Phase::Ending;
            state.hand = -1;
            return {Change::PutDown, h, timedOut ? "held past drunkS" : facts.cancel ? "B" : "let go"};
        }
        return {};
    }
    default:
        return {};
    }
}

} // namespace mevr::vr::scene_action
