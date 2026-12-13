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
//   bystanders [{at, yaw}] optional nearby nonparticipants used only to recognize authored arrangements
//   people      [{id, at, yaw?, lines, squad, walks, speaker, fixed?, kept?}] the conversation's other people where the opening has them
//               (not Shepard, not the owner); `lines` their lines on the graph, `walks` false for one that can't walk (seated); `kept`
//               a squadmate who speaks and whom the stage puts on a node: the director's placement, kept (not in `squad`'s count)
//   graph       {entries: [{speaker, listener, replies}], replyEntries: [[entry, ...]]} the conversation's graph, and `entry` its
//               first start entry: each person's `speakerIndex` (-1 the owner) then counts its lines ahead (cw::LinesAhead, depth 40)
//   squad       how many squadmates the opening brings beside the player (cw::SquadFormation), 0 none
//   doors       [[x, y, z], ...] placed doors near the scene
//   startPlace  "scene" (the sequels' default, worldStartPlace: a walk-in's place is Shepard's mark) or "player"
//   playerYaw   optional: the facing the stage gives Shepard (the composition census); else he faces the one he talks to
//   playerAt    optional: where the stage composes Shepard (the composition census): the eyes of the look forecast on his mark
// A person's `stageYaw` true: its `yaw` is the stage's facing for it; else one on a stage node (`node`) faces Shepard's mark.
// Out: `opening` (stay, walk in, cut), `markM`, `place` (the player's place once the opening is done: where the audit's eyes are),
// `shape`, `authored`, `spots` (everyone's place once the circle formed: id, at, walk, walkM), and `findings`: the audit rules the
// geometry trips (rule, who, detail): too-close, speaker-hidden, in-a-line, doorway, unreachable, and by the scene-intent model
// (core/vr/SceneIntent: who can turn, whom a look is owed to, the neck's reach) face-off-you and speaker-behind, with `looks`: per
// speaker its mobility, whether a look at the player is owed and turns its body, and where its face ends up. `fixed` (owner or
// person): the scene keeps its facing (an ME3 stunt actor); the owner takes `walks` too.
// The thresholds are tools/scene_audit.py's (TOO_CLOSE_M 0.5, LINE_NEAR_M 6, CLEAR_M 0.4) and the mod's (CircleSettings,
// OpeningLimits, worldMoveLeashM 4); the eyes are the player's place (the view offset is a few centimetres flat).
#include "core/Json.hpp"
#include "Director.hpp"
#include "core/vr/ConversationWorld.hpp"
#include "core/vr/SceneIntent.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <format>
#include <fstream>
#include <iostream>
#include <optional>
#include <string>
#include <string_view>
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
    bool fixed = false;  // the scene keeps its facing (an ME3 stunt actor, an actor that is not a pawn): cw::Mobility::Fixed
    bool onNode = false; // the opening put it on one of the stage's nodes (`node`): the stage faces it, not the level
    bool stageYaw = false;  // `yaw` is the stage's own facing for it (the composition census, scene-ledger --intent)
    bool kept = false;  // a squadmate the conversation's start puts at its mark: the director's placement is kept (game/SequelCircle.inc
                        // PutBackSquad's directorPlaced): it turns, it is not walked into the circle
    cw::Vec3 final;   // its place once the circle formed
    bool walked = false;
    double walkUnits = 0.0;
    std::string restore;
    double delay = 0.0;
};

// Whether the circle may walk this person (cw::JoinsCircle over its mobility: seated `walks` false, `fixed` a stunt actor, `kept`
// a squadmate at the director's mark).
bool Moves(Person const& p) {
    return !p.kept && cw::JoinsCircle(cw::MobilityOf(std::nullopt, p.fixed, p.walks));
}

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
    // StepCircle uses the eyes projected to standing height. Opening and
    // PutBackSquad measure from the pawn, which can be behind or ahead.
    cw::Vec3 formationOrigin = place;
    if (auto const eyes = Point(in.Get("footEyes")); eyes && opening != cw::Opening::Cut) {
        formationOrigin.x += eyes->x - start->x;
        formationOrigin.y += eyes->y - start->y;
        out["viewer"] = Array(formationOrigin);
    }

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
            p.walks = o.Bool("walks", true);
            p.fixed = o.Bool("fixed");
            p.onNode = o.Get("node").GetKind() == json::Value::Kind::Number;
            p.stageYaw = o.Bool("stageYaw");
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
        p.fixed = v.Bool("fixed");
        p.kept = v.Bool("kept");
        // Optional on-foot observations. Mirror PutBackSquad's geometric gates before
        // building the group. The ordinary scene ledger has no foot snapshot.
        if (p.squad && v.Has("foot")) {
            auto const foot = Point(v.Get("foot"));
            p.restore = "unchanged";
            if (opening != cw::Opening::Cut && foot && !v.Bool("trackMoved") &&
                std::hypot(Flat(p.at, *foot), p.at.z - foot->z) >= 100.0 &&
                Flat(*foot, *start) <= 1000.0 && std::abs(foot->z - start->z) <= 200.0 && v.Bool("floor")) {
                if (v.Bool("inScene") && !v.Bool("party")) {
                    p.kept = true;
                    p.restore = "director";
                } else {
                    p.at = *foot;
                    p.restore = "foot";
                }
            }
        }
        p.onNode = v.Get("node").GetKind() == json::Value::Kind::Number;
        p.stageYaw = v.Bool("stageYaw");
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
    if (owner && owner->yaw) {
        authoredPeople.push_back({owner->at, *owner->yaw, false, true, true, false, true});
    }
    for (int i = 0; i < static_cast<int>(people.size()); ++i) {
        Person const& p = people[static_cast<std::size_t>(i)];
        if (!p.yaw) continue;
        authoredPeople.push_back({p.at, *p.yaw, p.squad, p.speaker, true, !p.walks, false});
    }
    // NearPawns can complete a deliberately staged audience. They must never
    // occupy circle slots, contribute dialogue lines or receive walk goals.
    if (in.Has("bystanders")) {
        auto const before = authoredPeople.size();
        for (auto const& v : in.Get("bystanders").Items()) {
            auto const at = Point(v.Get("at"));
            if (!at || v.Get("yaw").GetKind() != json::Value::Kind::Number) continue;
            authoredPeople.push_back({*at, v.Number("yaw"), false, false, false, false, false});
        }
        out["bystanders"] = static_cast<int>(authoredPeople.size() - before);
    }
    cw::AuthoredFormationResult const authored = cw::AuthoredFormation(authoredPeople, &formationOrigin);
    out["authored"] = authored.authored ? json::Value(authored.kind) : json::Value();
    bool const keep = authored.authored && !authored.facingYou;
    if (in.Has("bystanders")) out["holdFormation"] = keep;

    // The conversational circle (ME1's clusters, the sequels' the same: game/SequelCircle.inc SequelClusters, FormSequelCircle).
    cw::CircleSettings const cs;  // the defaults are both modules' ([Cinematics] worldCircle*)
    std::string shape = "none";
    if (owner && !keep) {
        std::vector<cw::FormationPerson> members;
        for (Person const& p : people) {
            if (Flat(p.at, formationOrigin) > cs.maxWalkUnits) continue;
            if (p.lines == 0 && !p.squad && Flat(p.at, formationOrigin) > cs.silentNearUnits && Flat(p.at, owner->at) > cs.silentNearUnits) continue;
            members.push_back({p.id, p.at, p.lines == 0 ? cw::FormationRole::Silent : cw::FormationRole::Speaker, p.lines, Moves(p)});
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
        cw::ConversationCircle circle = cw::PlanFormation(formationOrigin, owner->at, members, cs);
        shape = circle.shape.empty() ? cw::FormationName(circle.people) : circle.shape;
        cw::JoinCircle(circle, owner->id, owner->at, true, cs);
        int gathered = 0;
        for (auto const& p : people) {
            if (!p.restore.empty() && !p.kept) ++gathered;
        }
        auto const starts = cw::SquadFormation(formationOrigin, owner->at, gathered, 170.0, 50.0, 1u);
        std::size_t order = 0;
        for (Person& p : people) {
            if (!p.restore.empty() && !p.kept) p.delay = 1.0 + starts.at(order++).delaySeconds;
            if (std::none_of(members.begin(), members.end(), [&](cw::FormationPerson const& m) { return m.id == p.id; })) continue;
            if (!Moves(p)) continue;  // (cw::JoinsCircle)
            int const planned = cw::PlannedPlace(circle, p.id);
            cw::CircleSpot const spot = planned >= 0 ? cw::JoinCirclePlace(circle, p.id, p.at, planned, cs)
                                                     : cw::JoinCircle(circle, p.id, p.at, false, cs);
            if (spot.tooFar) continue;
            if (!p.restore.empty() && Flat(spot.at, p.at) < 100.0) continue;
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
        if (!p.restore.empty()) {
            s["restore"] = p.restore;
            s["from"] = Array(p.at);
            s["delayS"] = p.delay;
            s["lines"] = p.lines;
        }
        if (p.owner) s["owner"] = true;
        if (p.squad) s["squad"] = true;
        if (p.kept) s["kept"] = true;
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
    // The scene-intent model (core/vr/SceneIntent, research/117): each speaker's look at the player, from who can turn (seated:
    // `walks` false; `fixed`: the scene keeps its facing), whom the scene faces it to (AddressesAnother) and the neck's reach. The
    // player faces the one he talks to (he engaged it); on Shepard's mark the composition is the stage's (no re-face, cw::MayReface).
    // The eyes: where the stage composes Shepard (`playerAt`, the composition census: the frame its facings are in) when the
    // player stands on its mark, else his place.
    bool const onMark = mark && Flat(place, *mark) <= 100.0;
    std::optional<cw::Vec3> const staged = Point(in.Get("playerAt"));
    cw::Vec3 const eyes = onMark && staged ? *staged : place;
    cw::Vec3 const facing = owner ? owner->final : mark ? *mark : cw::Vec3{place.x + 100.0, place.y, place.z};
    double const playerYaw = in.Get("playerYaw").GetKind() == json::Value::Kind::Number ? in.Number("playerYaw")  // the stage's
                           : std::atan2(facing.y - place.y, facing.x - place.x) * 180.0 / 3.14159265358979323846;
    std::vector<cw::Vec3> playerAt{eyes};
    if (mark) playerAt.push_back(*mark);
    json::Value looks = json::Value::Array();
    for (Person const* p : group) {
        if (!p->speaker || p->squad || (!p->yaw && !p->walked && !(p->onNode && mark))) continue;
        std::vector<cw::Vec3> others;
        for (Person const* o : group) {
            if (o != p) others.push_back(o->final);
        }
        cw::IntentPerson ip;
        ip.at = p->final;
        // One the circle walked faces its middle (the player's side); one the opening put on a stage node faces Shepard's mark (the
        // stage's two-shot: the scan has the nodes' places, not their facings, and the level's yaw is where it stood before the stage
        // took it: 2026-12-04, every false alarm of the first forecast was an owner on its node with its level yaw ~178 degrees
        // off the mark); otherwise the facing the level gave it.
        cw::Vec3 const toward = p->walked ? place : p->onNode && mark && !p->stageYaw ? *mark : p->final;
        ip.sceneYawDeg = Flat(toward, p->final) > 1.0 ? std::atan2(toward.y - p->final.y, toward.x - p->final.x) * 180.0 / 3.14159265358979323846
                                                        : p->yaw.value_or(0.0);
        ip.mobility = cw::MobilityOf(std::nullopt, p->fixed, p->walks);
        cw::LookForecast const f = cw::ForecastLook(ip, eyes, playerAt, others, onMark);
        json::Value l = json::Value::Object();
        l["id"] = p->id;
        l["mobility"] = cw::Name(ip.mobility);
        l["owed"] = f.owed;
        if (f.addressesAnother) l["addressesAnother"] = true;
        l["turns"] = f.turns;
        l["faceOffDeg"] = std::round(f.faceOffDeg);
        looks.Push(std::move(l));
        if (f.faceOff) {
            findings.Push(Finding("face-off-you", p->id, std::format("{} {}, its face {:.0f} deg off the eyes{}", cw::Name(ip.mobility),
                f.turns ? "and turning" : "and not turning", f.faceOffDeg, onMark ? " (the player on Shepard's mark)" : "")));
        }
        if (f.owed && !p->owner && cw::SpeakerBehind(eyes, playerYaw, p->final)) {
            findings.Push(Finding("speaker-behind", p->id, "behind the player facing the one he talks to"));
        }
    }
    out["looks"] = std::move(looks);
    if (mark && facts.markUnits > cw::OpeningLimits{}.stayUnits && (facts.markUnits > kLeashUnits || !facts.sightToMark)) {
        findings.Push(Finding("unreachable", 0, std::format("Shepard's mark {:.2f} m from where he engages{}", facts.markUnits / 100.0,
            facts.sightToMark ? "" : ", no clear way")));
    }
    out["findings"] = std::move(findings);
    return out;
}

// Recorded beats are an offline probe. Use the same mobility, neck, turn and
// ring geometry as the adapters. Static geometry cannot certify a live path.
json::Value SpatialFacts(json::Value const& input) {
    auto out = json::Value::Object();
    out["known"] = false;
    auto const validPoint = [](json::Value const& v) {
        if (!v.IsArray() || v.Items().size() != 3) return false;
        for (auto const& n : v.Items())
            if (n.GetKind() != json::Value::Kind::Number || !std::isfinite(n.AsNumber())) return false;
        return true;
    };
    if (!validPoint(input.Get("eyes")) || !validPoint(input.Get("at")) || !input.Get("others").IsArray())
        return out;
    for (auto const& p : input.Get("others").Items())
        if (!validPoint(p)) return out;
    auto const eyes = Point(input.Get("eyes"));
    auto const at = Point(input.Get("at"));
    if (!eyes || !at || input.Get("yaw").GetKind() != json::Value::Kind::Number ||
        input.Get("headAbove").GetKind() != json::Value::Kind::Number ||
        input.Get("walks").GetKind() != json::Value::Kind::Bool) return out;
    auto const mobility = cw::MobilityOf(input.Number("headAbove"), input.Bool("fixed"), input.Bool("walks"));
    double const range = Flat(*eyes, *at);
    double const yaw = std::atan2(eyes->y - at->y, eyes->x - at->x) * 180.0 / 3.14159265358979323846;
    double const delta = std::remainder(yaw - input.Number("yaw"), 360.0);
    double const angle = std::abs(delta);
    auto const attention = cw::PlanAttention(mobility, false, input.Bool("elsewhere"), angle, range,
                                             !input.Bool("composed") && cw::InRefaceRange(range));
    cw::FaceLimits const limits;
    out["known"] = true;
    out["mobility"] = cw::Name(mobility);
    out["owed"] = attention.owed;
    out["turnAllowed"] = attention.canTurn && angle > limits.comfortDeg;
    out["turnDeg"] = std::copysign(angle - cw::SettledBodyOffDeg(angle, attention.canTurn), delta);
    out["headResidual"] = cw::ExpectedFaceOffDeg(angle, false);
    out["turnResidual"] = cw::ExpectedFaceOffDeg(angle, attention.canTurn);
    if (input.Get("playerYaw").GetKind() == json::Value::Kind::Number)
        out["behind"] = cw::SpeakerBehind(*eyes, input.Number("playerYaw"), *at);
    std::vector<cw::Vec3> others;
    for (auto const& v : input.Get("others").Items()) {
        if (auto p = Point(v)) others.push_back(*p);
    }
    std::vector<cw::Vec3> points{*eyes, *at};
    points.insert(points.end(), others.begin(), others.end());
    bool const blocked = cw::LineOfSightBlocked(points, 0, 1, kClearUnits);
    out["blocked"] = blocked;
    out["near"] = range < kTooCloseUnits;
    auto sites = json::Value::Array();
    if ((blocked || range < kTooCloseUnits) && cw::JoinsCircle(mobility) && !input.Bool("composed") &&
        !input.Bool("owner", true) && attention.owed) {
        cw::WaySettings const way;
        auto const candidates = cw::AsideCandidates(*eyes, *at, *at, {}, others, way);
        for (auto const& p : candidates) {
            points[1] = p;
            if (cw::LineOfSightBlocked(points, 0, 1, kClearUnits)) continue;
            // Do not clear this speaker by screening another person.
            bool hides = false;
            for (auto const& q : others) {
                if (cw::LineOfSightBlocked({*eyes, q, p}, 0, 1, kClearUnits)) {
                    hides = true;
                    break;
                }
            }
            if (!hides) sites.Push(Array(p));
        }
    }
    out["sites"] = std::move(sites);
    return out;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc == 2 && std::string_view(argv[1]) == "--director") return director::Run();
    if (argc == 2 && std::string_view(argv[1]) == "--spatial") {
        std::string line;
        while (std::getline(std::cin, line)) {
            std::string error;
            auto const input = json::Parse(line, &error);
            if (!input || !input->IsObject()) return 2;
            std::cout << json::Write(SpatialFacts(*input), 0) << '\n';
        }
        return std::cin.eof() ? 0 : 2;
    }
    // Batch input from scene-attention.py. The live decision and the independent Python judge must agree.
    if (argc == 2 && std::string_view(argv[1]) == "--attention") {
        double head, angle, distance;
        bool walks, spectator, elsewhere;
        while (std::cin >> head) {
            if (!(std::cin >> walks >> spectator >> elsewhere >> angle >> distance)) return 2;
            auto const mobility = cw::MobilityOf(head, false, walks);
            auto const p = cw::PlanAttention(mobility, spectator, elsewhere, angle, distance, true);
            cw::RoleState state;
            auto const a = cw::AttendToPlayer(state, spectator ? cw::Role::Bystander : cw::Role::Speaker, 1, angle, p, {});
            std::cout << p.owed << ' ' << a.look << ' ' << a.bodyMayTurn << '\n';
        }
        return std::cin.eof() ? 0 : 2;
    }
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
