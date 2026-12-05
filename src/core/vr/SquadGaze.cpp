// SPDX-License-Identifier: MIT
#include "core/vr/SquadGaze.hpp"

#include <algorithm>
#include <cmath>

namespace mevr::vr::squad_gaze {
namespace {

constexpr double kPi = 3.14159265358979323846;

double Length(Vec3 const& v) {
    return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
}
Vec3 Minus(Vec3 const& a, Vec3 const& b) {
    return {a.x - b.x, a.y - b.y, a.z - b.z};
}

}  // namespace

char const* Name(Kind kind) {
    switch (kind) {
    case Kind::Rest: return "rest";
    case Kind::Player: return "player";
    case Kind::Person: return "person";
    case Kind::Around: return "around";
    }
    return "?";
}

double Scheduler::Uniform(double lo, double hi) {
    // xorshift32: deterministic per seed, so the tests (and a replay) see the same glances.
    rng_ ^= rng_ << 13;
    rng_ ^= rng_ >> 17;
    rng_ ^= rng_ << 5;
    return lo + (hi - lo) * (static_cast<double>(rng_) / 4294967296.0);
}

bool Scheduler::Reachable(Member const& m, Vec3 const& at, Settings const& settings) const {
    Vec3 const d = Minus(at, m.head);
    if (std::hypot(d.x, d.y) < 1e-3) return true;  // straight above or below: no turn needed
    double const off = std::remainder(std::atan2(d.y, d.x) - m.facing, 2.0 * kPi);
    return std::abs(off) <= settings.reachDeg * kPi / 180.0;
}

void Scheduler::Pick(State& s, Member const& m, Input const& in, Settings const& settings) {
    struct Option {
        Choice choice;
        double weight = 0.0;
    };
    std::vector<Option> options;
    double const repeat = 0.2;  // the same target twice in a row is unlikely, not impossible
    auto const same = [&](Kind kind, std::uint64_t target) { return s.choice.kind == kind && s.choice.target == target; };

    if (in.havePlayer && Length(Minus(in.playerEyes, m.head)) <= settings.rangeM && Reachable(m, in.playerEyes, settings)) {
        Choice c;
        c.kind = Kind::Player;
        c.at = in.playerEyes;
        options.push_back({c, settings.weightPlayer * (same(Kind::Player, 0) ? repeat : 1.0)});
    }
    std::vector<Candidate const*> people;
    for (Candidate const& p : in.people) {
        if (p.id == m.id || Length(Minus(p.head, m.head)) > settings.rangeM || !Reachable(m, p.head, settings)) continue;
        people.push_back(&p);
    }
    for (Candidate const* p : people) {
        Choice c;
        c.kind = Kind::Person;
        c.target = p->id;
        c.at = p->head;
        double w = settings.weightPerson / static_cast<double>(people.size());
        if (p->moving) w *= settings.movingBoost;
        if (same(Kind::Person, p->id)) w *= repeat;
        options.push_back({c, w});
    }
    {
        Choice c;
        c.kind = Kind::Around;
        double const yaw = m.facing + Uniform(-settings.aroundSpreadDeg, settings.aroundSpreadDeg) * kPi / 180.0;
        double const dist = Uniform(settings.aroundMinM, settings.aroundMaxM);
        c.at = {m.head.x + dist * std::cos(yaw), m.head.y + dist * std::sin(yaw),
                m.head.z + Uniform(-settings.aroundDropM, settings.aroundDropM * 0.25)};
        options.push_back({c, settings.weightAround});
    }
    options.push_back({Choice{}, settings.weightRest * (same(Kind::Rest, 0) ? repeat : 1.0)});

    double total = 0.0;
    for (Option const& o : options) total += o.weight;
    double roll = Uniform(0.0, total);
    Choice picked = options.back().choice;
    for (Option const& o : options) {
        if (roll < o.weight) {
            picked = o.choice;
            break;
        }
        roll -= o.weight;
    }
    s.choice = picked;
    s.untilS = in.nowS + (picked.kind == Kind::Player ? Uniform(settings.playerDwellMinS, settings.playerDwellMaxS)
                                                      : Uniform(settings.dwellMinS, settings.dwellMaxS));
    ++picks_;
}

void Scheduler::Update(Input const& in, Settings const& settings) {
    std::erase_if(states_, [&](State const& s) {
        return std::none_of(in.members.begin(), in.members.end(), [&](Member const& m) { return m.id == s.id; });
    });
    double const gazeLength = Length(in.playerGaze);
    for (Member const& m : in.members) {
        auto it = std::find_if(states_.begin(), states_.end(), [&](State const& s) { return s.id == m.id; });
        if (it == states_.end()) {
            states_.push_back(State{});
            it = states_.end() - 1;
            it->id = m.id;
        }
        State& s = *it;
        double const dt = s.lastS >= 0.0 ? std::max(0.0, in.nowS - s.lastS) : 0.0;
        s.lastS = in.nowS;
        if (!s.started) {
            // Each starts at its own moment: the squad never turns its heads together.
            s.started = true;
            s.choice = Choice{};
            s.untilS = in.nowS + Uniform(0.0, 1.5);
        }

        // The player's held gaze is returned.
        bool gazedAt = false;
        if (in.havePlayer && gazeLength > 1e-6) {
            Vec3 const to = Minus(m.head, in.playerEyes);
            double const dist = Length(to);
            if (dist > 1e-3 && dist <= settings.lookBackM) {
                double const cosine = (to.x * in.playerGaze.x + to.y * in.playerGaze.y + to.z * in.playerGaze.z) / (dist * gazeLength);
                gazedAt = cosine >= std::cos(settings.lookBackDeg * kPi / 180.0);
            }
        }
        s.heldS = gazedAt ? s.heldS + dt : 0.0;
        if (gazedAt && s.heldS >= settings.lookBackS && !s.choice.lookBack && in.nowS >= s.lookBackEndS + settings.lookBackAgainS &&
            Reachable(m, in.playerEyes, settings)) {
            s.choice = Choice{Kind::Player, 0, in.playerEyes, true};
            s.untilS = in.nowS + settings.lookBackHoldS;
            s.lookBackEndS = s.untilS;
            ++picks_;
        }

        // The glance follows its target, and ends early when the target is gone or out of reach.
        switch (s.choice.kind) {
        case Kind::Player:
            if (!in.havePlayer || !Reachable(m, in.playerEyes, settings)) s.untilS = in.nowS;
            else s.choice.at = in.playerEyes;
            break;
        case Kind::Person: {
            auto const p = std::find_if(in.people.begin(), in.people.end(), [&](Candidate const& c) { return c.id == s.choice.target; });
            if (p == in.people.end() || Length(Minus(p->head, m.head)) > settings.rangeM || !Reachable(m, p->head, settings)) {
                s.untilS = in.nowS;
            } else {
                s.choice.at = p->head;
            }
            break;
        }
        case Kind::Around:
            if (!Reachable(m, s.choice.at, settings)) s.untilS = in.nowS;
            break;
        case Kind::Rest:
            break;
        }
        if (in.nowS >= s.untilS) Pick(s, m, in, settings);
    }
}

Choice Scheduler::Of(std::uint64_t member) const {
    auto const it = std::find_if(states_.begin(), states_.end(), [&](State const& s) { return s.id == member; });
    return it != states_.end() ? it->choice : Choice{};
}

void Scheduler::Forget() {
    states_.clear();
}

}  // namespace mevr::vr::squad_gaze
