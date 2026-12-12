// SPDX-License-Identifier: MIT
#pragma once

#include "core/Json.hpp"
#include "core/vr/CutRecovery.hpp"
#include "core/vr/SceneIntent.hpp"
#include "core/vr/StageOnce.hpp"

#include <cmath>
#include <iostream>
#include <map>
#include <numbers>
#include <stdexcept>
#include <vector>

namespace director {
namespace cw = mevr::vr::conversation_world;
using mevr::json::Value;

inline double Number(Value const& v) {
    if (v.GetKind() != Value::Kind::Number || !std::isfinite(v.AsNumber())) throw std::invalid_argument("expected number");
    return v.AsNumber();
}

inline bool Flag(Value const& v) {
    if (v.GetKind() != Value::Kind::Bool) throw std::invalid_argument("expected boolean");
    return v.AsBool();
}

inline Value Placement(Value const& row) {
    cw::OpeningFacts facts;
    facts.known = true;
    facts.markUnits = Number(row.Get("distanceCm"));
    facts.riseUnits = Number(row.Get("riseCm"));
    facts.floorAtMark = Flag(row.Get("floor"));
    facts.sightToMark = Flag(row.Get("sight"));
    facts.wayGuarded = Flag(row.Get("guarded"));
    double const people = Number(row.Get("people"));
    if (facts.markUnits < 0 || people < 0 || people > 24 || people != std::floor(people))
        throw std::invalid_argument("invalid placement");
    facts.peopleNearMark = static_cast<int>(people);
    auto const decision = cw::DecideOpening(facts, cw::OpeningRule::Auto);
    bool const stay = cw::KeepLocalCast(facts, Flag(row.Get("local")), Flag(row.Get("recentBlack")));
    Value result = Value::Object();
    result["current"] = cw::Name(decision);
    result["placement"] = cw::Name(stay ? cw::Opening::Stay : decision);
    return result;
}

struct Actor {
    std::uint64_t id{};
    double x{}, y{}, yaw{}, since{};
    bool free{};
    bool wanted{};
    bool squad{};
    cw::Vec3 home{}, requested{};
    std::string partner;
    cw::RoleState role;
    cw::AttentionState turn;
};

// Each input line is an isolated take. State survives ticks, never runs.
inline Value Replay(Value const& take) {
    if (take.Has("placement")) return Placement(take.Get("placement"));
    std::map<std::string, Actor> cast;
    std::vector<cw::Vec3> places;
    std::uint64_t next = 1;
    for (auto const& [name, item] : take.Get("cast").Members()) {
        Actor& a = cast[name];
        a.id = next++;
        a.x = Number(item.Get("x"));
        a.y = Number(item.Get("y"));
        a.yaw = Number(item.Get("yaw"));
        a.free = Flag(item.Get("free"));
        a.squad = item.Has("squad") && Flag(item.Get("squad"));
        a.home = a.requested = {a.x, a.y, 0};
        places.push_back(a.home);
    }
    if (!cast.contains("player") || take.Get("ticks").Items().empty()) throw std::invalid_argument("incomplete take");
    auto id = [&](std::string const& name) -> std::uint64_t { return cast.contains(name) ? cast.at(name).id : 0; };
    cw::AttentionLimits const limits{cw::kRoleComfortDeg, cw::kRoleSettleDeg, 1.0};
    Value frames = Value::Array();
    auto const space = cw::SpaceOf(places);
    double last = -1.0;
    for (auto const& tick : take.Get("ticks").Items()) {
        double const t = Number(tick.Get("t"));
        if (t <= last || t < 0) throw std::invalid_argument("unordered ticks");
        double const dt = last < 0 ? 0 : t-last;
        last = t;
        cast.at("player").x = Number(tick.Get("x"));
        cast.at("player").y = Number(tick.Get("y"));
        Value decisions = Value::Object();
        for (auto const& set : tick.Get("marks").Items()) {
            Actor& a = cast.at(set.String("actor"));
            cw::Vec3 const to{Number(set.Get("x")), Number(set.Get("y")), 0};
            if (take.Bool("stageOnce")) {
                cw::StageOnceLimits stage;
                stage.farMoves = !a.squad;
                auto const v = cw::JudgeRestage({a.home, a.requested, to, space, set.Bool("blocked")}, stage);
                decisions[set.String("actor")] = cw::Name(v.kind);
                a.requested = to;
                if (v.kind == cw::Restage::Real) a.home = to;
                if (cw::FacingForAnotherPlace(a.home, to, stage)) continue;
            } else {
                a.home = to;
            }
            a.x = a.home.x;
            a.y = a.home.y;
            if (set.Has("yaw")) a.yaw = Number(set.Get("yaw"));
            a.turn = {};
        }
        std::string const speaker = tick.String("speaker"), listener = tick.String("listener");
        Value frame = Value::Object();
        for (auto& [name, a] : cast) {
            if (name == "player") continue;
            auto const role = cw::RoleOf(a.id, id(speaker), id(listener));
            std::string const partner = name == speaker ? listener : speaker;
            bool const protectedPose = tick.Get("protected").Bool(name);
            bool const valid = !protectedPose && partner != name && cast.contains(partner);
            std::string const target = valid ? partner : "";
            if (a.partner != target) {
                a.since = t;
                a.partner = target;
                a.role = {};
                a.turn = {};
                a.wanted = false;
            }
            Value row = Value::Object();
            row["role"] = cw::Name(role);
            if (decisions.Has(name)) row["restage"] = decisions.Get(name);
            row["target"] = target;
            row["protected"] = protectedPose;
            cw::RoleAttention attend;
            std::optional<double> bearing;
            if (valid) {
                auto const& b = cast.at(target);
                double const distance = std::hypot(b.x-a.x, b.y-a.y);
                if (distance > 20.0) {
                    bearing = std::atan2(b.y-a.y, b.x-a.x) * 180.0 / std::numbers::pi;
                    double const off = std::remainder(*bearing-a.yaw, 360.0);
                    row["offDeg"] = off;
                    row["distanceCm"] = distance;
                    if (target == "player") {
                        auto const plan = cw::PlanAttention(a.free ? cw::Mobility::Standing : cw::Mobility::Fixed,
                            role == cw::Role::Bystander, false, off, distance, cw::InRefaceRange(distance));
                        attend = cw::AttendToPlayer(a.role, role, a.id, off, plan, {});
                    } else {
                        attend = cw::AttendAs(a.role, role, a.id, off, false);
                    }
                } else {
                    a.role = {};
                }
            }
            if (a.wanted != attend.look) a.since = t;
            a.wanted = attend.look;
            bool const look = attend.look && t-a.since >= attend.delayS;
            auto const turn = cw::StepAttention(a.turn, a.yaw, look && attend.bodyMayTurn ? bearing : std::nullopt, dt, limits);
            if (turn.turning) a.yaw += cw::TurnStepDeg(std::remainder(turn.goalYawDeg-a.yaw, 360.0), dt, 60.0);
            row["look"] = look;
            row["began"] = turn.began;
            row["yaw"] = a.yaw;
            row["x"] = a.x;
            row["y"] = a.y;
            frame[name] = std::move(row);
        }
        frames.Push(std::move(frame));
    }
    return frames;
}

inline int Run() {
    std::string line;
    try {
        while (std::getline(std::cin, line)) {
            auto const value = mevr::json::Parse(line);
            if (!value || !value->IsObject()) throw std::invalid_argument("expected a JSON object");
            std::cout << mevr::json::Write(Replay(*value), 0) << '\n';
        }
        return std::cin.eof() ? 0 : 2;
    } catch (std::exception const& error) {
        std::cerr << "director: " << error.what() << '\n';
        return 2;
    }
}
} // namespace director
