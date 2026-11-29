// SPDX-License-Identifier: MIT
// The scene predictor's geometry (research/98, the scene ledger): for each first-person scene described offline (from the game
// files' census, tools/scene-ledger.py), what the mod's own rules would make of it, by the mod's own functions (core/vr/
// ConversationWorld: cw::DecideOpening, cw::SquadFormation, cw::AuthoredFormation, cw::PlanFormation, cw::JoinCircle(Place),
// cw::LineOfSightBlocked, cw::SeeEachOther), and which of tools/scene_audit.py's rules that geometry would trip.
//
//   mevr-scene-predict <scenes.jsonl> <predictions.jsonl>
//
// One JSON object per line in, one per line out (the same `id`). In:
//   id          the scene's key ("LE2:procer_vixen_intro_d")
//   start       [x, y, z] where the player engages (the pawn's place; tools/scene-ledger.py's rule)
//   mark        [x, y, z] Shepard's mark at the opening (a stage's node), or null: no stage, he stays where he stands
//   sightToMark the census's guess of a clear line from where he engages to the mark (no door between, the same walking region)
//   owner       {id, at, yaw?} the conversation's owner (the one the player talks to), or null
//   people      [{id, at, yaw?, lines, squad, walks, speaker}] the conversation's other people where the opening has them (not
//               Shepard, not the owner); `lines` their lines on the graph, `walks` false for one that can't walk (seated)
//   graph       {entries: [{speaker, listener, replies}], replyEntries: [[entry, ...]]} the conversation's graph, and `entry` its
//               first start entry: each person's `speakerIndex` (-1 the owner) then counts its lines ahead (cw::LinesAhead, depth 40)
//   squad       how many squadmates the opening brings beside the player (cw::SquadFormation), 0 none
//   doors       [[x, y, z], ...] placed doors near the scene
//   startPlace  "scene" (the sequels' default, worldStartPlace: a walk-in's place is Shepard's mark) or "player"
// Out: `opening` (stay, walk in, cut), `markM`, `place` (the player's place once the opening is done: where the audit's eyes are),
// `shape`, `authored`, `spots` (everyone's place once the circle formed: id, at, walk, walkM), and `findings`: the audit rules the
// geometry trips (rule, who, detail): too-close, speaker-hidden, in-a-line, doorway, unreachable.
// The thresholds are tools/scene_audit.py's (TOO_CLOSE_M 0.5, LINE_NEAR_M 6, CLEAR_M 0.4) and the mod's (CircleSettings,
// OpeningLimits, worldMoveLeashM 4); the eyes are the player's place (the view offset is a few centimetres flat).
#include "core/Json.hpp"
#include "core/vr/ConversationWorld.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <format>
#include <fstream>
#include <iostream>
#include <optional>
#include <string>
#include <vector>

namespace cw = mevr::vr::conversation_world;
namespace json = mevr::json;

namespace {

constexpr double kTooCloseUnits = 50.0;    // scene_audit TOO_CLOSE_M
constexpr double kGroupUnits = 600.0;      // scene_audit LINE_NEAR_M: the group the line rules look at
constexpr double kClearUnits = 40.0;       // scene_audit CLEAR_M (CircleSettings::clearUnits)
constexpr double kDoorUnits = 100.0;       // a place this near a placed door stands in its doorway
constexpr double kLeashUnits = 400.0;      // worldMoveLeashM 4: the walking area round where he engages

std::optional<cw::Vec3> Point(json::Value const& v) {
    if (!v.IsArray() || v.Items().size() < 3) return std::nullopt;
    return cw::Vec3{v.Items()[0].AsNumber(), v.Items()[1].AsNumber(), v.Items()[2].AsNumber()};
}

json::Value Array(cw::Vec3 const& p) {
    json::Value a = json::Value::Array();
    a.Push(std::round(p.x));
    a.Push(std::round(p.y));
    a.Push(std::round(p.z));
    return a;
}

double Flat(cw::Vec3 const& a, cw::Vec3 const& b) {
    return std::hypot(a.x - b.x, a.y - b.y);
}

struct Person {
    int id = 0;
    cw::Vec3 at;
    std::optional<double> yaw;
    int lines = 0;
    bool squad = false;
    bool walks = true;
    bool speaker = false;
    bool owner = false;
    cw::Vec3 final;   // its place once the circle formed
    bool walked = false;
    double walkUnits = 0.0;
};

json::Value Finding(char const* rule, int who, std::string detail) {
    json::Value f = json::Value::Object();
    f["rule"] = rule;
    f["who"] = who;
    f["detail"] = std::move(detail);
    return f;
}

json::Value Predict(json::Value const& in) {
    json::Value out = json::Value::Object();
    out["id"] = in.String("id");
    std::optional<cw::Vec3> const start = Point(in.Get("start"));
    if (!start) {
        out["error"] = "no start";
        return out;
    }
    std::optional<cw::Vec3> const mark = Point(in.Get("mark"));
    bool const sceneRule = in.String("startPlace", "scene") == "scene";

    // The opening (the sequels' facts: where he engaged against the mark, and a line between them; ME1's add the floor and people).
    cw::OpeningFacts facts;
    facts.known = mark.has_value();
    facts.markUnits = mark ? Flat(*start, *mark) : 0.0;
    facts.riseUnits = mark ? mark->z - start->z : 0.0;
    facts.sightToMark = in.Bool("sightToMark", true);
    cw::Opening const opening = mark ? cw::DecideOpening(facts, cw::OpeningRule::Auto) : cw::Opening::Stay;
    cw::Vec3 const place = opening == cw::Opening::Cut || (opening == cw::Opening::WalkIn && sceneRule) ? *mark : *start;
    out["opening"] = cw::Name(opening);
    out["markM"] = std::round(facts.markUnits) / 100.0;
    out["place"] = Array(place);

    // Who speaks how much in what is ahead (cw::LinesAhead over the conversation's graph from its first start entry, the circle's
    // own count): by speaker index, -1 the owner. Without a graph each person's `lines` stands.
    std::vector<std::pair<int, int>> ahead;
    if (json::Value const& g = in.Get("graph"); g.IsObject()) {
        cw::DialogGraph graph;
        for (json::Value const& e : g.Get("entries").Items()) {
            cw::DialogGraph::Entry entry;
            entry.speaker = static_cast<int>(e.Number("speaker", -1));
            entry.listener = static_cast<int>(e.Number("listener", -1));
            for (json::Value const& r : e.Get("replies").Items()) entry.replies.push_back(static_cast<int>(r.AsNumber(-1)));
            graph.entries.push_back(std::move(entry));
        }
        for (json::Value const& r : g.Get("replyEntries").Items()) {
            std::vector<int> to;
            for (json::Value const& e : r.Items()) to.push_back(static_cast<int>(e.AsNumber(-1)));
            graph.replyEntries.push_back(std::move(to));
        }
        ahead = cw::LinesAhead(graph, static_cast<int>(in.Number("entry", 0)), 40);
    }
    auto const linesOf = [&](json::Value const& v, int fallback) {
        if (ahead.empty() || v.Get("speakerIndex").GetKind() != json::Value::Kind::Number) return fallback;
        int const index = static_cast<int>(v.Number("speakerIndex"));
        for (auto const& [i, n] : ahead) {
            if (i == index) return n;
        }
        return 0;
    };

    // Who stands where once the stage placed them.
    std::vector<Person> people;
    std::optional<Person> owner;
    if (json::Value const& o = in.Get("owner"); o.IsObject()) {
        if (auto const at = Point(o.Get("at"))) {
            Person p;
            p.id = static_cast<int>(o.Number("id", 0));
            p.at = *at;
            if (o.Get("yaw").GetKind() == json::Value::Kind::Number) p.yaw = o.Number("yaw");
            p.owner = true;
            p.speaker = true;
            p.lines = linesOf(o, static_cast<int>(o.Number("lines", 1)));
            p.final = p.at;
            owner = p;
        }
    }
    for (json::Value const& v : in.Get("people").Items()) {
        auto const at = Point(v.Get("at"));
        if (!at) continue;
        Person p;
        p.id = static_cast<int>(v.Number("id", 0));
        p.at = *at;
        if (v.Get("yaw").GetKind() == json::Value::Kind::Number) p.yaw = v.Number("yaw");
        p.lines = linesOf(v, static_cast<int>(v.Number("lines", 0)));
        p.squad = v.Bool("squad");
        p.walks = v.Bool("walks", true);
        p.speaker = v.Bool("speaker", p.lines > 0);
        p.final = p.at;
        people.push_back(p);
    }
    // The squad beside and a little behind the player, facing the one he talks to (worldSquadGather's defaults).
    int const squadCount = static_cast<int>(in.Number("squad", 0));
    if (squadCount > 0) {
        cw::Vec3 const look = owner ? owner->at : mark ? *mark : cw::Vec3{place.x + 100.0, place.y, place.z};
        std::vector<cw::FormationSpot> const spots = cw::SquadFormation(place, look, squadCount, 170.0, 50.0, 7u);
        for (int i = 0; i < static_cast<int>(spots.size()); ++i) {
            Person p;
            p.id = 900 + i;
            p.at = spots[static_cast<std::size_t>(i)].at;
            p.yaw = spots[static_cast<std::size_t>(i)].faceYawDeg;
            p.squad = true;
            p.final = p.at;
            people.push_back(p);
        }
    }

    // The scene's own arrangement (worldAuthored = keep): an audience or a rank keeps everyone where the scene put them.
    std::vector<cw::AuthoredPerson> authoredPeople;
    std::vector<int> authoredIndex;  // -1 the owner, else an index into people
    if (owner && owner->yaw) {
        authoredPeople.push_back({owner->at, *owner->yaw, false, true, true, false, true});
        authoredIndex.push_back(-1);
    }
    for (int i = 0; i < static_cast<int>(people.size()); ++i) {
        Person const& p = people[static_cast<std::size_t>(i)];
        if (!p.yaw) continue;
        authoredPeople.push_back({p.at, *p.yaw, p.squad, p.speaker, true, !p.walks, false});
        authoredIndex.push_back(i);
    }
    cw::AuthoredFormationResult const authored = cw::AuthoredFormation(authoredPeople, &place);
    out["authored"] = authored.authored ? json::Value(authored.kind) : json::Value();
    bool const keep = authored.authored && !authored.facingYou;

    // The conversational circle (ME1's clusters, the sequels' the same: game/SequelCircle.inc SequelClusters, FormSequelCircle).
    cw::CircleSettings const cs;  // the defaults are both modules' ([Cinematics] worldCircle*)
    std::string shape = "none";
    if (owner && !keep) {
        std::vector<cw::FormationPerson> members;
        for (Person const& p : people) {
            if (Flat(p.at, place) > cs.maxWalkUnits) continue;
            if (p.lines == 0 && !p.squad && Flat(p.at, place) > cs.silentNearUnits && Flat(p.at, owner->at) > cs.silentNearUnits) continue;
            members.push_back({p.id, p.at, p.lines == 0 ? cw::FormationRole::Silent : cw::FormationRole::Speaker, p.lines, p.walks});
        }
        int primary = -1;
        int most = 0;
        for (int i = 0; i < static_cast<int>(members.size()); ++i) {
            if (members[static_cast<std::size_t>(i)].lines > most) {
                most = members[static_cast<std::size_t>(i)].lines;
                primary = i;
            }
        }
        if (primary >= 0) members[static_cast<std::size_t>(primary)].role = cw::FormationRole::Primary;
        cw::ConversationCircle circle = cw::PlanFormation(place, owner->at, members, cs);
        shape = circle.shape.empty() ? cw::FormationName(circle.people) : circle.shape;
        cw::JoinCircle(circle, owner->id, owner->at, true, cs);
        for (Person& p : people) {
            if (std::none_of(members.begin(), members.end(), [&](cw::FormationPerson const& m) { return m.id == p.id; })) continue;
            if (!p.walks) continue;
            int const planned = cw::PlannedPlace(circle, p.id);
            cw::CircleSpot const spot = planned >= 0 ? cw::JoinCirclePlace(circle, p.id, p.at, planned, cs)
                                                     : cw::JoinCircle(circle, p.id, p.at, false, cs);
            if (spot.tooFar) continue;
            p.final = {spot.at.x, spot.at.y, p.at.z};
            p.walked = spot.walk;
            p.walkUnits = spot.walkUnits;
        }
    }
    out["shape"] = shape;
    json::Value spots = json::Value::Array();
    auto const addSpot = [&](Person const& p) {
        json::Value s = json::Value::Object();
        s["id"] = p.id;
        s["at"] = Array(p.final);
        s["walk"] = p.walked;
        s["walkM"] = std::round(p.walkUnits) / 100.0;
        if (p.owner) s["owner"] = true;
        if (p.squad) s["squad"] = true;
        spots.Push(std::move(s));
    };
    if (owner) addSpot(*owner);
    for (Person const& p : people) addSpot(p);
    out["spots"] = std::move(spots);

    // The audit's rules over that composition, seen from the player's place.
    json::Value findings = json::Value::Array();
    std::vector<Person const*> group;  // within the group's reach of the eyes
    if (owner && Flat(owner->final, place) <= kGroupUnits) group.push_back(&*owner);
    for (Person const& p : people) {
        if (Flat(p.final, place) <= kGroupUnits) group.push_back(&p);
    }
    for (Person const* p : group) {
        double const d = Flat(p->final, place);
        if (d < kTooCloseUnits) findings.Push(Finding("too-close", p->id, std::format("{:.2f} m from the eyes", d / 100.0)));
    }
    std::vector<cw::Vec3> points{place};
    for (Person const* p : group) points.push_back(p->final);
    for (int i = 0; i < static_cast<int>(group.size()); ++i) {
        if (!group[static_cast<std::size_t>(i)]->speaker) continue;
        int by = -1;
        if (cw::LineOfSightBlocked(points, 0, i + 1, kClearUnits, &by) && by > 0) {
            findings.Push(Finding("speaker-hidden", group[static_cast<std::size_t>(i)]->id,
                std::format("{} stands between it and the eyes", group[static_cast<std::size_t>(by - 1)]->id)));
            break;
        }
    }
    if (points.size() >= 3) {
        int viewer = -1, a = -1, b = -1;
        if (!cw::SeeEachOther(points, cw::FormationLineDeg(static_cast<int>(points.size()), cs), &viewer, &a, &b)) {
            int const who = a > 0 ? group[static_cast<std::size_t>(a - 1)]->id : b > 0 ? group[static_cast<std::size_t>(b - 1)]->id : 0;
            findings.Push(Finding("in-a-line", who, std::format("seen from place {}, places {} and {}", viewer, a, b)));
        }
    }
    std::vector<cw::Vec3> doors;
    for (json::Value const& d : in.Get("doors").Items()) {
        if (auto const at = Point(d)) doors.push_back(*at);
    }
    for (Person const* p : group) {
        if (!p->walked) continue;  // a place the circle chose, not the scene's
        for (cw::Vec3 const& d : doors) {
            if (Flat(d, p->final) < kDoorUnits && std::abs(d.z - p->final.z) < 300.0) {
                findings.Push(Finding("doorway", p->id, std::format("its circle place {:.2f} m from a placed door", Flat(d, p->final) / 100.0)));
                break;
            }
        }
    }
    if (mark && facts.markUnits > cw::OpeningLimits{}.stayUnits && (facts.markUnits > kLeashUnits || !facts.sightToMark)) {
        findings.Push(Finding("unreachable", 0, std::format("Shepard's mark {:.2f} m from where he engages{}", facts.markUnits / 100.0,
            facts.sightToMark ? "" : ", no clear way")));
    }
    out["findings"] = std::move(findings);
    return out;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc != 3) {
        std::fprintf(stderr, "usage: mevr-scene-predict <scenes.jsonl> <predictions.jsonl>\n");
        return 2;
    }
    std::ifstream in(argv[1], std::ios::binary);
    std::ofstream out(argv[2], std::ios::binary);
    if (!in || !out) {
        std::fprintf(stderr, "mevr-scene-predict: can't open %s or %s\n", argv[1], argv[2]);
        return 2;
    }
    std::string line;
    int scenes = 0, bad = 0;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) continue;
        std::string error;
        std::optional<json::Value> const v = json::Parse(line, &error);
        if (!v || !v->IsObject()) {
            ++bad;
            continue;
        }
        out << json::Write(Predict(*v), 0) << "\n";
        ++scenes;
    }
    std::printf("mevr-scene-predict: %d scenes, %d unreadable lines -> %s\n", scenes, bad, argv[2]);
    return bad > 0 ? 1 : 0;
}
