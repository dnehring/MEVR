// SPDX-License-Identifier: MIT
#include "core/vr/ConversationWorld.hpp"

#include <Windows.h>

#include <algorithm>
#include <span>
#include <cctype>
#include <cmath>
#include <cstring>
#include <format>
#include <mutex>
#include <string>

namespace mevr::vr::conversation_world {
namespace {

std::mutex gMutex;
State gLatest{};
bool gHave = false;
std::uint64_t gSequence = 0;

constexpr float kStageWidth = 1280.0f;
constexpr float kStageHeight = 720.0f;

// A band of the stage (stage pixels) as fractions of the frame. The conversation movie shows its whole 1280x720 stage across the
// frame's width, centred top to bottom (measured 2026-11-06 on a 2344x2392 HUD frame: the wheel's centre at frame y 1715, stage y
// 643 at 1.83 frame pixels per stage pixel, 537 px of frame above and below the stage).
interact::Rect StageBand(std::uint32_t width, std::uint32_t height, float left, float right, float top, float bottom) {
    if (width == 0 || height == 0) {
        return {};
    }
    float const w = static_cast<float>(width);
    float const h = static_cast<float>(height);
    float const scale = w / kStageWidth;                     // frame pixels per stage pixel
    float const stageTop = (h - kStageHeight * scale) * 0.5f;  // centred (negative for a frame wider than 16:9)
    auto const y = [&](float stageY) { return stageTop + stageY * scale; };
    float const y0 = std::clamp(y(top), 0.0f, h);
    float const y1 = std::clamp(y(bottom), 0.0f, h);
    interact::Rect rect;
    rect.x = std::clamp(left / kStageWidth, 0.0f, 1.0f);
    rect.width = std::clamp((right - left) / kStageWidth, 0.0f, 1.0f - rect.x);
    rect.y = y0 / h;
    rect.height = std::max(0.0f, (y1 - y0) / h);
    return rect;
}

} // namespace

void Publish(State const& state) {
    std::lock_guard lock(gMutex);
    gLatest = state;
    gLatest.size = sizeof(State);
    gLatest.sequence = ++gSequence;
    gLatest.timeMs = GetTickCount64();
    gHave = true;
}

bool StillFresh(std::uint64_t ageMs, std::uint64_t ticksSince, std::uint64_t freshMs, std::uint64_t stallMs) {
    return ageMs <= freshMs || (ageMs <= stallMs && ticksSince < 2);
}

std::optional<State> Latest(std::uint64_t maxAgeMs) {
    std::lock_guard lock(gMutex);
    if (!gHave || gLatest.active == 0 || GetTickCount64() - gLatest.timeMs > maxAgeMs) {
        return std::nullopt;
    }
    return gLatest;
}

bool Armed(std::uint64_t maxAgeMs) {
    std::lock_guard lock(gMutex);
    return gHave && gLatest.active == 0 && gLatest.holdPad[0] != 0 && GetTickCount64() - gLatest.timeMs <= maxAgeMs;
}

bool HandingOver(std::uint64_t maxAgeMs) {
    std::lock_guard lock(gMutex);
    return gHave && gLatest.active == 0 && gLatest.holdPad[1] != 0 && GetTickCount64() - gLatest.timeMs <= maxAgeMs;
}

bool Footage(std::uint64_t maxAgeMs) {
    std::lock_guard lock(gMutex);
    return gHave && gLatest.active == 0 && gLatest.holdPad[2] != 0 && GetTickCount64() - gLatest.timeMs <= maxAgeMs;
}

std::optional<std::uint32_t> FootCut(std::uint64_t maxAgeMs) {
    std::lock_guard lock(gMutex);
    if (!gHave || gLatest.active != 0 || gLatest.cut == 0 || GetTickCount64() - gLatest.timeMs > maxAgeMs) {
        return std::nullopt;
    }
    return gLatest.cut;
}

void Reset() {
    std::lock_guard lock(gMutex);
    gLatest = {};
    gHave = false;
}

Mode ParseMode(char const* text, Mode fallback) {
    if (text == nullptr) {
        return fallback;
    }
    std::string word;
    for (char const* p = text; *p != '\0'; ++p) {
        if (!std::isspace(static_cast<unsigned char>(*p))) {
            word.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(*p))));
        }
    }
    if (word == "world" || word == "2") {
        return Mode::World;
    }
    if (word == "screen" || word == "1") {
        return Mode::Screen;
    }
    if (word == "vr" || word == "0") {
        return Mode::Vr;
    }
    return fallback;
}

namespace {
double Wrap180(double deg) {
    while (deg > 180.0) deg -= 360.0;
    while (deg < -180.0) deg += 360.0;
    return deg;
}
double BearingDeg(Vec3 const& from, Vec3 const& to) {
    return std::atan2(to.y - from.y, to.x - from.x) * 180.0 / 3.14159265358979323846;
}
} // namespace

bool InView(Vec3 const& player, double facingYawDeg, Vec3 const& person, double halfAngleDeg, double minUnits, double maxUnits) {
    double const dx = person.x - player.x, dy = person.y - player.y;
    double const flat = std::hypot(dx, dy);
    if (flat < minUnits || flat > maxUnits) {
        return false;
    }
    return std::abs(Wrap180(BearingDeg(player, person) - facingYawDeg)) <= halfAngleDeg;
}

std::vector<ArcSeat> ArcSeats(Vec3 const& player, Vec3 const& owner, int count, double radiusUnits, double spacingDeg, double halfAngleDeg) {
    std::vector<ArcSeat> seats;
    if (count <= 0 || radiusUnits <= 0.0) {
        return seats;
    }
    double const centre = BearingDeg(player, owner);
    for (int i = 0; i < count; ++i) {
        // Right by one step, left by one, right by two... (the owner's own bearing is the centre).
        int const step = i / 2 + 1;
        double const side = (i % 2 == 0) ? -1.0 : 1.0;
        double const offset = std::min(step * spacingDeg, halfAngleDeg);
        double const bearing = (centre + side * offset) * 3.14159265358979323846 / 180.0;
        ArcSeat seat;
        seat.at = {player.x + std::cos(bearing) * radiusUnits, player.y + std::sin(bearing) * radiusUnits, player.z};
        seat.yawDeg = Wrap180(BearingDeg(seat.at, player));
        seats.push_back(seat);
    }
    return seats;
}

Vec3 GroupMiddle(Vec3 const& player, Vec3 const& owner, std::vector<ArcSeat> const& seats) {
    double x = player.x + owner.x;
    double y = player.y + owner.y;
    for (ArcSeat const& s : seats) {
        x += s.at.x;
        y += s.at.y;
    }
    double const n = 2.0 + static_cast<double>(seats.size());
    return {x / n, y / n, player.z};
}

void FaceToward(std::vector<ArcSeat>& seats, Vec3 const& middle) {
    for (ArcSeat& s : seats) {
        if (std::hypot(middle.x - s.at.x, middle.y - s.at.y) > 1.0) {
            s.yawDeg = Wrap180(BearingDeg(s.at, middle));
        }
    }
}

std::vector<ArcSeat> SquadSeats(Vec3 const& player, double facingYawDeg, Vec3 const& lookAt, int count, double lateralUnits,
    double backUnits) {
    std::vector<ArcSeat> seats;
    if (count <= 0) {
        return seats;
    }
    double const kDeg = 3.14159265358979323846 / 180.0;
    double const f = facingYawDeg * kDeg;
    for (int i = 0; i < count; ++i) {
        double const side = (i % 2 == 0) ? -1.0 : 1.0;
        double const ring = static_cast<double>(i / 2 + 1);
        double const s = f + side * 90.0 * kDeg;
        ArcSeat seat;
        seat.at = {player.x + std::cos(s) * lateralUnits * ring - std::cos(f) * backUnits,
                   player.y + std::sin(s) * lateralUnits * ring - std::sin(f) * backUnits, player.z};
        seat.yawDeg = Wrap180(BearingDeg(seat.at, lookAt));
        seats.push_back(seat);
    }
    return seats;
}

bool IsRideStep(double stepUnits, double previousStepUnits, double jumpUnits, double maxRideUnits) {
    return stepUnits > jumpUnits && stepUnits <= maxRideUnits && previousStepUnits > 0.01 && previousStepUnits <= maxRideUnits;
}

Provisional StepProvisional(bool trackMoved, bool cameraOfItsOwn, double sinceSwitchS, double graceS, double maxS) {
    if (trackMoved) {
        return Provisional::Moment;
    }
    if (sinceSwitchS <= graceS) {
        return Provisional::Wait;
    }
    return cameraOfItsOwn || sinceSwitchS > maxS ? Provisional::NotOne : Provisional::Wait;
}

bool WatchCutscene(bool watchOn, bool shepardHidden, bool actedOn) {
    return watchOn && !shepardHidden && !actedOn;
}

std::vector<TalkPair> CountPairs(std::vector<LineEnds> const& lines) {
    std::vector<TalkPair> pairs;
    for (LineEnds const& line : lines) {
        if (line.speaker == line.listener || line.speaker < -2 || line.listener < -2) {
            continue;  // to oneself, or an end the conversation leaves open (a reply's -3: whoever spoke before)
        }
        int const a = std::min(line.speaker, line.listener);
        int const b = std::max(line.speaker, line.listener);
        auto it = std::find_if(pairs.begin(), pairs.end(), [&](TalkPair const& p) { return p.a == a && p.b == b; });
        if (it == pairs.end()) {
            pairs.push_back({a, b, 1});
        } else {
            ++it->lines;
        }
    }
    std::stable_sort(pairs.begin(), pairs.end(), [](TalkPair const& l, TalkPair const& r) { return l.lines > r.lines; });
    return pairs;
}

namespace {
// Where member m stands and faces under `seatOf` (a seated member at its seat; one without a seat where it is).
GroupMember MemberAt(std::vector<GroupMember> const& members, std::vector<int> const& seated, std::vector<ArcSeat> const& seats,
    std::vector<int> const& seatOf, int m) {
    GroupMember g = members[static_cast<std::size_t>(m)];
    for (std::size_t k = 0; k < seated.size(); ++k) {
        if (seated[k] == m && k < seatOf.size() && seatOf[k] >= 0 && static_cast<std::size_t>(seatOf[k]) < seats.size()) {
            g.at = seats[static_cast<std::size_t>(seatOf[k])].at;
            g.yawDeg = seats[static_cast<std::size_t>(seatOf[k])].yawDeg;
        }
    }
    return g;
}
// One person's turn toward another: its angle off the facing, four times over past the reach.
double LookCost(GroupMember const& from, Vec3 const& to, double reachDeg) {
    if (!from.looks || std::hypot(to.x - from.at.x, to.y - from.at.y) < 1.0) {
        return 0.0;
    }
    double const off = std::abs(Wrap180(BearingDeg(from.at, to) - from.yawDeg));
    return off + 3.0 * std::max(0.0, off - reachDeg);
}
} // namespace

double PairLookCost(std::vector<GroupMember> const& members, std::vector<int> const& seated, std::vector<ArcSeat> const& seats,
    std::vector<int> const& seatOf, std::vector<TalkPair> const& pairs, double reachDeg) {
    double cost = 0.0;
    int const n = static_cast<int>(members.size());
    for (TalkPair const& p : pairs) {
        if (p.a < 0 || p.b < 0 || p.a >= n || p.b >= n || p.a == p.b || p.lines <= 0) {
            continue;
        }
        GroupMember const a = MemberAt(members, seated, seats, seatOf, p.a);
        GroupMember const b = MemberAt(members, seated, seats, seatOf, p.b);
        cost += p.lines * (LookCost(a, b.at, reachDeg) + LookCost(b, a.at, reachDeg));
    }
    return cost;
}

std::vector<int> SeatsForPairs(std::vector<GroupMember> const& members, std::vector<int> const& seated,
    std::vector<ArcSeat> const& seats, std::vector<TalkPair> const& pairs, double reachDeg) {
    std::vector<int> seatOf(seated.size(), -1);
    for (std::size_t k = 0; k < seated.size() && k < seats.size(); ++k) {
        seatOf[k] = static_cast<int>(k);
    }
    if (seated.size() < 2 || seats.size() < seated.size() || seats.size() > 7) {
        return seatOf;  // nothing to choose, or too many to try every order
    }
    // Every assignment of the first seats.size() seats, in lexicographic order from the seat order itself: a strictly lower
    // cost replaces the best, so a tie keeps the earlier (the seat order first).
    std::vector<int> order(seats.size());
    for (std::size_t i = 0; i < order.size(); ++i) {
        order[i] = static_cast<int>(i);
    }
    std::vector<int> best = seatOf;
    double bestCost = PairLookCost(members, seated, seats, best, pairs, reachDeg);
    std::vector<int> trial(seated.size());
    do {
        std::copy_n(order.begin(), seated.size(), trial.begin());
        double const cost = PairLookCost(members, seated, seats, trial, pairs, reachDeg);
        if (cost < bestCost - 1e-9) {
            bestCost = cost;
            best = trial;
        }
    } while (std::next_permutation(order.begin(), order.end()));
    return best;
}

namespace {

bool SameText(std::string_view a, std::string_view b) {
    return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) {
        return std::tolower(static_cast<unsigned char>(x)) == std::tolower(static_cast<unsigned char>(y));
    });
}

bool HasText(std::string_view text, std::string_view part) {
    if (part.empty() || part.size() > text.size()) {
        return part.empty();
    }
    for (std::size_t i = 0; i + part.size() <= text.size(); ++i) {
        if (SameText(text.substr(i, part.size()), part)) {
            return true;
        }
    }
    return false;
}

}  // namespace

namespace {

// Whether a move track instance's path is in that matinee of that level (its name whole: SeqAct_Interp_0, not SeqAct_Interp_01).
bool InMatinee(std::string_view trackPath, std::string_view matineeLevel, std::string_view matineeName) {
    std::string const level = std::string(matineeLevel) + ".TheWorld.PersistentLevel.";
    std::string const matinee = "." + std::string(matineeName);
    for (std::size_t i = 0; i + matinee.size() <= trackPath.size(); ++i) {
        if (SameText(trackPath.substr(i, matinee.size()), matinee)) {
            std::size_t const at = i + matinee.size();
            if ((at == trackPath.size() || trackPath[at] == '.') && HasText(trackPath, level)) {
                return true;
            }
        }
    }
    return false;
}

}  // namespace

ShownEarly const* ShownEarlyFor(std::string_view trackPath) {
    // The walk with Anderson to the Council (save 80): its matinee is the captain level's SarenCouncil.SeqAct_Interp_0; the hearing
    // stands in BIOA_STA70_02council_DSG, shown by the chamber's streaming volume (streamvol_council) under the walk's black screen,
    // its people unhidden there by its own SarenCouncil sequence. Measured 2026-11-13 (research/69 "The council during the walk").
    static constexpr ShownEarly kTable[] = {
        {"BIOA_STA70_02captain_DSG", "SarenCouncil.SeqAct_Interp_0", "BIOA_STA70_02council_DSG",
         {"sta90_ambassador", "sta90_asari_councilor", "sta90_salarian_councilor", "sta90_turian_councilor"}},
    };
    for (ShownEarly const& e : kTable) {
        if (InMatinee(trackPath, e.matineeLevel, e.matinee)) {
            return &e;
        }
    }
    return nullptr;
}

bool IsCuratedWalk(std::string_view what, std::string_view extra) {
    // The walk with Anderson to the Council (the owner, 2026-11-16: "the only exceptions are going to be on curated experiences
    // like the council meeting where we need to do walking"): its script moves Shepard under its black screen on the way, and
    // the player walks on to him (research/69 "The council during the walk", "The hearing that ended at once").
    struct Matinee {
        std::string_view level;
        std::string_view name;
    };
    static constexpr Matinee kMatinees[] = {
        {"BIOA_STA70_02captain_DSG", "SarenCouncil.SeqAct_Interp_0"},
    };
    if (what.empty()) {
        return false;
    }
    for (Matinee const& m : kMatinees) {
        if (InMatinee(what, m.level, m.name)) {
            return true;
        }
    }
    std::string const key = ConversationKey(what);
    while (!extra.empty()) {
        std::size_t const comma = extra.find(',');
        std::string_view item = extra.substr(0, comma);
        extra = comma == std::string_view::npos ? std::string_view{} : extra.substr(comma + 1);
        while (!item.empty() && (item.front() == ' ' || item.front() == '\t')) {
            item.remove_prefix(1);
        }
        while (!item.empty() && (item.back() == ' ' || item.back() == '\t')) {
            item.remove_suffix(1);
        }
        if (!item.empty() && (HasText(what, item) || SameText(key, item))) {
            return true;
        }
    }
    return false;
}

bool ShownEarlyTag(ShownEarly const& entry, std::string_view tag) {
    return !tag.empty() && std::any_of(entry.tags.begin(), entry.tags.end(), [&](std::string_view t) { return !t.empty() && SameText(t, tag); });
}

bool IsStagedScene(std::string_view name, std::string_view extra) {
    // The owner, 2026-11-11: "Staged scenes are like the council or the virmire speech." Kirrahe's camp on Virmire (his arrival
    // relocates everyone onto the stage by the tents, his speech stands his men before him: research/69 items 20, 27); the
    // Council's hearing, the Spectre induction and the grounding of the Normandy; the ending's Council and choice (on the 3D
    // screen as set pieces unless worldSetPieces = world). Candidates for more: research/69 "The staged scenes".
    static constexpr std::string_view kStaged[] = {
        "jug20_sal_captainkirrahe", "sta90_council_saren", "sta90_council_spectre_induction", "sta90_grounded",
        "end90_council_alive", "end90_council_dead", "end90_choice",
    };
    std::string const key = ConversationKey(name);
    if (std::find(std::begin(kStaged), std::end(kStaged), key) != std::end(kStaged)) {
        return true;
    }
    while (!extra.empty()) {
        std::size_t const comma = extra.find(',');
        std::string_view item = extra.substr(0, comma);
        extra = comma == std::string_view::npos ? std::string_view{} : extra.substr(comma + 1);
        while (!item.empty() && (item.front() == ' ' || item.front() == '\t')) {
            item.remove_prefix(1);
        }
        while (!item.empty() && (item.back() == ' ' || item.back() == '\t')) {
            item.remove_suffix(1);
        }
        if (!item.empty() && ConversationKey(item) == key) {
            return true;
        }
    }
    return false;
}

namespace {
constexpr double kPi = 3.14159265358979323846;
Vec3 OnCircle(ConversationCircle const& c, double deg, double z) {
    double const r = deg * kPi / 180.0;
    return {c.centre.x + c.radius * std::cos(r), c.centre.y + c.radius * std::sin(r), z};
}
} // namespace

double CircleRadius(int people, CircleSettings const& s) {
    double const n = static_cast<double>(std::max(2, people));
    return std::clamp(n * s.gapUnits / (2.0 * kPi), s.minRadiusUnits, std::max(s.minRadiusUnits, s.maxRadiusUnits));
}

ConversationCircle MakeCircle(Vec3 const& player, Vec3 const& anchor, int people, CircleSettings const& s) {
    ConversationCircle c;
    c.made = true;
    c.player = player;
    c.people = std::max(2, people);
    c.radius = CircleRadius(people, s);
    double dx = anchor.x - player.x;
    double dy = anchor.y - player.y;
    double const len = std::hypot(dx, dy);
    if (len < 1e-6) {
        dx = 1.0;
        dy = 0.0;
    } else {
        dx /= len;
        dy /= len;
    }
    c.centre = {player.x + dx * c.radius, player.y + dy * c.radius, player.z};
    c.playerDeg = BearingDeg(c.centre, player);
    return c;
}

double FormationLineDeg(int people, CircleSettings const& s) {
    return std::max(1.0, std::min(s.lineDeg, 0.8 * 180.0 / std::max(3, people)));
}

bool SeeEachOther(std::vector<Vec3> const& at, double lineDeg, int* viewer, int* a, int* b) {
    int const n = static_cast<int>(at.size());
    for (int v = 0; v < n; ++v) {
        for (int i = 0; i < n; ++i) {
            if (i == v || std::hypot(at[i].x - at[v].x, at[i].y - at[v].y) < 1.0) {
                continue;
            }
            for (int j = i + 1; j < n; ++j) {
                if (j == v || std::hypot(at[j].x - at[v].x, at[j].y - at[v].y) < 1.0) {
                    continue;
                }
                if (std::abs(Wrap180(BearingDeg(at[v], at[i]) - BearingDeg(at[v], at[j]))) < lineDeg) {
                    if (viewer != nullptr) *viewer = v;
                    if (a != nullptr) *a = i;
                    if (b != nullptr) *b = j;
                    return false;
                }
            }
        }
    }
    return true;
}

std::string FormationName(int people) {
    return people <= 2 ? std::string("a pair") : people == 3 ? std::string("a triangle") : people == 4 ? std::string("a square")
        : "a ring of " + std::to_string(people);
}

Vec3 FormationPlace(ConversationCircle const& c, double angleDeg, double z) {
    return OnCircle(c, angleDeg, z);
}

ConversationCircle MakeFormation(Vec3 const& player, Vec3 const& ownerAt, std::vector<Vec3> const& others, int people,
    CircleSettings const& s) {
    double const dx = ownerAt.x - player.x, dy = ownerAt.y - player.y;
    double const chord = std::hypot(dx, dy);
    if (chord < 10.0) {
        return MakeCircle(player, ownerAt, people, s);
    }
    ConversationCircle c;
    c.made = true;
    c.formation = true;
    c.player = player;
    c.people = std::max(2, people);
    c.radius = std::max(CircleRadius(c.people, s), 0.5 * chord);
    // Which side of the line from the player to the owner the others stand on (left: +1).
    double const ux = dx / chord, uy = dy / chord;
    int left = 0, right = 0;
    for (Vec3 const& o : others) {
        double const cross = ux * (o.y - player.y) - uy * (o.x - player.x);
        if (cross > 1.0) {
            ++left;
        } else if (cross < -1.0) {
            ++right;
        }
    }
    double const side = right > left ? -1.0 : 1.0;
    double const h = std::sqrt(std::max(0.0, c.radius * c.radius - 0.25 * chord * chord));
    // Left of the line (ux, uy) is (-uy, ux).
    c.centre = {player.x + 0.5 * dx - side * uy * h, player.y + 0.5 * dy + side * ux * h, player.z};
    c.playerDeg = BearingDeg(c.centre, player);
    c.ownerDeg = BearingDeg(c.centre, ownerAt);
    int const k = c.people - 2;
    if (k <= 0) {
        return c;
    }
    // The two arcs from the player to the owner, counterclockwise and clockwise: each on one side of the line between them.
    double ccw = std::fmod(c.ownerDeg - c.playerDeg + 720.0, 360.0);
    if (ccw < 1e-6) {
        ccw = 360.0;
    }
    double const cw = 360.0 - ccw;
    Vec3 const mid = OnCircle(c, c.playerDeg + 0.5 * ccw, player.z);
    bool const ccwLeft = ux * (mid.y - player.y) - uy * (mid.x - player.x) >= 0.0;
    int const wantOnCcw = ccwLeft ? left : right;
    int const wantOnCw = ccwLeft ? right : left;
    double const share = wantOnCcw + wantOnCw > 0 ? static_cast<double>(wantOnCcw) / (wantOnCcw + wantOnCw) : 0.5;
    // As evenly as the arcs allow (the largest smallest gap); a tie goes to the split nearer where people stand.
    int best = 0;
    double bestGap = -1.0;
    double bestMiss = 1e9;
    for (int onCcw = 0; onCcw <= k; ++onCcw) {
        double const gap = std::min(ccw / (onCcw + 1), cw / (k - onCcw + 1));
        double const miss = std::abs(onCcw - share * k);
        if (gap > bestGap + 1e-6 || (std::abs(gap - bestGap) <= 1e-6 && miss < bestMiss)) {
            best = onCcw;
            bestGap = gap;
            bestMiss = miss;
        }
    }
    for (int j = 1; j <= best; ++j) {
        c.places.push_back(Wrap180(c.playerDeg + ccw * j / (best + 1)));
    }
    for (int j = 1; j <= k - best; ++j) {
        c.places.push_back(Wrap180(c.playerDeg - cw * j / (k - best + 1)));
    }
    return c;
}

namespace {
bool PlaceTaken(ConversationCircle const& c, int place) {
    return std::any_of(c.members.begin(), c.members.end(), [&](ConversationCircle::Member const& m) { return m.place == place; });
}

// The formation's free place nearest `bearing` (an index into places), or -1. A cluster's speakers' places first (one not in
// the plan is someone speaking), then its second ring.
int NearestFreePlace(ConversationCircle const& c, double bearing) {
    int const inner = c.innerPlaces >= 0 ? std::min(c.innerPlaces, static_cast<int>(c.places.size())) : static_cast<int>(c.places.size());
    for (int pass = 0; pass < 2; ++pass) {
        int best = -1;
        double bestOff = 1e9;
        int const from = pass == 0 ? 0 : inner;
        int const to = pass == 0 ? inner : static_cast<int>(c.places.size());
        for (int i = from; i < to; ++i) {
            double const off = std::abs(Wrap180(c.places[static_cast<std::size_t>(i)] - bearing));
            if (!PlaceTaken(c, i) && off < bestOff) {
                bestOff = off;
                best = i;
            }
        }
        if (best >= 0) {
            return best;
        }
    }
    return -1;
}

// Whether the one at the end of `pts` hides someone from someone, or is hidden (a cluster's rule; the plain formation's only
// asks for lines).
bool HidesOrHidden(std::vector<Vec3> const& pts, double clearUnits) {
    int const n = static_cast<int>(pts.size());
    int const last = n - 1;
    for (int v = 0; v < n; ++v) {
        for (int t = 0; t < n; ++t) {
            int by = -1;
            if (v != t && LineOfSightBlocked(pts, v, t, clearUnits, &by) && (by == last || t == last)) {
                return true;
            }
        }
    }
    return false;
}

CircleSpot JoinFormation(ConversationCircle& c, int id, Vec3 const& from, bool first, CircleSettings const& s, int chosen = -1) {
    CircleSpot spot;
    double const bearing = BearingDeg(c.centre, from);
    double const fromPlayer = std::hypot(from.x - c.player.x, from.y - c.player.y);
    double const lineDeg = FormationLineDeg(c.people, s);
    if (first && (s.ownerAlwaysStays || fromPlayer <= s.ownerNearUnits)) {
        // The one the player talks to: the ring goes through it.
        spot.at = from;
        spot.angleDeg = bearing;
        spot.faceYawDeg = BearingDeg(from, c.player);
        c.members.push_back({id, bearing, from, -1});
        return spot;
    }
    if (chosen < 0) {
        chosen = PlannedPlace(c, id);  // a cluster's plan (PlanFormation)
    }
    int const place = chosen >= 0 && chosen < static_cast<int>(c.places.size()) && !PlaceTaken(c, chosen) ? chosen
                                                                                                      : NearestFreePlace(c, bearing);
    if (place < 0) {
        // More people than the formation was made for: where it stands if that forms no line, else it stays out of it.
        std::vector<Vec3> at{c.player};
        for (ConversationCircle::Member const& m : c.members) {
            at.push_back(m.at);
        }
        at.push_back(from);
        spot.at = from;
        if (fromPlayer <= s.inRangeUnits && SeeEachOther(at, lineDeg)) {
            spot.angleDeg = bearing;
            spot.faceYawDeg = BearingDeg(from, c.centre);
            c.members.push_back({id, bearing, from, -1});
        } else {
            spot.tooFar = true;  // no place for it: it takes part where it is, off the formation
        }
        return spot;
    }
    double const placeDeg = c.places[static_cast<std::size_t>(place)];
    Vec3 const at = PlacePoint(c, place, from.z);
    double const walk = std::hypot(at.x - from.x, at.y - from.y);
    if (fromPlayer <= s.inRangeUnits || walk < s.arriveUnits) {
        // Within talking range (or at its place already): it stays where it stands if everyone then sees everyone, the places
        // still free counted as the people they will hold.
        std::vector<Vec3> pts{c.player};
        for (ConversationCircle::Member const& m : c.members) {
            pts.push_back(m.at);
        }
        for (int i = 0; i < static_cast<int>(c.places.size()); ++i) {
            if (i != place && !PlaceTaken(c, i)) {
                pts.push_back(PlacePoint(c, i, from.z));
            }
        }
        pts.push_back(from);
        bool const cluster = c.innerPlaces >= 0;
        // (A cluster's: nobody stays right behind the player either, the squad-behind of Zabaleta's, 2026-11-22.)
        bool const behind = cluster && fromPlayer > 30.0 &&
                            std::abs(Wrap180(BearingDeg(c.player, from) - BearingDeg(c.player, c.centre))) > 150.0;
        if (walk < s.arriveUnits || (SeeEachOther(pts, lineDeg) && !(cluster && (behind || HidesOrHidden(pts, s.clearUnits))))) {
            spot.at = from;
            spot.angleDeg = bearing;
            spot.faceYawDeg = BearingDeg(from, c.centre);
            c.members.push_back({id, bearing, from, place});
            return spot;
        }
    }
    if (walk > s.maxWalkUnits) {
        spot.tooFar = true;
        spot.at = from;
        spot.walkUnits = walk;
        return spot;
    }
    spot.at = at;
    spot.angleDeg = placeDeg;
    spot.faceYawDeg = BearingDeg(at, c.centre);
    spot.walkUnits = walk;
    spot.walk = true;
    c.members.push_back({id, placeDeg, at, place});
    return spot;
}
} // namespace

std::vector<int> FreePlaces(ConversationCircle const& circle) {
    std::vector<int> free;
    for (int i = 0; i < static_cast<int>(circle.places.size()); ++i) {
        if (!PlaceTaken(circle, i)) {
            free.push_back(i);
        }
    }
    return free;
}

CircleSpot JoinCirclePlace(ConversationCircle& circle, int id, Vec3 const& from, int place, CircleSettings const& s) {
    for (ConversationCircle::Member const& m : circle.members) {
        if (m.id == id) {
            CircleSpot spot;
            spot.already = true;
            spot.angleDeg = m.angleDeg;
            spot.at = from;
            spot.faceYawDeg = BearingDeg(from, circle.centre);
            return spot;
        }
    }
    if (!circle.formation) {
        return JoinCircle(circle, id, from, false, s);
    }
    return JoinFormation(circle, id, from, false, s, place);
}

// ---- Clusters round the speakers (research/69 item 48) -------------------------------------------------------------------------
char const* Name(FormationRole role) {
    switch (role) {
        case FormationRole::Primary: return "primary";
        case FormationRole::Speaker: return "speaker";
        case FormationRole::Silent: return "silent";
    }
    return "?";
}

namespace {
double Flat(Vec3 const& a, Vec3 const& b) {
    return std::hypot(a.x - b.x, a.y - b.y);
}

// How far q stands from the segment a-b (flat), and where along it (0 at a, 1 at b).
double FromSegment(Vec3 const& a, Vec3 const& b, Vec3 const& q, double& t) {
    double const dx = b.x - a.x, dy = b.y - a.y;
    double const len2 = dx * dx + dy * dy;
    t = len2 > 1e-9 ? ((q.x - a.x) * dx + (q.y - a.y) * dy) / len2 : 0.0;
    double const c = std::clamp(t, 0.0, 1.0);
    return std::hypot(q.x - (a.x + c * dx), q.y - (a.y + c * dy));
}

// Whether the walks a1->a2 and b1->b2 cross (flat; a shared end is no crossing).
bool WalksCross(Vec3 const& a1, Vec3 const& a2, Vec3 const& b1, Vec3 const& b2) {
    auto const side = [](Vec3 const& p, Vec3 const& q, Vec3 const& r) {
        return (q.x - p.x) * (r.y - p.y) - (q.y - p.y) * (r.x - p.x);
    };
    double const d1 = side(a1, a2, b1), d2 = side(a1, a2, b2), d3 = side(b1, b2, a1), d4 = side(b1, b2, a2);
    return ((d1 > 0.0 && d2 < 0.0) || (d1 < 0.0 && d2 > 0.0)) && ((d3 > 0.0 && d4 < 0.0) || (d3 < 0.0 && d4 > 0.0));
}

std::string ShapeName(int ring, int left, int right) {
    if (ring <= 2) return "a pair, face to face";
    if (ring == 3) return "a triangle";
    if (ring == 4) return left == right ? "a square" : "a kite";
    if (ring == 6 && left == right) return "two rows of 3 and 3";
    if (ring == 5) return "an oval of 5 (rows of 3 and 2)";
    return "an oval of " + std::to_string(ring);
}
} // namespace

Vec3 PlacePoint(ConversationCircle const& c, int place, double z) {
    if (place >= 0 && place < static_cast<int>(c.spots.size())) {
        return {c.spots[static_cast<std::size_t>(place)].x, c.spots[static_cast<std::size_t>(place)].y, z};
    }
    if (place >= 0 && place < static_cast<int>(c.places.size())) {
        return OnCircle(c, c.places[static_cast<std::size_t>(place)], z);
    }
    return {c.centre.x, c.centre.y, z};
}

int PlannedPlace(ConversationCircle const& c, int id) {
    for (ConversationCircle::Planned const& p : c.plan) {
        if (p.id == id) {
            return p.place;
        }
    }
    return -1;
}

FormationRole PlannedRole(ConversationCircle const& c, int id) {
    for (ConversationCircle::Planned const& p : c.plan) {
        if (p.id == id) {
            return static_cast<FormationRole>(p.role);
        }
    }
    return FormationRole::Speaker;
}

bool LineOfSightBlocked(std::vector<Vec3> const& at, int viewer, int target, double clearUnits, int* by) {
    int const n = static_cast<int>(at.size());
    if (viewer < 0 || target < 0 || viewer >= n || target >= n || Flat(at[static_cast<std::size_t>(viewer)], at[static_cast<std::size_t>(target)]) < 1.0) {
        return false;
    }
    Vec3 const& a = at[static_cast<std::size_t>(viewer)];
    Vec3 const& b = at[static_cast<std::size_t>(target)];
    for (int k = 0; k < n; ++k) {
        if (k == viewer || k == target) {
            continue;
        }
        Vec3 const& q = at[static_cast<std::size_t>(k)];
        double t = 0.0;
        double const d = FromSegment(a, b, q, t);
        // Between them (not at either end: someone shoulder to shoulder with the viewer hides nothing it faces past).
        if (t > 0.0 && t < 1.0 && d < clearUnits && Flat(q, a) > 30.0 && Flat(q, b) > 30.0) {
            if (by != nullptr) *by = k;
            return true;
        }
    }
    return false;
}

double FormationScore(std::vector<Vec3> const& at, std::vector<bool> const& speaker, std::vector<double> const& weight,
    std::vector<Vec3> const& from, Vec3 const& middle, CircleSettings const& s, std::string* why) {
    int const n = static_cast<int>(at.size());
    double hidden = 0.0, view = 0.0, line = 0.0, spacing = 0.0, walk = 0.0, cross = 0.0, front = 0.0, behind = 0.0;
    // (a margin past the line's angle: a head's lean, 0.3 m, moves a bearing by several degrees, and the audit judges the eyes)
    double const lineDeg = FormationLineDeg(n, s) + 8.0;
    auto const isSpeaker = [&](int i) { return i < static_cast<int>(speaker.size()) && speaker[static_cast<std::size_t>(i)]; };
    auto const w = [&](int i) { return i < static_cast<int>(weight.size()) ? weight[static_cast<std::size_t>(i)] : 0.0; };
    auto const fromOf = [&](int i) { return i < static_cast<int>(from.size()) ? from[static_cast<std::size_t>(i)] : at[static_cast<std::size_t>(i)]; };
    for (int v = 0; v < n; ++v) {
        Vec3 const& pv = at[static_cast<std::size_t>(v)];
        bool const faces = Flat(pv, middle) > 30.0;
        double const facing = faces ? BearingDeg(pv, middle) : 0.0;
        // What the members of the group see (the player and the speakers: the p-space); the silent behind them (the r-space)
        // see past them as they can, but stand in nobody's line of sight and in no line seen from a member.
        bool const member = v == 0 || isSpeaker(v);
        for (int t = 0; t < n && member; ++t) {
            if (t == v) continue;
            Vec3 const& pt = at[static_cast<std::size_t>(t)];
            if (isSpeaker(t)) {
                if (LineOfSightBlocked(at, v, t, s.clearUnits)) {
                    hidden += 10.0;  // a speaker hidden behind someone: the worst there is
                }
                if (faces) {
                    double const off = std::abs(Wrap180(BearingDeg(pv, pt) - facing));
                    if (off > s.viewDeg) view += 0.5 * (off - s.viewDeg) / 30.0;
                }
            }
            for (int u = t + 1; u < n; ++u) {
                if (u == v || Flat(pt, pv) < 1.0 || Flat(at[static_cast<std::size_t>(u)], pv) < 1.0) continue;
                // (One of the second ring seen through a gap of the first lies between two of it from across the group: its
                // line costs half seen from a speaker, where some of it can't be helped, and in full from the player's place,
                // where what the player sees is. Girard's squad, 2026-11-22, stood beside the player in a line seen from Girard
                // while a line with a silent one counted from the player alone.)
                bool const silentPair = (t != 0 && !isSpeaker(t)) || (u != 0 && !isSpeaker(u));
                if (std::abs(Wrap180(BearingDeg(pv, pt) - BearingDeg(pv, at[static_cast<std::size_t>(u)]))) < lineDeg) {
                    line += silentPair ? (v != 0 ? 2.0 : 8.0) : 4.0;  // one behind or just beside the other, seen from v
                }
            }
        }
        double nearest = 1e9;
        for (int j = 0; j < n; ++j) {
            if (j != v) nearest = std::min(nearest, Flat(pv, at[static_cast<std::size_t>(j)]));
        }
        if (n > 1 && nearest < s.spacingMinUnits) spacing += 3.0 * (s.spacingMinUnits - nearest) / 100.0;
        if (n > 1 && nearest > s.spacingMaxUnits && nearest < 1e8) spacing += 0.5 * (nearest - s.spacingMaxUnits) / 100.0;
        double const walked = Flat(fromOf(v), pv);
        walk += 0.5 * walked / 100.0;
        if (v > 0 && walked > 30.0) {
            // A walk past the player (in front of or behind him) is a crossing, and so is one through another's.
            double t = 0.0;
            if (FromSegment(fromOf(v), pv, at[0], t) < 50.0 && t > 0.0 && t < 1.0) cross += 6.0;
            for (int j = v + 1; j < n; ++j) {
                if (Flat(fromOf(j), at[static_cast<std::size_t>(j)]) > 30.0 && WalksCross(fromOf(v), pv, fromOf(j), at[static_cast<std::size_t>(j)])) {
                    cross += 6.0;
                }
            }
        }
    }
    // The primaries in front of the player: whoever has more lines ahead stands nearer the player's facing (an order, not a
    // squeeze: the shape keeps its spacing).
    if (n > 1 && Flat(at[0], middle) > 30.0) {
        double const facing = BearingDeg(at[0], middle);
        auto const angle = [&](int i) { return std::abs(Wrap180(BearingDeg(at[0], at[static_cast<std::size_t>(i)]) - facing)); };
        for (int i = 1; i < n; ++i) {
            if (!isSpeaker(i) && w(i) <= 0.0 && angle(i) > 150.0) {
                behind += 4.0;  // a silent one right behind the player (squad-behind)
            }
            for (int j = 1; j < n; ++j) {
                if (i != j && w(i) > w(j) + 0.01 && angle(i) > angle(j) + 5.0) front += 3.0 * (w(i) - w(j));
            }
        }
    }
    double const total = hidden + view + line + spacing + walk + cross + front + behind;
    if (why != nullptr) {
        *why = std::format("hidden {:.0f}, out of view {:.1f}, lines {:.0f}, spacing {:.1f}, walking {:.1f}, crossing {:.0f}, order {:.1f}, "
                           "behind {:.0f}", hidden, view, line, spacing, walk, cross, front, behind);
    }
    return total;
}

// ---- Out of the way where a walk ends (lane CIRC1) -------------------------------------------------------------------------------
char const* Name(InWay why) {
    switch (why) {
        case InWay::No: return "out of the way";
        case InWay::NearEyes: return "in your face";
        case InWay::Between: return "between you and a speaker";
    }
    return "?";
}

WayJudgement InTheWay(Vec3 const& eyes, Vec3 const& at, std::span<Vec3 const> speakers, WaySettings const& s, double margin) {
    WayJudgement out;
    double const fromEyes = Flat(at, eyes);
    if (fromEyes < s.eyesClearUnits + margin) {
        out.why = InWay::NearEyes;
        out.units = fromEyes;
        return out;
    }
    double nearest = 1e300;
    for (std::size_t i = 0; i < speakers.size(); ++i) {
        Vec3 const& sp = speakers[i];
        if (Flat(sp, eyes) < 1.0) continue;
        double t = 0.0;
        double const d = FromSegment(eyes, sp, at, t);
        // Between them, not at either end (the speaker's own neighbour, shoulder to shoulder, hides nothing).
        if (t > 0.0 && t < 1.0 && d < s.lineClearUnits + margin && Flat(at, sp) > s.endUnits && d < nearest) {
            nearest = d;
            out.why = InWay::Between;
            out.speaker = static_cast<int>(i);
            out.units = d;
        }
    }
    return out;
}

std::vector<Vec3> AsideCandidates(Vec3 const& eyes, Vec3 const& at, Vec3 const& place, std::span<Vec3 const> speakers,
    std::span<Vec3 const> others, WaySettings const& s) {
    auto const clear = [&](Vec3 const& p) {
        if (InTheWay(eyes, p, speakers, s, s.marginUnits).why != InWay::No) return false;
        for (Vec3 const& o : others) {
            if (Flat(p, o) < s.spacingUnits) return false;
        }
        return true;
    };
    std::vector<std::pair<double, Vec3>> found;
    if (clear(place)) found.push_back({-1.0, {place.x, place.y, at.z}});  // its own place first, whatever it costs
    for (double r = 40.0; r <= 220.0 + 1e-6; r += 30.0) {
        for (int k = 0; k < 24; ++k) {
            double const a = k * 15.0 * kPi / 180.0;
            Vec3 const p{at.x + r * std::cos(a), at.y + r * std::sin(a), at.z};
            if (clear(p)) found.push_back({Flat(p, place) + 0.5 * r, p});
        }
    }
    std::stable_sort(found.begin(), found.end(), [](auto const& l, auto const& r) { return l.first < r.first; });
    std::vector<Vec3> out;
    out.reserve(found.size());
    for (auto const& f : found) out.push_back(f.second);
    return out;
}

std::optional<Vec3> DetourAroundEyes(Vec3 const& eyes, Vec3 const& from, Vec3 const& to, WaySettings const& s) {
    double const clear = s.eyesClearUnits + s.marginUnits;
    if (Flat(from, eyes) < clear || Flat(to, eyes) < s.eyesClearUnits) return std::nullopt;
    double t = 0.0;
    double const d = FromSegment(from, to, eyes, t);
    if (t <= 0.0 || t >= 1.0 || d >= clear) return std::nullopt;
    // Off the nearest approach, away from the eyes; a leg straight through them goes round on its left.
    double const dx = to.x - from.x, dy = to.y - from.y;
    Vec3 const nearest{from.x + t * dx, from.y + t * dy, from.z};
    double nx = nearest.x - eyes.x, ny = nearest.y - eyes.y;
    double len = std::hypot(nx, ny);
    if (len < 1.0) {
        double const along = std::hypot(dx, dy);
        nx = -dy / along;
        ny = dx / along;
        len = 1.0;
    }
    nx /= len;
    ny /= len;
    for (double const k : {1.15, 1.4, 1.8, 2.4}) {
        Vec3 const p{eyes.x + nx * clear * k, eyes.y + ny * clear * k, from.z};
        double t1 = 0.0, t2 = 0.0;
        if (FromSegment(from, p, eyes, t1) >= s.eyesClearUnits && FromSegment(p, to, eyes, t2) >= s.eyesClearUnits) return p;
    }
    return std::nullopt;
}

std::optional<Vec3> OwnerOutOfClearance(Vec3 const& eyes, Vec3 const& owner, double facingYawDeg, double eyesClearUnits,
                                        double toUnits) {
    double const d = Flat(owner, eyes);
    if (d >= eyesClearUnits) return std::nullopt;
    double nx = owner.x - eyes.x, ny = owner.y - eyes.y;
    if (d < 1.0) {
        double const back = (facingYawDeg + 180.0) * kPi / 180.0;
        nx = std::cos(back);
        ny = std::sin(back);
    } else {
        nx /= d;
        ny /= d;
    }
    double const reach = std::max(toUnits, eyesClearUnits);
    return Vec3{eyes.x + nx * reach, eyes.y + ny * reach, owner.z};
}

SquadReach DecideSquadReach(double distanceUnits, bool seen, SquadReachSettings const& s) {
    if (distanceUnits <= s.walkMaxUnits) return SquadReach::Walks;
    return seen ? SquadReach::Stays : SquadReach::CatchesUp;
}

std::optional<Vec3> TalkWalkPlace(Vec3 const& eyes, Vec3 const& owner, SquadReachSettings const& s, bool meetHalfway) {
    double const d = Flat(owner, eyes);
    if (d <= s.farUnits || d < 1.0) return std::nullopt;
    double const reach = std::min(meetHalfway ? std::max(s.nearUnits, d / 2.0) : s.nearUnits, d);
    return Vec3{eyes.x + (owner.x - eyes.x) / d * reach, eyes.y + (owner.y - eyes.y) / d * reach, owner.z};
}

namespace {
double WrapDeg(double deg) {
    while (deg > 180.0) deg -= 360.0;
    while (deg <= -180.0) deg += 360.0;
    return deg;
}
}  // namespace

std::vector<Vec3> CatchUpCandidates(Vec3 const& eyes, double facingYawDeg, Vec3 const& toward, SquadReachSettings const& s) {
    double const behind = std::clamp(s.behindDeg, 90.0, 180.0);
    // Off the facing, signed: positive to the left (counter-clockwise), the side `toward` stands on first.
    double const towardOff = Flat(toward, eyes) < 1.0
        ? 180.0 : WrapDeg(std::atan2(toward.y - eyes.y, toward.x - eyes.x) * 180.0 / kPi - facingYawDeg);
    double const side = towardOff >= 0.0 ? 1.0 : -1.0;
    std::vector<double> offs;
    for (double off = behind; off <= 180.0 + 1e-9; off += 15.0) offs.push_back(off);
    if (offs.empty() || offs.back() < 180.0 - 1e-9) offs.push_back(180.0);
    // Its own side first, from the nearest bearing to `toward` back to straight behind, then the other side the same way.
    std::vector<double> ordered;
    for (double const sign : {side, -side}) {
        for (double const off : offs) {
            double const signedOff = off >= 180.0 - 1e-9 ? 180.0 : sign * off;
            if (std::find(ordered.begin(), ordered.end(), signedOff) == ordered.end()) ordered.push_back(signedOff);
        }
    }
    std::stable_sort(ordered.begin(), ordered.end(), [&](double a, double b) {
        bool const aSide = a * side > 0.0 || a >= 180.0 - 1e-9, bSide = b * side > 0.0 || b >= 180.0 - 1e-9;
        if (aSide != bSide) return aSide;
        return std::abs(WrapDeg(a - towardOff)) < std::abs(WrapDeg(b - towardOff));
    });
    std::vector<Vec3> out;
    for (double const off : ordered) {
        double const yaw = (facingYawDeg + off) * kPi / 180.0;
        out.push_back({eyes.x + std::cos(yaw) * s.catchUpUnits, eyes.y + std::sin(yaw) * s.catchUpUnits, eyes.z});
    }
    return out;
}

Vec3 CatchUpJoinPlace(Vec3 const& eyes, double facingYawDeg, Vec3 const& hidden, SquadReachSettings const& s) {
    double const off = Flat(hidden, eyes) < 1.0 ? 1.0
        : WrapDeg(std::atan2(hidden.y - eyes.y, hidden.x - eyes.x) * 180.0 / kPi - facingYawDeg);
    double const yaw = (facingYawDeg + (off >= 0.0 ? 1.0 : -1.0) * s.joinDeg) * kPi / 180.0;
    return {eyes.x + std::cos(yaw) * s.nearUnits, eyes.y + std::sin(yaw) * s.nearUnits, hidden.z};
}

namespace {
// A shape's places on an oval about `m` (the middle between the player and the owner): `u` from the player to the owner, `v` its
// left; b half the way between them, a the oval's half-width; nL places on the left arc and nR on the right, at `phiDeg` steps
// from the ends' middle (a triangle's and a square's at 0, 3 and 3's rows at +-phi).
std::vector<Vec3> OvalPlaces(Vec3 const& m, double ux, double uy, double a, double b, int nL, int nR, double phiDeg, double z) {
    std::vector<Vec3> out;
    auto const arc = [&](int count, double side) {
        for (int j = 1; j <= count; ++j) {
            // Evenly from the player's end (-90) to the owner's (+90), or at +-phi for two (the rows).
            double phi = -90.0 + 180.0 * j / (count + 1);
            if (count == 2) phi = j == 1 ? -phiDeg : phiDeg;
            double const r = phi * kPi / 180.0;
            double const along = b * std::sin(r), across = side * a * std::cos(r);
            // Left of (ux, uy) is (-uy, ux).
            out.push_back({m.x + along * ux - across * uy, m.y + along * uy + across * ux, z});
        }
    };
    arc(nL, 1.0);
    arc(nR, -1.0);
    return out;
}

struct Layout {
    std::vector<Vec3> inner;      // the speakers' places (not the player's or the owner's)
    std::vector<int> assign;      // assign[i]: the place of the i-th walking speaker
    double score = 1e300;
    std::string shape;
};
} // namespace

ConversationCircle PlanFormation(Vec3 const& player, Vec3 const& ownerAt, std::vector<FormationPerson> const& people,
    CircleSettings const& s) {
    double const dx = ownerAt.x - player.x, dy = ownerAt.y - player.y;
    double const chord = std::hypot(dx, dy);
    // The ring: the player, the owner, the walking speakers; the fixed ones (non-walkers) are where they stand.
    std::vector<FormationPerson const*> speakers, silent, fixed;
    int maxLines = 0;
    for (FormationPerson const& p : people) {
        if (!p.walks) {
            fixed.push_back(&p);
        } else if (p.role == FormationRole::Silent) {
            silent.push_back(&p);
        } else {
            speakers.push_back(&p);
        }
        maxLines = std::max(maxLines, p.lines);
    }
    // A pair or a triangle has no gaps worth standing behind: its silent stand on its ring (a pair and two silent: a square, as
    // FPC9's formation had Girard's; the regression set, 2026-11-22, saw them a metre beside the player in a line seen from Girard).
    if (speakers.size() <= 1 && speakers.size() + silent.size() <= 4) {
        speakers.insert(speakers.end(), silent.begin(), silent.end());
        silent.clear();
    }
    int const ring = 2 + static_cast<int>(speakers.size());
    auto const weightOf = [&](FormationPerson const& p) {
        if (p.role == FormationRole::Silent) return 0.0;
        double w = maxLines > 0 ? static_cast<double>(p.lines) / maxLines : 0.5;
        return p.role == FormationRole::Primary ? 1.0 + w : w;
    };
    ConversationCircle c;
    if (chord < 10.0) {
        c = MakeCircle(player, ownerAt, ring + static_cast<int>(silent.size()), s);
        c.shape = "a circle";
        return c;
    }
    double const ux = dx / chord, uy = dy / chord;
    double const b = 0.5 * chord;
    Vec3 const mid{player.x + 0.5 * dx, player.y + 0.5 * dy, player.z};
    // The fixed part of every layout: the player (index 0), the owner, the fixed people; then the walking speakers.
    std::vector<Vec3> base{player, ownerAt};
    std::vector<bool> baseSpeaker{false, true};
    std::vector<double> baseWeight{0.0, 2.0};
    for (FormationPerson const* f : fixed) {
        base.push_back(f->at);
        baseSpeaker.push_back(f->role != FormationRole::Silent);
        baseWeight.push_back(weightOf(*f));
    }
    std::size_t const k = speakers.size();
    Layout best;
    Vec3 middle = mid;
    auto const tryLayout = [&](std::vector<Vec3> const& inner, Vec3 const& centre, std::string const& shape) {
        // Who takes which place: every order for up to 5 speakers, else in their order of bearing.
        std::vector<int> order(k);
        for (std::size_t i = 0; i < k; ++i) order[i] = static_cast<int>(i);
        if (k > 5) {
            // (7 and more on the ring: by the least walking, cw::AssignSpots' rule, then the order below is not searched)
            std::vector<FormationSpot> spots;
            for (Vec3 const& p : inner) spots.push_back({p, 0.0, 0.0});
            std::vector<Vec3> from;
            for (FormationPerson const* p : speakers) from.push_back(p->at);
            order = AssignSpots(from, spots);
        }
        do {
            std::vector<Vec3> at = base, from = base;
            std::vector<bool> sp = baseSpeaker;
            std::vector<double> wt = baseWeight;
            for (std::size_t i = 0; i < k; ++i) {
                at.push_back(inner[static_cast<std::size_t>(order[i])]);
                from.push_back(speakers[i]->at);
                sp.push_back(true);
                wt.push_back(weightOf(*speakers[i]));
            }
            double const score = FormationScore(at, sp, wt, from, centre, s);
            if (score < best.score - 1e-9) {
                best.score = score;
                best.inner = inner;
                best.assign = order;
                best.shape = shape;
                middle = centre;
            }
        } while (k <= 5 && std::next_permutation(order.begin(), order.end()));
    };
    if (ring >= 7) {
        // A ring (FPC9's MakeFormation): its places as they are, the speakers by the least walking.
        std::vector<Vec3> others;
        for (FormationPerson const* p : speakers) others.push_back(p->at);
        // (its rim at the clusters' spacing, not shoulder to shoulder: everyone sees across it past the neighbours)
        CircleSettings wide = s;
        wide.gapUnits = std::max(s.gapUnits, 0.5 * (s.spacingMinUnits + s.spacingMaxUnits));
        ConversationCircle r = MakeFormation(player, ownerAt, others, ring, wide);
        std::vector<Vec3> inner;
        for (double deg : r.places) inner.push_back(OnCircle(r, deg, player.z));
        tryLayout(inner, r.centre, "a ring of " + std::to_string(ring));
    } else if (k > 0) {
        double const g = 0.5 * (s.spacingMinUnits + s.spacingMaxUnits);  // the neighbours' spacing aimed at
        // The shape by the count: the speakers shared out between the two sides as evenly as they go (a square's one each
        // side, the 3 x 2's two each; an odd one goes to either side).
        for (int nL = static_cast<int>(k) / 2; nL <= static_cast<int>(k + 1) / 2; ++nL) {
            int const nR = static_cast<int>(k) - nL;
            for (double phi : {30.0, 40.0}) {
                if (std::max(nL, nR) < 2 && phi > 30.0) continue;  // phi only places the rows
                // The width that gives the owner's neighbour about g of spacing (on the rows: from (0, b) to (a cos phi, b sin phi)).
                double a0;
                if (std::max(nL, nR) >= 2) {
                    double const cp = std::cos(phi * kPi / 180.0), sp = std::sin(phi * kPi / 180.0);
                    double const dy2 = b * (1.0 - sp);
                    a0 = std::sqrt(std::max(g * g - dy2 * dy2, 0.25 * b * b)) / cp;
                    a0 = std::max(a0, 1.15 * b);  // wider than deep: everyone sees across it
                } else {
                    a0 = g > b ? std::sqrt(g * g - b * b) : 0.6 * b;
                    a0 = std::max(a0, 0.5 * b);
                }
                // (and for a triangle or a square the true shape too: half as wide as deep stood 27 degrees off the player
                // seen from Zabaleta, a head's lean from a line)
                std::vector<double> widths{0.85 * a0, a0, 1.2 * a0};
                if (std::max(nL, nR) < 2) {
                    widths.push_back(ring == 3 ? 0.866 * 2.0 * b : b);
                }
                for (double a : widths) {
                    std::vector<Vec3> const inner = OvalPlaces(mid, ux, uy, a, b, nL, nR, phi, player.z);
                    tryLayout(inner, mid, ShapeName(ring, nL, nR));
                }
            }
        }
    } else {
        best.score = FormationScore(base, baseSpeaker, baseWeight, base, mid, s);
        best.shape = ShapeName(ring, 0, 0);
    }
    c.made = true;
    c.formation = true;
    c.player = player;
    c.centre = {middle.x, middle.y, player.z};
    c.playerDeg = BearingDeg(c.centre, player);
    c.ownerDeg = BearingDeg(c.centre, ownerAt);
    c.shape = best.shape;
    for (Vec3 const& p : best.inner) {
        c.spots.push_back(p);
        c.places.push_back(BearingDeg(c.centre, p));
    }
    for (std::size_t i = 0; i < k && i < best.assign.size(); ++i) {
        c.plan.push_back({speakers[i]->id, best.assign[i], static_cast<std::uint8_t>(speakers[i]->role)});
    }
    c.innerPlaces = static_cast<int>(c.spots.size());
    // The second ring: behind each gap between neighbours of the speakers' ring (the player and the owner of it), a big gap
    // holding more; the silent take the slots the score likes best (they hide no speaker, stand in no line, walk the least).
    std::vector<Vec3> ringPts{player, ownerAt};
    for (Vec3 const& p : c.spots) ringPts.push_back(p);
    std::vector<std::pair<double, Vec3>> around;
    for (Vec3 const& p : ringPts) around.push_back({BearingDeg(c.centre, p), p});
    std::sort(around.begin(), around.end(), [](auto const& l, auto const& r) { return l.first < r.first; });
    std::vector<Vec3> slots;
    for (std::size_t i = 0; i < around.size() && !silent.empty(); ++i) {
        auto const& [a1, p1] = around[i];
        auto const& [a2raw, p2] = around[(i + 1) % around.size()];
        double gap = a2raw - a1;
        if (gap <= 0.0) gap += 360.0;
        int const count = std::max(1, static_cast<int>(gap / 30.0));
        double const radius = std::max(Flat(c.centre, p1), Flat(c.centre, p2)) + s.outerUnits;
        for (int j = 1; j <= count; ++j) {
            double const deg = (a1 + gap * j / (count + 1)) * kPi / 180.0;
            for (double out : {0.0, 0.6 * s.outerUnits}) {  // (a little looser where the gap is seen past the near ones)
                slots.push_back({c.centre.x + (radius + out) * std::cos(deg), c.centre.y + (radius + out) * std::sin(deg), player.z});
            }
        }
    }
    std::vector<int> silentSlot(silent.size(), -1);
    if (!silent.empty() && !slots.empty()) {
        std::vector<Vec3> at = base, from = base;
        std::vector<bool> sp = baseSpeaker;
        std::vector<double> wt = baseWeight;
        for (std::size_t i = 0; i < k && i < best.assign.size(); ++i) {
            at.push_back(best.inner[static_cast<std::size_t>(best.assign[i])]);
            from.push_back(speakers[i]->at);
            sp.push_back(true);
            wt.push_back(weightOf(*speakers[i]));
        }
        auto const scoreWith = [&](std::vector<int> const& choice) {
            std::vector<Vec3> a = at, f = from;
            std::vector<bool> spk = sp;
            std::vector<double> w = wt;
            for (std::size_t i = 0; i < choice.size(); ++i) {
                if (choice[i] < 0) continue;
                a.push_back(slots[static_cast<std::size_t>(choice[i])]);
                f.push_back(silent[i]->at);
                spk.push_back(false);
                w.push_back(0.0);
            }
            return FormationScore(a, spk, w, f, c.centre, s);
        };
        // One after another, each the slot that costs the least with those before it; then moves and swaps while any lowers the
        // score (a few passes: the plan runs on the game thread).
        std::vector<int> choice;
        for (std::size_t i = 0; i < silent.size(); ++i) {
            int bestSlot = -1;
            double bestScore = 1e300;
            for (int slot = 0; slot < static_cast<int>(slots.size()); ++slot) {
                if (std::find(choice.begin(), choice.end(), slot) != choice.end()) continue;
                std::vector<int> trial = choice;
                trial.push_back(slot);
                double const sc = scoreWith(trial);
                if (sc < bestScore) {
                    bestScore = sc;
                    bestSlot = slot;
                }
            }
            choice.push_back(bestSlot);
        }
        double score = scoreWith(choice);
        for (int pass = 0; pass < 4; ++pass) {
            bool better = false;
            for (std::size_t i = 0; i < choice.size(); ++i) {
                for (int slot = 0; slot < static_cast<int>(slots.size()); ++slot) {
                    if (slot == choice[i]) continue;
                    std::vector<int> trial = choice;
                    auto const other = std::find(trial.begin(), trial.end(), slot);
                    if (other != trial.end()) {
                        *other = choice[i];  // a swap with the one there
                    }
                    trial[i] = slot;
                    double const sc = scoreWith(trial);
                    if (sc < score - 1e-6) {
                        score = sc;
                        choice = trial;
                        better = true;
                    }
                }
            }
            if (!better) break;
        }
        silentSlot = choice;
    }
    for (std::size_t i = 0; i < silent.size(); ++i) {
        if (silentSlot[i] < 0) continue;
        c.plan.push_back({silent[i]->id, static_cast<int>(c.spots.size()), static_cast<std::uint8_t>(FormationRole::Silent)});
        c.spots.push_back(slots[static_cast<std::size_t>(silentSlot[i])]);
        c.places.push_back(BearingDeg(c.centre, c.spots.back()));
    }
    c.people = ring + static_cast<int>(c.spots.size()) - c.innerPlaces;
    c.radius = 0.0;
    for (int i = 0; i < c.innerPlaces; ++i) c.radius = std::max(c.radius, Flat(c.centre, c.spots[static_cast<std::size_t>(i)]));
    c.radius = std::max({c.radius, Flat(c.centre, player), Flat(c.centre, ownerAt)});
    c.score = best.score;
    return c;
}

// ---- Authored formations ---------------------------------------------------------------------------------------------------------
AuthoredFormationResult AuthoredFormation(std::vector<AuthoredPerson> const& people, Vec3 const* player, AuthoredSettings const& s) {
    AuthoredFormationResult out;
    int const n = static_cast<int>(people.size());
    auto const counts = [&](AuthoredPerson const& p) { return !p.squad && !p.seated; };
    auto const facesPlayer = [&](AuthoredPerson const& p) {
        return player != nullptr && Flat(p.at, *player) > 50.0 &&
               std::abs(Wrap180(p.yawDeg - BearingDeg(p.at, *player))) <= s.faceDeg;
    };
    // A group the scene points at Shepard, near the player (Tali's quarians at Freedom's Progress: the owner, 2026-11-22, "facing
    // me with their guns drawn since I'm the threat"): its people keep their places, facing the player.
    if (player != nullptr) {
        std::vector<int> members;
        for (int j = 0; j < n; ++j) {
            AuthoredPerson const& p = people[static_cast<std::size_t>(j)];
            if (counts(p) && !p.owner && Flat(p.at, *player) <= s.facingYouUnits && facesPlayer(p)) members.push_back(j);
        }
        if (static_cast<int>(members.size()) >= s.members) {
            out.authored = true;
            out.facingYou = true;
            out.kind = "a group facing you";
            out.members = members;
            return out;
        }
    }
    // An audience: at least `members` people (not the squad, not seated) facing one focus (not one facing the player more
    // closely than it, past the one in between: that one faces the player).
    for (int f = 0; f < n; ++f) {
        if (!people[static_cast<std::size_t>(f)].focus) continue;
        std::vector<int> members;
        for (int j = 0; j < n; ++j) {
            AuthoredPerson const& p = people[static_cast<std::size_t>(j)];
            Vec3 const& at = people[static_cast<std::size_t>(f)].at;
            double const away = Flat(p.at, at);
            if (j == f || !counts(p) || away < 50.0 || away > s.focusUnits) continue;
            double const offFocus = std::abs(Wrap180(p.yawDeg - BearingDeg(p.at, at)));
            if (facesPlayer(p) && Flat(p.at, *player) <= s.facingYouUnits &&
                std::abs(Wrap180(p.yawDeg - BearingDeg(p.at, *player))) < offFocus) {
                continue;  // near the player and facing the player (past the focus): it faces the player
            }
            if (offFocus <= s.faceDeg) members.push_back(j);
        }
        if (static_cast<int>(members.size()) >= s.members && members.size() > out.members.size()) {
            out.authored = true;
            out.kind = "an audience";
            out.focus = f;
            out.members = members;
        }
    }
    if (out.authored) return out;
    // A rank: as many standing together (chained within rankUnits), facing the same way, with the owner or a speaker among them
    // or before them (the councillors; Kirrahe's men; the owner, 2026-11-22: Fist's guards by Wrex are no formation of the scene's).
    for (int seed = 0; seed < n; ++seed) {
        if (!counts(people[static_cast<std::size_t>(seed)])) continue;
        double const yaw = people[static_cast<std::size_t>(seed)].yawDeg;
        std::vector<int> group{seed};
        for (std::size_t q = 0; q < group.size(); ++q) {
            for (int j = 0; j < n; ++j) {
                AuthoredPerson const& p = people[static_cast<std::size_t>(j)];
                if (!counts(p) || std::find(group.begin(), group.end(), j) != group.end() ||
                    std::abs(Wrap180(p.yawDeg - yaw)) > s.faceDeg || Flat(p.at, people[static_cast<std::size_t>(group[q])].at) > s.rankUnits) {
                    continue;
                }
                group.push_back(j);
            }
        }
        // One of them the owner or a speaker, or the rank faces one (within twice faceDeg from its middle: Kirrahe's men).
        bool withFocus = std::any_of(group.begin(), group.end(), [&](int j) { return people[static_cast<std::size_t>(j)].focus; });
        Vec3 mid{0.0, 0.0, 0.0};
        for (int const j : group) {
            mid.x += people[static_cast<std::size_t>(j)].at.x / static_cast<double>(group.size());
            mid.y += people[static_cast<std::size_t>(j)].at.y / static_cast<double>(group.size());
        }
        for (int f = 0; f < n && !withFocus; ++f) {
            AuthoredPerson const& p = people[static_cast<std::size_t>(f)];
            withFocus = p.focus && std::find(group.begin(), group.end(), f) == group.end() && Flat(p.at, mid) <= s.focusUnits &&
                        std::abs(Wrap180(yaw - BearingDeg(mid, p.at))) <= 2.0 * s.faceDeg;
        }
        if (withFocus && static_cast<int>(group.size()) >= s.members && group.size() > out.members.size()) {
            std::sort(group.begin(), group.end());
            out.authored = true;
            out.kind = "a rank";
            out.focus = -1;
            out.members = group;
        }
    }
    return out;
}

CircleSpot JoinCircle(ConversationCircle& circle, int id, Vec3 const& from, bool first, CircleSettings const& s) {
    CircleSpot spot;
    for (ConversationCircle::Member const& m : circle.members) {
        if (m.id == id) {
            spot.already = true;
            spot.angleDeg = m.angleDeg;
            spot.at = from;
            spot.faceYawDeg = BearingDeg(from, circle.centre);
            return spot;
        }
    }
    if (circle.formation) {
        return JoinFormation(circle, id, from, first, s);
    }
    double const bearing = BearingDeg(circle.centre, from);
    double const fromPlayer = std::hypot(from.x - circle.player.x, from.y - circle.player.y);
    if ((first && (s.ownerAlwaysStays || fromPlayer <= s.ownerNearUnits)) || (!first && fromPlayer <= s.inRangeUnits)) {
        // The one the player talks to (the player walked up to it), or someone already within talking range: it is where the
        // conversation is; it stays.
        spot.at = from;
        spot.angleDeg = bearing;
        spot.faceYawDeg = BearingDeg(from, circle.player);
        circle.members.push_back({id, bearing, from, -1});
        return spot;
    }
    // The gap between two people on the rim, as an angle.
    double const half = std::clamp(s.gapUnits / (2.0 * std::max(circle.radius, 1.0)), 0.0, 1.0);
    double const gapDeg = 2.0 * std::asin(half) * 180.0 / kPi;
    auto const isFree = [&](double deg) {
        if (std::abs(Wrap180(deg - circle.playerDeg)) < gapDeg) {
            return false;
        }
        for (ConversationCircle::Member const& m : circle.members) {
            if (std::abs(Wrap180(deg - m.angleDeg)) < gapDeg) {
                return false;
            }
        }
        return true;
    };
    // The circle's own places: the player's and `people - 1` more, evenly round it. A newcomer takes the free one nearest its
    // own bearing (so nobody crosses the circle); one already standing there (it joined where it stood) holds the nearest.
    int const people = std::max(2, circle.people);
    double const spacing = 360.0 / people;
    double chosen = 0.0;
    bool found = false;
    double best = 1e9;
    for (int k = 1; k < people; ++k) {
        double const deg = circle.playerDeg + k * spacing;
        bool taken = false;
        for (ConversationCircle::Member const& m : circle.members) {
            if (std::abs(Wrap180(deg - m.angleDeg)) < spacing * 0.5) {
                taken = true;
                break;
            }
        }
        double const off = std::abs(Wrap180(deg - bearing));
        if (!taken && off < best) {
            best = off;
            chosen = deg;
            found = true;
        }
    }
    if (!found) {
        // More people than the circle was made for: the free place nearest its bearing, a gap from everyone.
        chosen = bearing;
        for (int step = 0; step <= 36; ++step) {
            double const off = 5.0 * step;
            if (isFree(bearing + off)) {
                chosen = bearing + off;
                break;
            }
            if (step > 0 && isFree(bearing - off)) {
                chosen = bearing - off;
                break;
            }
        }
    }
    chosen = Wrap180(chosen);
    Vec3 const at = OnCircle(circle, chosen, from.z);
    double const walk = std::hypot(at.x - from.x, at.y - from.y);
    if (walk > s.maxWalkUnits) {
        spot.tooFar = true;
        spot.at = from;
        spot.walkUnits = walk;
        return spot;
    }
    if (walk < s.arriveUnits) {
        spot.at = from;
        spot.angleDeg = bearing;
        spot.faceYawDeg = BearingDeg(from, circle.centre);
        circle.members.push_back({id, bearing, from, -1});
        return spot;
    }
    spot.at = at;
    spot.angleDeg = chosen;
    spot.faceYawDeg = BearingDeg(at, circle.centre);
    spot.walkUnits = walk;
    spot.walk = true;
    circle.members.push_back({id, chosen, at, -1});
    return spot;
}

bool ShouldRegather(RegatherState& state, ConversationCircle const& circle, Vec3 const& player, double dt, CircleSettings const& s) {
    if (!s.regather) {
        return false;
    }
    if (!state.have || std::hypot(player.x - state.last.x, player.y - state.last.y) > 10.0) {
        state.last = player;
        state.have = true;
        state.stillFor = 0.0;
        return false;
    }
    state.stillFor += std::max(0.0, dt);
    return circle.made && state.stillFor >= s.stillSeconds &&
           std::hypot(player.x - circle.player.x, player.y - circle.player.y) > s.regatherUnits;
}

double StaggerSeconds(int order, CircleSettings const& s) {
    return std::max(0, order) * s.staggerSeconds;
}

namespace {
// Breadth-first over the graph from entry `entry`: `visit(isReply, node, lines)` for every node within `depth` lines.
template <class Visit>
void WalkGraph(DialogGraph const& graph, int entry, int depth, Visit&& visit) {
    if (entry < 0 || entry >= static_cast<int>(graph.entries.size()) || depth <= 0) {
        return;
    }
    std::vector<int> seenEntry(graph.entries.size(), -1);
    std::vector<int> seenReply(graph.replyEntries.size(), -1);
    struct Node {
        bool reply;
        int index;
        int lines;
    };
    std::vector<Node> queue{{false, entry, 0}};
    seenEntry[static_cast<std::size_t>(entry)] = 0;
    for (std::size_t q = 0; q < queue.size(); ++q) {
        Node const node = queue[q];
        if (node.lines > 0) {
            visit(node.reply, node.index, node.lines);
        }
        if (node.lines >= depth) {
            continue;
        }
        if (!node.reply) {
            for (int r : graph.entries[static_cast<std::size_t>(node.index)].replies) {
                if (r >= 0 && r < static_cast<int>(seenReply.size()) && seenReply[static_cast<std::size_t>(r)] < 0) {
                    seenReply[static_cast<std::size_t>(r)] = node.lines + 1;
                    queue.push_back({true, r, node.lines + 1});
                }
            }
        } else {
            for (int e : graph.replyEntries[static_cast<std::size_t>(node.index)]) {
                if (e >= 0 && e < static_cast<int>(seenEntry.size()) && seenEntry[static_cast<std::size_t>(e)] < 0) {
                    seenEntry[static_cast<std::size_t>(e)] = node.lines + 1;
                    queue.push_back({false, e, node.lines + 1});
                }
            }
        }
    }
}
} // namespace

std::vector<Upcoming> UpcomingPeople(DialogGraph const& graph, int entry, int depth) {
    std::vector<Upcoming> out;
    auto const note = [&](int index, int lines) {
        if (index == -2 || index < -1) {
            return;  // the player
        }
        for (Upcoming& u : out) {
            if (u.index == index) {
                u.linesAway = std::min(u.linesAway, lines);
                return;
            }
        }
        out.push_back({index, lines});
    };
    WalkGraph(graph, entry, depth, [&](bool reply, int node, int lines) {
        if (!reply) {
            DialogGraph::Entry const& e = graph.entries[static_cast<std::size_t>(node)];
            note(e.speaker, lines);
            note(e.listener, lines);
        }
    });
    std::sort(out.begin(), out.end(), [](Upcoming const& a, Upcoming const& b) {
        return a.linesAway != b.linesAway ? a.linesAway < b.linesAway : a.index < b.index;
    });
    return out;
}

bool PlayerSoon(DialogGraph const& graph, int entry, int depth) {
    bool soon = false;
    WalkGraph(graph, entry, depth, [&](bool reply, int node, int) {
        if (reply) {
            soon = true;
        } else {
            DialogGraph::Entry const& e = graph.entries[static_cast<std::size_t>(node)];
            soon = soon || e.listener == -2 || e.speaker == -2;
        }
    });
    if (entry >= 0 && entry < static_cast<int>(graph.entries.size())) {
        DialogGraph::Entry const& now = graph.entries[static_cast<std::size_t>(entry)];
        soon = soon || now.listener == -2 || now.speaker == -2;
    }
    return soon;
}

std::vector<std::pair<int, int>> LinesAhead(DialogGraph const& graph, int entry, int depth) {
    std::vector<std::pair<int, int>> out;
    auto const note = [&](int index) {
        if (index < -1) {
            return;  // the player
        }
        for (auto& [who, lines] : out) {
            if (who == index) {
                ++lines;
                return;
            }
        }
        out.push_back({index, 1});
    };
    if (entry >= 0 && entry < static_cast<int>(graph.entries.size())) {
        note(graph.entries[static_cast<std::size_t>(entry)].speaker);
    }
    WalkGraph(graph, entry, depth, [&](bool reply, int node, int) {
        if (!reply) {
            note(graph.entries[static_cast<std::size_t>(node)].speaker);
        }
    });
    std::sort(out.begin(), out.end(), [](auto const& a, auto const& b) { return a.second != b.second ? a.second > b.second : a.first < b.first; });
    return out;
}

double OffFocusDeg(Vec3 const& player, Vec3 const& focus, Vec3 const& at) {
    if (std::hypot(at.x - player.x, at.y - player.y) < 1.0 || std::hypot(focus.x - player.x, focus.y - player.y) < 1.0) return 0.0;
    return std::abs(std::remainder(BearingDeg(player, at) - BearingDeg(player, focus), 360.0));
}

bool SquadStepsUp(Vec3 const& player, Vec3 const& focus, Vec3 const& at, double behindDeg) {
    return OffFocusDeg(player, focus, at) > behindDeg;
}

std::vector<FormationSpot> SquadFormation(Vec3 const& player, Vec3 const& lookAt, int count, double sideUnits, double backUnits,
    std::uint32_t seed) {
    std::vector<FormationSpot> out;
    double dx = lookAt.x - player.x;
    double dy = lookAt.y - player.y;
    double const len = std::hypot(dx, dy);
    if (len < 1e-6) {
        dx = 1.0;
        dy = 0.0;
    } else {
        dx /= len;
        dy /= len;
    }
    // Unreal's right of a forward (x, y) on the floor: (-y, x).
    double const rx = -dy;
    double const ry = dx;
    // A small deterministic variation per place: no two squads stand or set off alike.
    std::uint32_t state = seed * 2654435761u + 0x9E3779B9u;
    auto const vary = [&](double spread) {
        state ^= state << 13;
        state ^= state >> 17;
        state ^= state << 5;
        return (static_cast<double>(state % 10001u) / 10000.0 * 2.0 - 1.0) * spread;
    };
    for (int i = 0; i < count; ++i) {
        double side = i % 2 == 0 ? 1.0 : -1.0;              // right, left, right...
        double const row = static_cast<double>(i / 2);      // a third (and fourth) further back
        double const across = sideUnits + vary(0.15 * sideUnits) - row * 0.25 * sideUnits;
        double const back = backUnits * (1.0 + row) + vary(0.3 * backUnits) + row * 40.0;
        Vec3 at{player.x + rx * side * across - dx * back, player.y + ry * side * across - dy * back, player.z};
        FormationSpot spot;
        spot.at = at;
        spot.faceYawDeg = BearingDeg(at, lookAt) + vary(8.0);
        spot.delaySeconds = 0.5 + 0.9 * i + std::abs(vary(0.4));
        out.push_back(spot);
    }
    return out;
}

std::vector<int> AssignSpots(std::vector<Vec3> const& from, std::vector<FormationSpot> const& spots) {
    std::size_t const n = std::min(from.size(), spots.size());
    std::size_t const m = spots.size();
    if (m > n && m <= 7) {
        // More spots than people (a formation's free places): any n of them, the least walking in all.
        std::vector<int> all(m);
        for (std::size_t i = 0; i < m; ++i) {
            all[i] = static_cast<int>(i);
        }
        std::vector<int> best(all.begin(), all.begin() + static_cast<std::ptrdiff_t>(n));
        double bestCost = 1e300;
        do {
            double sum = 0.0;
            for (std::size_t i = 0; i < n; ++i) {
                Vec3 const& b = spots[static_cast<std::size_t>(all[i])].at;
                sum += std::hypot(from[i].x - b.x, from[i].y - b.y);
            }
            if (sum < bestCost - 1e-6) {
                bestCost = sum;
                best.assign(all.begin(), all.begin() + static_cast<std::ptrdiff_t>(n));
            }
        } while (std::next_permutation(all.begin(), all.end()));
        return best;
    }
    std::vector<int> order(n);
    for (std::size_t i = 0; i < n; ++i) {
        order[i] = static_cast<int>(i);
    }
    if (n < 2 || n > 6) {
        return order;
    }
    auto const cost = [&](std::vector<int> const& o) {
        double sum = 0.0;
        for (std::size_t i = 0; i < n; ++i) {
            Vec3 const& a = from[i];
            Vec3 const& b = spots[static_cast<std::size_t>(o[i])].at;
            sum += std::hypot(a.x - b.x, a.y - b.y);
        }
        return sum;
    };
    std::vector<int> best = order;
    double bestCost = cost(order);
    while (std::next_permutation(order.begin(), order.end())) {
        double const c = cost(order);
        if (c < bestCost - 1e-6) {
            bestCost = c;
            best = order;
        }
    }
    return best;
}

WalkAlongStep StepWalkAlong(WalkAlongState& state, double gapUnits, int companions, bool linePlaying, double dt,
    WalkAlongSettings const& settings) {
    if (state.paused) {
        state.pausedS += dt;
        state.pausedTotalS += dt;
        if (gapUnits <= settings.resumeUnits || companions == 0) {
            state.paused = false;
            return WalkAlongStep::Resume;
        }
        if (settings.maxPauseS > 0.0 && state.pausedS >= settings.maxPauseS) {
            state.paused = false;
            state.gaveUp = true;
            return WalkAlongStep::Resume;
        }
        return WalkAlongStep::Nothing;
    }
    if (state.gaveUp || companions == 0 || gapUnits <= settings.pauseUnits) {
        state.waitingLine = false;
        return WalkAlongStep::Nothing;
    }
    if (linePlaying) {
        // A line is not cut off: the walk pauses at its end.
        bool const first = !state.waitingLine;
        state.waitingLine = true;
        return first ? WalkAlongStep::WaitLine : WalkAlongStep::Nothing;
    }
    state.waitingLine = false;
    state.paused = true;
    state.pausedS = 0.0;
    ++state.pauses;
    return WalkAlongStep::Pause;
}

bool OutOfReach(double flatUnits, double heightUnits, ReachLimits const& limits) {
    double const height = std::abs(heightUnits);
    return height > limits.heightUnits && height > limits.slope * std::max(0.0, flatUnits);
}

bool StepReach(ReachState& state, double flatUnits, double heightUnits, double heightMovedUnits, bool opening, double dt,
    ReachLimits const& limits) {
    if (!OutOfReach(flatUnits, heightUnits, limits)) {
        state = {};
        return false;
    }
    bool const still = dt > 0.0 && std::abs(heightMovedUnits) <= limits.restUnitsPerS * dt;
    state.restS = still ? state.restS + dt : 0.0;
    if (!opening && state.restS < limits.restS) {
        return false;
    }
    state = {};
    return true;
}

bool StepBlockedWalk(BlockedWalkState& state, bool paused, double gapUnits, bool pushedToward, double dt, double blockedS) {
    if (!paused) {
        state = {};
        return false;
    }
    if (state.nearestUnits < 0.0 || gapUnits < state.nearestUnits - 100.0) {
        state.nearestUnits = gapUnits;
        state.blockedS = 0.0;
    }
    // Slower than 20 units a second nearer: no way that way (the walk is 140).
    bool const nearer = state.lastUnits >= 0.0 && state.lastUnits - gapUnits > 20.0 * dt;
    state.lastUnits = gapUnits;
    if (pushedToward && !nearer) state.blockedS += dt;
    if (state.blockedS < blockedS) {
        return false;
    }
    state = {};
    return true;
}

bool PushesToward(double stickX, double stickY, double headYawDeg, Vec3 const& from, Vec3 const& to, double pushed) {
    double const magnitude = std::hypot(stickX, stickY);
    double const gx = to.x - from.x, gy = to.y - from.y;
    double const gap = std::hypot(gx, gy);
    if (magnitude <= pushed || gap < 1.0) {
        return false;
    }
    double const yaw = headYawDeg * 3.14159265358979323846 / 180.0;
    double const dx = std::cos(yaw) * stickY - std::sin(yaw) * stickX;
    double const dy = std::sin(yaw) * stickY + std::cos(yaw) * stickX;
    return (dx * gx + dy * gy) / (magnitude * gap) >= 0.5;
}

bool IsSetPiece(std::string_view name) {
    // tools/conversation-scan.py --list framed, over the game's packages (2026-11-06).
    // tools/conversation-scan.py --set-pieces (research/59 "Marking the rest", 2026-11-09): framed, or Shepard walked by the game.
    // Since 2026-11-10 (research/69 "Set pieces in the world") without the six framed conversations that were played in first
    // person and had a place for the player (the scan's SEEN_IN_WORLD: the council hearing, the comm room with Anderson and
    // Nihlus, the approach to Ilos, the archive door, Wrex at Fist's): their cameras were all that was authored.
    // Since 2026-11-11 without Kirrahe's camp (the scan's STAGED_IN_WORLD: the owner wants it in first person, a staged scene).
    // Since 2026-11-16 without the dancer's seat at Chora's Den (the scan's SEATED_IN_WORLD: IsSeatedScene).
    static constexpr std::string_view kSetPieces[] = {
        "end90_council_alive", "end90_council_dead", "end90_saren", "jug70_sovereign", "nor20_empty_locker",
        "nor20_ilos_open", "nor20_leaving_oculon", "nor20_start_kaidan", "nor20_start_liara", "prc1_cutscene_discovered",
        "prc1_human_console", "sta60_scenicview", "war30_trig_01_entry",
    };
    std::string const key = ConversationKey(name);
    return std::find(std::begin(kSetPieces), std::end(kSetPieces), key) != std::end(kSetPieces);
}

namespace {
#include "core/vr/ConversationPresence.inc"
} // namespace

bool NoPlaceForPlayer(std::string_view name, int game) {
    std::string const key = ConversationKey(name);
    if (game == 2) return std::binary_search(std::begin(kNoPlaceLe2), std::end(kNoPlaceLe2), std::string_view(key));
    if (game == 3) return std::binary_search(std::begin(kNoPlaceLe3), std::end(kNoPlaceLe3), std::string_view(key));
    return false;
}

namespace {
struct ActedOnMatinee {
    int game;
    std::string_view package;
    std::string_view matinee;
};
struct ActedOnLine {
    int game;
    std::string_view conversation;
    int entry;  // an m_EntryList index, or -1
    int reply;  // an m_ReplyList index, or -1 (both -1: the line's node is not known)
};
#include "core/vr/ActedOnTable.inc"

bool EndsWithText(std::string_view text, std::string_view end) {
    return end.size() <= text.size() && SameText(text.substr(text.size() - end.size()), end);
}

// The table's rows of one conversation (the rows are sorted by game, then conversation).
std::span<ActedOnLine const> ActedOnRows(std::string_view name, int game) {
    std::string const key = ConversationKey(name);
    if (key.empty()) return {};
    auto const less = [](ActedOnLine const& a, ActedOnLine const& b) {
        return a.game != b.game ? a.game < b.game : a.conversation < b.conversation;
    };
    ActedOnLine const probe{game, key, -1, -1};
    auto const [first, last] = std::equal_range(std::begin(kActedOnLines), std::end(kActedOnLines), probe, less);
    return {first, last};
}
} // namespace

bool ActedOnWhole(std::string_view name, int game) {
    for (ActedOnLine const& row : ActedOnRows(name, game)) {
        if (row.entry < 0 && row.reply < 0) return true;
    }
    return false;
}

bool ActedOnLineAt(std::string_view name, int game, int entry, int reply) {
    if (entry < 0 && reply < 0) return false;
    for (ActedOnLine const& row : ActedOnRows(name, game)) {
        if ((entry >= 0 && row.entry == entry) || (reply >= 0 && row.reply == reply)) return true;
    }
    return false;
}

bool OthersActOnPlayer(std::string_view name, int game) {
    std::span<std::string_view const> keys;
    if (game == 1) keys = kActedOnConversationsLe1;
    if (game == 2) keys = kActedOnConversationsLe2;
    if (game == 3) keys = kActedOnConversationsLe3;
    std::string const key = ConversationKey(name);
    return !key.empty() && std::binary_search(keys.begin(), keys.end(), std::string_view(key));
}

bool MatineeActsOnPlayer(std::string_view objectPath, int game) {
    for (ActedOnMatinee const& row : kActedOnMatinees) {
        if (row.game != game || row.matinee.empty() || !EndsWithText(objectPath, row.matinee)) continue;
        std::string_view const before = objectPath.substr(0, objectPath.size() - row.matinee.size());
        if (before.empty() || before.back() != '.') continue;
        std::string_view const head = before.substr(0, before.size() - 1);
        if (!EndsWithText(head, row.package)) continue;
        // The package is a whole name ("X BioD_A.TheWorld..." or "BioD_A.TheWorld..."), not the end of a longer one.
        std::size_t const at = head.size() - row.package.size();
        if (at != 0 && head[at - 1] != ' ' && head[at - 1] != '.') continue;
        return true;
    }
    return false;
}

Presence PresenceAtOpening(PresenceFacts const& facts, double absentUnits, double sightUnits) {
    if (facts.shepardHidden) return Presence::ShepardHidden;
    bool const inSight = facts.ownerInSight && !(sightUnits > 0.0 && facts.ownerUnits > sightUnits);
    if (absentUnits > 0.0 && facts.ownerUnits > absentUnits && !inSight) return Presence::ShepardAbsent;
    if (facts.others > 0 && facts.othersHidden >= facts.others) return Presence::OthersHidden;
    return Presence::Here;
}

bool OverheardHere(PresenceFacts const& facts, double absentUnits, double sightUnits) {
    if (PresenceAtOpening(facts, absentUnits, sightUnits) != Presence::Here) return false;
    if (facts.others == 0) return true;  // voices only: a recording, an intercom, an announcer (nobody to see elsewhere)
    return absentUnits > 0.0 && facts.nearestShownUnits >= 0.0 && facts.nearestShownUnits <= absentUnits && facts.nearestShownInSight;
}

char const* Name(Presence presence) {
    switch (presence) {
    case Presence::Here: return "a place for the player";
    case Presence::ShepardHidden: return "Shepard's pawn is hidden";
    case Presence::ShepardAbsent: return "Shepard is far from the owner and out of its sight";
    case Presence::OthersHidden: return "everyone of the scene but Shepard is hidden";
    }
    return "?";
}

bool IsSeatedScene(std::string_view name) {
    // The scan's SEATED_IN_WORLD (tools/conversation-scan.py). The dancer's seat at Chora's Den: the game fades, sits Shepard in
    // front of the dancer (a gesture track) and lets him get up again.
    static constexpr std::string_view kSeated[] = {
        "sta60_stripperseat",
    };
    std::string const key = ConversationKey(name);
    return std::find(std::begin(kSeated), std::end(kSeated), key) != std::end(kSeated);
}

std::string ConversationKey(std::string_view name) {
    std::string key;
    std::size_t const dot = name.rfind('.');
    std::size_t const space = name.rfind(' ');
    std::size_t start = 0;
    if (dot != std::string_view::npos) {
        start = dot + 1;
    } else if (space != std::string_view::npos) {
        start = space + 1;
    }
    for (char c : name.substr(start)) {
        key.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    }
    for (std::string_view suffix : {std::string_view("_dlg"), std::string_view("_d")}) {
        if (key.size() > suffix.size() && key.compare(key.size() - suffix.size(), suffix.size(), suffix) == 0) {
            key.resize(key.size() - suffix.size());
            break;
        }
    }
    return key;
}

namespace {
struct FlowRow {
    std::string_view name;
    int offset;  // into kFlowEntries
    int count;
};
// tools/conversation-scan.py --flow-list over the game's packages (2026-11-09; research/59 "Flowing conversations"): per
// conversation a level's script starts, the entries of its chain starts (plays that can never reach a wheel) that no
// conversation start reaches and that the game left ordinary; chain starts behind an unconditional start are left out (the game
// takes the first start whose conditional holds, so they never play), as are set pieces, transmissions and the narration under
// the game's own screens (the character creation, the tutorial popups, the news terminals), and chains that apply plot effects
// after their first line (a state transition or a Kismet node event on a later entry or reply: research/69 item 1; an ambient
// conversation can be cut short, and the lines it never reaches never apply theirs). Generated, never typed.
constexpr int kFlowEntries[] = {
    67,  // cha00_asari_liara
    1, 2, 4, 5,  // combat_banter_00
    2, 3,  // ice20_giannaparasini
    1, 2, 39, 40, 41, 42,  // ice20_inamorda
    1,  // ice50_amb_announcements
    10, 15,  // ice50_trig13_salarian_suicide
    0,  // ice50_trig22_juleth_ambush
    2, 3,  // ice60_ambient_barricade_2
    2, 3,  // ice60_ambient_guard_1
    2, 3,  // ice60_ambient_guard_2
    5, 6,  // ice60_ambient_scientist_1
    5, 6,  // ice60_ambient_scientist_2
    6, 9, 10,  // ice60_ambient_scientist_3
    5, 6,  // ice60_ambient_scientist_4
    0, 1,  // ice60_trig12_olar_execution
    8,  // jug20_amb_ashley
    7,  // jug20_amb_garrus
    1,  // jug20_amb_kaidan
    1,  // jug20_amb_liara
    8,  // jug20_amb_tali
    3, 4, 5, 6, 7, 9, 10, 11, 12, 13, 15, 16, 17, 19, 20, 21, 22, 23,  // jug20_trigger
    26,  // jug70_sal_prisoner
    31, 32, 35, 38, 39, 42, 52, 55,  // jug70_trigger
    0, 1, 2, 3, 4, 5, 6, 7, 34, 35, 36, 37, 38, 39, 40, 41, 42, 43, 44, 45, 46,  // jug80_saren
    10, 15, 19, 20,  // jug80_trigger
    21, 22,  // lav70_asariscientist
    0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15,  // los30_security_system_done
    5, 6, 7, 8, 9,  // los30_trig_a
    6,  // los40_trig_c
    1, 2, 3,  // nor10_ambient_01
    0, 1, 2,  // nor10_engineer
    0,  // nor10_joker
    9, 10,  // nor10_landing_bay
    1, 3, 4,  // prc1_human_radio
    72, 73,  // prc1_surveyor_wrapup
    0,  // prc1_trig_batarians
    1, 2, 3,  // prc1_trig_main_facility_radio
    0,  // pro10_m_scientist02
    0, 1,  // pro20_powell
    0, 1,  // sp108_diplomat
    0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18,  // sp114_triggers
    16,  // sp119_major_kyle
    0,  // sta00_cab
    1, 4,  // sta20_asari_employee03
    0,  // sta20_chorban_triggers
    35, 36, 37, 89, 90, 91, 92, 93, 94,  // sta20_human_ambassador_enter
    3, 7,  // sta30_banter_01
    0, 1,  // sta30_chellik
    1, 4,  // sta60_schells
    0, 1,  // sta70_garrus
    1,  // unc_banter_00
    1, 9,  // war20_ambientbunker01
    1, 2, 5, 10, 11, 19, 24,  // war20_ambientmain02
    1, 2, 4, 5, 6,  // war20_arceliasilvamartinez
    1, 2, 3, 4, 6, 7, 9, 23, 24, 25, 26, 27,  // war20_calanthablake
    2, 3, 4, 5, 7, 8, 9, 10, 52, 53, 54, 55,  // war20_davinandersson
    0, 1, 2, 3, 4,  // war20_faizhou
    28, 29, 30, 31,  // war20_inoste_merchant
    6, 23, 24, 25,  // war20_machadoyle
    10,  // war40_ambrefugee_female01
    10,  // war40_ambrefugee_male01
    10,  // war40_ambrefugee_male03
    12,  // war50_claw01
    15, 17, 18, 20, 22, 72, 73, 74, 75, 76, 77, 78, 79, 80,  // war50_lizbeth
};
constexpr FlowRow kFlowRows[] = {
    {"cha00_asari_liara", 0, 1},
    {"combat_banter_00", 1, 4},
    {"ice20_giannaparasini", 5, 2},
    {"ice20_inamorda", 7, 6},
    {"ice50_amb_announcements", 13, 1},
    {"ice50_trig13_salarian_suicide", 14, 2},
    {"ice50_trig22_juleth_ambush", 16, 1},
    {"ice60_ambient_barricade_2", 17, 2},
    {"ice60_ambient_guard_1", 19, 2},
    {"ice60_ambient_guard_2", 21, 2},
    {"ice60_ambient_scientist_1", 23, 2},
    {"ice60_ambient_scientist_2", 25, 2},
    {"ice60_ambient_scientist_3", 27, 3},
    {"ice60_ambient_scientist_4", 30, 2},
    {"ice60_trig12_olar_execution", 32, 2},
    {"jug20_amb_ashley", 34, 1},
    {"jug20_amb_garrus", 35, 1},
    {"jug20_amb_kaidan", 36, 1},
    {"jug20_amb_liara", 37, 1},
    {"jug20_amb_tali", 38, 1},
    {"jug20_trigger", 39, 18},
    {"jug70_sal_prisoner", 57, 1},
    {"jug70_trigger", 58, 8},
    {"jug80_saren", 66, 21},
    {"jug80_trigger", 87, 4},
    {"lav70_asariscientist", 91, 2},
    {"los30_security_system_done", 93, 16},
    {"los30_trig_a", 109, 5},
    {"los40_trig_c", 114, 1},
    {"nor10_ambient_01", 115, 3},
    {"nor10_engineer", 118, 3},
    {"nor10_joker", 121, 1},
    {"nor10_landing_bay", 122, 2},
    {"prc1_human_radio", 124, 3},
    {"prc1_surveyor_wrapup", 127, 2},
    {"prc1_trig_batarians", 129, 1},
    {"prc1_trig_main_facility_radio", 130, 3},
    {"pro10_m_scientist02", 133, 1},
    {"pro20_powell", 134, 2},
    {"sp108_diplomat", 136, 2},
    {"sp114_triggers", 138, 19},
    {"sp119_major_kyle", 157, 1},
    {"sta00_cab", 158, 1},
    {"sta20_asari_employee03", 159, 2},
    {"sta20_chorban_triggers", 161, 1},
    {"sta20_human_ambassador_enter", 162, 9},
    {"sta30_banter_01", 171, 2},
    {"sta30_chellik", 173, 2},
    {"sta60_schells", 175, 2},
    {"sta70_garrus", 177, 2},
    {"unc_banter_00", 179, 1},
    {"war20_ambientbunker01", 180, 2},
    {"war20_ambientmain02", 182, 7},
    {"war20_arceliasilvamartinez", 189, 5},
    {"war20_calanthablake", 194, 12},
    {"war20_davinandersson", 206, 12},
    {"war20_faizhou", 218, 5},
    {"war20_inoste_merchant", 223, 4},
    {"war20_machadoyle", 227, 4},
    {"war40_ambrefugee_female01", 231, 1},
    {"war40_ambrefugee_male01", 232, 1},
    {"war40_ambrefugee_male03", 233, 1},
    {"war50_claw01", 234, 1},
    {"war50_lizbeth", 235, 14},
};
} // namespace

std::span<int const> FlowEntries(std::string_view name) {
    std::string const key = ConversationKey(name);
    for (FlowRow const& row : kFlowRows) {
        if (row.name == key) {
            return {kFlowEntries + row.offset, static_cast<std::size_t>(row.count)};
        }
    }
    return {};
}

PlayerStep StepPlayer(Vec3 const& place, Vec3 const& anchor, double leashUnits, double stickX, double stickY, double headYawDeg,
    double speedUnitsPerS, double dtS) {
    PlayerStep out;
    out.place = place;
    constexpr double kDeadZone = 0.15;
    double const magnitude = std::hypot(stickX, stickY);
    if (magnitude < kDeadZone || dtS <= 0.0 || speedUnitsPerS <= 0.0) {
        return out;
    }
    // The stick's deflection past the dead zone, up to 1: a gentle push walks slowly.
    double const scale = std::min(1.0, (magnitude - kDeadZone) / (1.0 - kDeadZone)) / magnitude;
    double const yaw = headYawDeg * 3.14159265358979323846 / 180.0;
    // Unreal: forward (cos, sin), right (-sin, cos) in the X-Y plane.
    double const dx = (std::cos(yaw) * stickY - std::sin(yaw) * stickX) * scale;
    double const dy = (std::sin(yaw) * stickY + std::cos(yaw) * stickX) * scale;
    double const step = speedUnitsPerS * dtS;
    Vec3 next{place.x + dx * step, place.y + dy * step, place.z};
    double const before = std::hypot(place.x - anchor.x, place.y - anchor.y);
    double const after = std::hypot(next.x - anchor.x, next.y - anchor.y);
    if (leashUnits > 0.0 && after > leashUnits) {
        if (before > leashUnits) {
            if (after >= before) {
                return out;  // outside already (the anchor moved): only a step nearer is taken, as it is
            }
        } else {
            // Slide along the circle: the step's part along the tangent stays, the part outward is dropped.
            double const ox = next.x - anchor.x, oy = next.y - anchor.y;
            next.x = anchor.x + ox / after * leashUnits;
            next.y = anchor.y + oy / after * leashUnits;
            out.atLeash = true;
        }
    }
    if (std::hypot(next.x - place.x, next.y - place.y) < 1e-6) {
        out.atLeash = leashUnits > 0.0;
        return out;
    }
    out.place = next;
    out.moved = true;
    return out;
}

double LeashReaching(double leashUnits, Vec3 const& anchor, std::span<Vec3 const> people, double nearUnits, double maxUnits) {
    if (leashUnits <= 0.0) {
        return leashUnits;
    }
    double reach = leashUnits;
    for (Vec3 const& p : people) {
        reach = std::max(reach, std::hypot(p.x - anchor.x, p.y - anchor.y) - nearUnits);
    }
    return std::max(leashUnits, std::min(reach, maxUnits));
}

namespace {
std::string LowerAscii(std::string_view s) {
    std::string out(s);
    for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}
} // namespace

bool IsRomanceConversation(std::string_view name, int game) {
    if (game != 1) return false;
    // Any form ConversationKey takes: the game hands the full name ("cha00_humanfemale_ashley_d.cha00_humanfemale_ashley_dlg";
    // the bare one never matched in the game, 2026-12-03, the owner's first ride went to the screen).
    std::string const n = ConversationKey(name);
    return n == "cha00_humanfemale_ashley" || n == "cha00_asari_liara" || n == "cha00_humanmale_kaidan";
}

bool IsRomanceMatinee(std::string_view path, int game) {
    return game == 1 && LowerAscii(path).find("animcutscene_rom_") != std::string::npos;
}

bool IsRideStandIn(std::string_view tag, int game) {
    if (game != 1) return false;
    std::string const t = LowerAscii(tag);
    return t == "human_male_naked" || t == "human_female_naked";
}

Vec3 RideEye(Vec3 const& headBone, double yawDeg, double aheadUnits, double upUnits) {
    double const yaw = yawDeg * 3.14159265358979323846 / 180.0;
    return {headBone.x + std::cos(yaw) * aheadUnits, headBone.y + std::sin(yaw) * aheadUnits, headBone.z + upUnits};
}

Vec3 ToYawFrame(Vec3 const& world, double yawDeg) {
    double const yaw = yawDeg * 3.14159265358979323846 / 180.0;
    double const c = std::cos(yaw), s = std::sin(yaw);
    return {world.x * c + world.y * s, -world.x * s + world.y * c, world.z};
}

Vec3 FromYawFrame(Vec3 const& local, double yawDeg) {
    double const yaw = yawDeg * 3.14159265358979323846 / 180.0;
    double const c = std::cos(yaw), s = std::sin(yaw);
    return {local.x * c - local.y * s, local.x * s + local.y * c, local.z};
}

Vec3 RideHold(Vec3 const& eye, Vec3 const& eyesLocal, double yawDeg) {
    Vec3 const off = FromYawFrame(eyesLocal, yawDeg);
    return {eye.x - off.x, eye.y - off.y, eye.z - off.z};
}

std::optional<double> RideFaceYawDeg(Vec3 const& face, double steepDeg) {
    double const level = std::hypot(face.x, face.y);
    double const length = std::hypot(level, face.z);
    if (!(length > 1e-9)) return std::nullopt;
    double const pitchDeg = std::atan2(std::abs(face.z), level) * 180.0 / 3.14159265358979323846;
    if (pitchDeg > steepDeg) return std::nullopt;
    return std::atan2(face.y, face.x) * 180.0 / 3.14159265358979323846;
}

Vec3 RideEyeAlong(Vec3 const& headBone, Vec3 const& face, double aheadUnits, double upUnits) {
    double const length = std::sqrt(face.x * face.x + face.y * face.y + face.z * face.z);
    double const k = length > 1e-9 ? aheadUnits / length : 0.0;
    return {headBone.x + face.x * k, headBone.y + face.y * k, headBone.z + face.z * k + upUnits};
}

NewcomerRule ParseNewcomerRule(std::string_view text, NewcomerRule fallback) {
    std::string lower;
    for (char const c : text) {
        if (!std::isspace(static_cast<unsigned char>(c))) {
            lower.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
        }
    }
    if (lower == "hold" || lower == "2") return NewcomerRule::Hold;
    if (lower == "refuse" || lower == "1") return NewcomerRule::Refuse;
    if (lower == "through" || lower == "off" || lower == "0") return NewcomerRule::Through;
    return fallback;
}

char const* Name(NewcomerRule rule) {
    return rule == NewcomerRule::Hold ? "hold" : rule == NewcomerRule::Refuse ? "refuse" : "through";
}

NewcomerRule DecideNewcomer(NewcomerFacts const& facts, NewcomerRule scenes) {
    if (!facts.sceneOurs || facts.same || scenes == NewcomerRule::Through) {
        return NewcomerRule::Through;
    }
    if (facts.gameBark) {
        return NewcomerRule::Refuse;  // as the game refuses it during the conversation the scene was authored as
    }
    if (scenes == NewcomerRule::Hold) {
        return facts.hasStartAction ? NewcomerRule::Hold : NewcomerRule::Through;  // nothing to fire again: not lost by us
    }
    return NewcomerRule::Refuse;
}

OpeningRule ParseOpeningRule(std::string_view text, OpeningRule fallback) {
    std::string lower;
    for (char const c : text) {
        if (!std::isspace(static_cast<unsigned char>(c))) {
            lower.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
        }
    }
    if (lower == "auto") return OpeningRule::Auto;
    if (lower == "keep") return OpeningRule::Keep;
    if (lower == "accept") return OpeningRule::Accept;
    return fallback;
}

char const* Name(OpeningRule rule) {
    return rule == OpeningRule::Auto ? "auto" : rule == OpeningRule::Keep ? "keep" : "accept";
}

char const* Name(Opening opening) {
    return opening == Opening::Stay ? "stay" : opening == Opening::WalkIn ? "walk in" : "cut";
}

Opening DecideOpening(OpeningFacts const& facts, OpeningRule rule, OpeningLimits const& limits) {
    if (rule == OpeningRule::Accept) {
        return Opening::Cut;
    }
    if (rule == OpeningRule::Keep) {
        return Opening::Stay;
    }
    // Without a place to stay at, without a body, or with the people in view rearranged, it is another composition.
    if (!facts.known || facts.shepardHidden || facts.peopleMovedUnits > limits.peopleMaxUnits) {
        return Opening::Cut;
    }
    if (facts.markUnits <= limits.stayUnits && std::abs(facts.riseUnits) <= limits.stayUnits) {
        return Opening::Stay;
    }
    // Over no floor with nobody of the scene near: where the scene parks him out of its camera, no place for the player.
    // The scene's people standing there at that height stand on something: a floor (ME3's elevator halls are a set no trace meets).
    bool const floor = facts.floorAtMark || facts.peopleNearMark > 0;
    if (!floor && facts.peopleNearMark == 0) {
        return Opening::Stay;
    }
    // The game's own fade to black moved him: the player goes with him under it (the owner, 2026-11-13).
    if (facts.coveredByBlack) {
        return Opening::Cut;
    }
    if (facts.markUnits <= limits.walkMaxUnits && std::abs(facts.riseUnits) <= limits.riseMaxUnits && facts.sightToMark && floor &&
        !facts.wayGuarded) {
        return Opening::WalkIn;
    }
    return Opening::Cut;
}

std::uint64_t StepWantRest(WantRest& rest, Vec3 const& want, std::uint64_t nowMs, double sameUnits) {
    double const dx = want.x - rest.anchor.x, dy = want.y - rest.anchor.y, dz = want.z - rest.anchor.z;
    if (!rest.have || std::sqrt(dx * dx + dy * dy + dz * dz) > sameUnits) {
        rest.have = true;
        rest.anchor = want;
        rest.sinceMs = nowMs;
    }
    return nowMs >= rest.sinceMs ? nowMs - rest.sinceMs : 0;
}

AttentionStep StepAttention(AttentionState& state, double bodyYawDeg, std::optional<double> bearingDeg, double dtS, AttentionLimits const& limits) {
    AttentionStep step;
    if (!bearingDeg) {
        state = {};
        return step;
    }
    double const off = Wrap180(*bearingDeg - bodyYawDeg);
    double const comfort = std::max(0.0, limits.comfortDeg);
    double const settle = std::clamp(limits.settleDeg, 0.0, comfort);
    step.offDeg = off;
    if (state.turning) {
        if (std::abs(off) <= settle + 0.5) {
            state = {};
            return step;
        }
    } else if (std::abs(off) > comfort) {
        state.outsideS += std::max(0.0, dtS);
        if (state.outsideS >= limits.dwellS) {
            state.turning = true;
            step.began = true;
        }
    } else {
        state.outsideS = 0.0;
    }
    if (state.turning) {
        step.turning = true;
        step.goalYawDeg = Wrap180(*bearingDeg - (off > 0.0 ? settle : -settle));
    }
    return step;
}

double TurnStepDeg(double diffDeg, double dtS, double rateDegPerS) {
    double const rate = std::clamp(std::abs(diffDeg) * 2.0, rateDegPerS * 0.2, rateDegPerS);
    double const step = rate * std::max(0.0, dtS);
    return std::clamp(diffDeg, -step, step);
}

TurnRule ParseTurnRule(std::string_view text, TurnRule fallback) {
    std::string lower;
    for (char const c : text) {
        if (c != ' ' && c != '\t') {
            lower.push_back(static_cast<char>(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c));
        }
    }
    if (lower == "roles" || lower == "role" || lower == "parts") return TurnRule::Roles;
    if (lower == "look" || lower == "lookat" || lower == "attention") return TurnRule::Look;
    if (lower == "always" || lower == "pivot") return TurnRule::Always;
    if (lower == "off" || lower == "0" || lower == "game") return TurnRule::Off;
    return fallback;
}

char const* Name(Role role) {
    return role == Role::Speaker ? "speaker" : role == Role::Addressed ? "spoken to" : "bystander";
}

Role RoleOf(std::uint64_t who, std::uint64_t speaker, std::uint64_t listener) {
    if (who != 0 && who == speaker) {
        return Role::Speaker;
    }
    if (who != 0 && who == listener) {
        return Role::Addressed;
    }
    return Role::Bystander;
}

std::uint64_t PartnerOf(std::uint64_t who, std::uint64_t speaker, std::uint64_t listener) {
    if (who == 0 || speaker == 0) {
        return 0;
    }
    std::uint64_t const partner = who == speaker ? listener : speaker;
    return partner == who ? 0 : partner;
}

RoleAttention AttendAs(RoleState& state, Role role, std::uint64_t who, std::optional<double> partnerOffDeg, bool bodyCanTurn,
    RoleLimits const& limits) {
    RoleAttention out;
    if (!partnerOffDeg) {
        state.glancing = false;
        return out;
    }
    double const off = std::abs(Wrap180(*partnerOffDeg));
    if (role != Role::Bystander) {
        state.glancing = false;
        out.bodyMayTurn = bodyCanTurn;
        out.look = bodyCanTurn || off <= limits.pairReachDeg;
        out.delayS = std::max(0.0, limits.pairDelayS);
        return out;
    }
    double const enter = std::max(0.0, limits.glanceDeg);
    double const keep = std::max(enter, limits.glanceKeepDeg);
    state.glancing = off <= (state.glancing ? keep : enter);
    out.look = state.glancing;
    // Not in unison: each bystander by who they are (a few bits of the id, spread over bystanderSpreadS).
    std::uint64_t const mixed = (who ^ (who >> 17)) * 0x9E3779B97F4A7C15ull;
    double const share = static_cast<double>((mixed >> 40) & 0xFF) / 255.0;
    out.delayS = std::max(0.0, limits.bystanderDelayS) + std::max(0.0, limits.bystanderSpreadS) * share;
    return out;
}

double HeadShortDeg(double offDeg, std::span<LookLink const> links) {
    double left = std::abs(Wrap180(offDeg));
    for (LookLink const& link : links) {
        left -= std::clamp(link.strength, 0.0, 1.0) * std::min(left, std::max(0.0, link.limitDeg));
    }
    return left;
}

double StrongerLink(double strength, double gain) {
    double const s = std::clamp(strength, 0.0, 1.0);
    return s + (1.0 - s) * std::clamp(gain, 0.0, 1.0);
}

VoiceAt PlaceVoice(VoiceState& state, Vec3 const& listener, Vec3 const& head, VoiceLimits const& limits) {
    VoiceAt out;
    Vec3 const to{head.x - listener.x, head.y - listener.y, head.z - listener.z};
    double const d = std::hypot(to.x, to.y, to.z);
    out.distanceUnits = d;
    if (!std::isfinite(d)) {
        state.placed = false;
        return out;
    }
    double const keep = std::max(limits.withinUnits, limits.keepUnits);
    state.placed = d <= (state.placed ? keep : limits.withinUnits);
    out.placed = state.placed;
    if (!out.placed) {
        return out;
    }
    out.at = head;
    double const full = std::max(1.0, limits.nearUnits);
    if (d > full && limits.falloffDb > 0.0) {
        double const quieter = std::min(limits.falloffDb * std::log2(d / full), std::max(0.0, limits.floorDb));
        out.gain = std::pow(10.0, -quieter / 20.0);
    }
    return out;
}

bool StickWalks(StickLatch& latch, bool wheelUp, double magnitude, double releasedBelow) {
    if (wheelUp) {
        latch.held = true;
        return false;
    }
    if (latch.held) {
        if (magnitude < releasedBelow) {
            latch.held = false;
        }
        return false;
    }
    return true;
}

char const* Name(WalkHold hold) {
    switch (hold) {
    case WalkHold::None: return "none";
    case WalkHold::Wheel: return "the wheel is up";
    case WalkHold::Latched: return "the stick that picked or crossed a cut is still out";
    case WalkHold::Seat: return "seated";
    case WalkHold::Black: return "the game's black or a dip";
    case WalkHold::Ride: return "what he stands on moves";
    case WalkHold::Action: return "a scene action has his hands";
    }
    return "?";
}

WalkDecision DecideWalk(StickLatch& latch, WalkFacts const& facts) {
    constexpr double kReleasedBelow = 0.25;
    WalkDecision out;
    // A cut with the stick still out (ME1's 2026-11-13 rule: pushed through the cut, the stick walked the player 4 m off his mark).
    if (facts.cut && facts.magnitude >= kReleasedBelow) latch.held = true;
    // The wheel up keeps the stick, and the stick that picked (or crossed a cut) walks only once let go.
    if (!StickWalks(latch, facts.wheelUp, facts.magnitude, kReleasedBelow)) {
        out.hold = facts.wheelUp ? WalkHold::Wheel : WalkHold::Latched;
        return out;
    }
    if (facts.seated) out.hold = WalkHold::Seat;
    else if (facts.black) out.hold = WalkHold::Black;
    else if (facts.riding) out.hold = WalkHold::Ride;
    else if (facts.action) out.hold = WalkHold::Action;
    out.walks = out.hold == WalkHold::None;
    return out;
}

Vec3 FollowSceneWalk(CircleFollow& state, Vec3 const& start, std::optional<Vec3> const& sceneWants, double jumpUnits) {
    if (!state.have) {
        state.have = true;
        state.centre = start;
        state.followedUnits = 0.0;
        state.jumps = 0;
    }
    if (!sceneWants || !state.asked) {
        if (sceneWants) {
            state.last = *sceneWants;  // the first ask is where the walk begins
            state.asked = true;
        }
        return state.centre;
    }
    double const step = std::hypot(sceneWants->x - state.last.x, sceneWants->y - state.last.y);
    if (step > jumpUnits) {
        ++state.jumps;  // a place for a shot, a teleport: the circle stays
    } else if (step > 0.0) {
        state.centre.x += sceneWants->x - state.last.x;
        state.centre.y += sceneWants->y - state.last.y;
        state.centre.z = sceneWants->z;
        state.followedUnits += step;
    }
    state.last = *sceneWants;
    return state.centre;
}

Covered CoveredChanges(std::span<Seen const> before, std::span<Seen const> after, double movedUnits) {
    Covered covered;
    for (Seen const& was : before) {
        auto const now = std::find_if(after.begin(), after.end(), [&](Seen const& s) { return s.id == was.id; });
        if (now == after.end()) {
            ++covered.gone;
        } else if (std::hypot(now->at.x - was.at.x, now->at.y - was.at.y, now->at.z - was.at.z) > movedUnits) {
            ++covered.moved;
        }
    }
    for (Seen const& now : after) {
        if (std::none_of(before.begin(), before.end(), [&](Seen const& s) { return s.id == now.id; })) {
            ++covered.appeared;
        }
    }
    return covered;
}

double NearestChange(std::span<Seen const> before, std::span<Seen const> after, Vec3 const& eye, double movedUnits) {
    double nearest = std::numeric_limits<double>::infinity();
    auto const from = [&](Vec3 const& at) { return std::hypot(at.x - eye.x, at.y - eye.y, at.z - eye.z); };
    for (Seen const& was : before) {
        auto const now = std::find_if(after.begin(), after.end(), [&](Seen const& s) { return s.id == was.id; });
        if (now == after.end() || std::hypot(now->at.x - was.at.x, now->at.y - was.at.y, now->at.z - was.at.z) > movedUnits) {
            nearest = (std::min)(nearest, from(was.at));
            if (now != after.end()) {
                nearest = (std::min)(nearest, from(now->at));  // moved: where they stand now counts too
            }
        }
    }
    for (Seen const& now : after) {
        if (std::none_of(before.begin(), before.end(), [&](Seen const& s) { return s.id == now.id; })) {
            nearest = (std::min)(nearest, from(now.at));
        }
    }
    return nearest;
}

std::optional<Vec3> TrailTarget(std::span<Vec3 const> trail, Vec3 const& at, double aheadUnits) {
    if (trail.empty()) {
        return std::nullopt;
    }
    std::size_t nearest = 0;
    double best = -1.0;
    for (std::size_t i = 0; i < trail.size(); ++i) {
        double const d = std::hypot(trail[i].x - at.x, trail[i].y - at.y);
        if (best < 0.0 || d <= best) {  // (<=: of two equally near, the later one: never back along the trail)
            best = d;
            nearest = i;
        }
    }
    double along = 0.0;
    for (std::size_t i = nearest; i + 1 < trail.size(); ++i) {
        along += std::hypot(trail[i + 1].x - trail[i].x, trail[i + 1].y - trail[i].y);
        if (along >= aheadUnits) {
            return trail[i + 1];
        }
    }
    return std::nullopt;
}

WalkInWay DecideWalkIn(WalkInFacts const& facts, WalkInRule rule) {
    if (rule == WalkInRule::Body) {
        return WalkInWay::Body;
    }
    if (rule == WalkInRule::View) {
        return WalkInWay::View;
    }
    return facts.midMoment || facts.markBehindTrigger || facts.putRefused ? WalkInWay::View : WalkInWay::Body;
}

WalkInRule ParseWalkInRule(std::string_view text, WalkInRule fallback) {
    std::string lower;
    for (char const c : text) {
        if (c != ' ' && c != '\t') {
            lower.push_back(c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c);
        }
    }
    if (lower == "auto") return WalkInRule::Auto;
    if (lower == "body" || lower == "pawn") return WalkInRule::Body;
    if (lower == "view") return WalkInRule::View;
    return fallback;
}

char const* Name(WalkInWay way) {
    return way == WalkInWay::View ? "view" : "body";
}

Guide StepGuide(GuideState& state, bool wanted, bool stickUsed, bool progressed, double dtS, double patienceS, double blockedMaxS) {
    if (!wanted) {
        state = {};
        return Guide::Wait;
    }
    if (stickUsed) {
        state = {};  // his own walk: the wait starts again, and a guide that gave up may try once more after it
        return Guide::Wait;
    }
    if (patienceS < 0.0) {
        return Guide::Wait;
    }
    if (state.gaveUp) {
        return Guide::GaveUp;
    }
    double const dt = dtS > 0.0 ? dtS : 0.0;
    if (!state.guiding) {
        state.idleS += dt;
        if (state.idleS < patienceS) {
            return Guide::Wait;
        }
        state.guiding = true;
        state.blockedS = 0.0;
        return Guide::Walk;
    }
    state.blockedS = progressed ? 0.0 : state.blockedS + dt;
    if (state.blockedS > blockedMaxS) {
        state.guiding = false;
        state.gaveUp = true;
        return Guide::GaveUp;
    }
    return Guide::Walk;
}

char const* Name(MarkerNeed need) {
    switch (need) {
    case MarkerNeed::Waits: return "the scene waits for the player there";
    case MarkerNeed::BlackMove: return "the game's black screen would take the player there";
    case MarkerNeed::WalkEnd: return "Shepard's walk ends there";
    case MarkerNeed::Vantage: return "a place to watch the scene from";
    case MarkerNeed::None: break;
    }
    return "none";
}

bool VantageWanted(VantageWant const& want, OpeningLimits const& opening) {
    OpeningFacts const& f = want.facts;
    if (want.opening != Opening::Cut || want.held) return false;
    // Another composition stays a cut: no place known, no body, the people in view put elsewhere, the game's own black screen.
    if (!f.known || f.shepardHidden || f.peopleMovedUnits > opening.peopleMaxUnits || f.coveredByBlack) return false;
    return true;
}

std::vector<Vec3> VantageCandidates(Vec3 const& centre, Vec3 const& player, std::optional<double> ownerFacingDeg,
                                    VantageLimits const& limits) {
    constexpr double kDeg = 3.14159265358979323846 / 180.0;
    struct Scored {
        Vec3 at;
        double score;
    };
    std::vector<Scored> scored;
    int const rings = std::max(1, limits.rings);
    int const bearings = std::max(1, limits.bearings);
    for (int r = 0; r < rings; ++r) {
        double const radius = rings == 1 ? limits.nearUnits
                                         : limits.nearUnits + (limits.farUnits - limits.nearUnits) * r / static_cast<double>(rings - 1);
        for (int b = 0; b < bearings; ++b) {
            double const deg = 360.0 * b / bearings;
            Vec3 const at{centre.x + radius * std::cos(deg * kDeg), centre.y + radius * std::sin(deg * kDeg), centre.z};
            // The walk plus twice the ring's radius: on the player's side the near ring comes first, then the wider ones, before
            // any place round the far side of the group (the far ring's near side is the shortest walk but the poorest view).
            double score = std::hypot(at.x - player.x, at.y - player.y) + 2.0 * radius;
            if (ownerFacingDeg) {
                double off = std::fmod(std::abs(deg - *ownerFacingDeg), 360.0);
                if (off > 180.0) off = 360.0 - off;
                if (off > limits.behindDeg) score += limits.behindPenaltyUnits;
            }
            scored.push_back({at, score});
        }
    }
    std::stable_sort(scored.begin(), scored.end(), [](Scored const& a, Scored const& b) { return a.score < b.score; });
    std::vector<Vec3> out;
    out.reserve(scored.size());
    for (Scored const& s : scored) out.push_back(s.at);
    return out;
}

bool VantageValid(VantageProbe const& probe, Vec3 const& player, VantageLimits const& limits) {
    if (!probe.floor || !probe.sightToPeople || !probe.sightFromPlayer) return false;
    if (std::hypot(probe.at.x - player.x, probe.at.y - player.y) > limits.walkMaxUnits) return false;
    return std::abs(probe.at.z - player.z) <= limits.riseMaxUnits;
}

Marker StepMarker(MarkerState& state, MarkerFacts const& facts, double dtS, MarkerLimits const& limits) {
    MarkerNeed need = MarkerNeed::None;
    Vec3 at = state.at;
    if (facts.scene) {
        if (facts.waits) {
            need = MarkerNeed::Waits;
            at = *facts.waits;
        } else if (facts.blackMove) {
            need = MarkerNeed::BlackMove;
            at = *facts.blackMove;
        } else if (facts.walkEnd) {
            need = MarkerNeed::WalkEnd;
            at = *facts.walkEnd;
        } else if (facts.vantage) {
            need = MarkerNeed::Vantage;
            at = *facts.vantage;
        }
    }
    Marker out;
    if (need != MarkerNeed::None) {
        bool const moved = std::hypot(at.x - state.at.x, at.y - state.at.y) > limits.movedUnits;
        if (need != state.need || moved) {
            out.changed = true;
            state.need = need;
            state.at = at;
            state.stoodIn = false;
        } else {
            state.at = at;  // small moves follow (a walk's end the track refines)
        }
        double const away = std::hypot(facts.player.x - state.at.x, facts.player.y - state.at.y);
        if (away <= limits.inUnits) {
            state.stoodIn = true;
        } else if (state.stoodIn && away > limits.againUnits) {
            state.stoodIn = false;
        }
    } else if (state.need != MarkerNeed::None && state.alpha <= 0.0) {
        state.need = MarkerNeed::None;  // faded out after its need passed
        state.stoodIn = false;
    }
    bool const wanted = need != MarkerNeed::None && !state.stoodIn;
    double const step = std::max(0.0, dtS);
    state.alpha = wanted ? std::min(1.0, state.alpha + (limits.fadeInS > 0.0 ? step / limits.fadeInS : 1.0))
                         : std::max(0.0, state.alpha - (limits.fadeOutS > 0.0 ? step / limits.fadeOutS : 1.0));
    out.need = state.need;
    out.at = state.at;
    out.alpha = state.alpha;
    return out;
}

bool Armed(WaitTrigger const& t) {
    return t.enabled && t.maxTriggerCount > 0 && t.triggerCount < t.maxTriggerCount;
}

int WaitingTrigger(std::span<WaitTrigger const> triggers) {
    for (std::size_t i = 0; i < triggers.size(); ++i) {
        WaitTrigger const& t = triggers[i];
        if (Armed(t) && t.wantedInside && !t.shepardInside && !t.playerInside) return static_cast<int>(i);
    }
    return -1;
}

std::optional<double> FacingOnFoot(double heldYawDeg, double nowYawDeg, double toleranceDeg) {
    if (!std::isfinite(heldYawDeg) || !std::isfinite(nowYawDeg)) return std::nullopt;
    double const off = std::remainder(heldYawDeg - nowYawDeg, 360.0);
    if (std::abs(off) <= toleranceDeg) return std::nullopt;
    return std::remainder(heldYawDeg, 360.0);
}

double EyeHeightStep(EyeHeightFacts const& facts, EyeHeightLimits const& limits) {
    if (!(facts.eyeM >= limits.minEyeM && facts.eyeM <= limits.maxEyeM) || !std::isfinite(facts.floorZ) ||
        !std::isfinite(facts.drawnZ) || !(facts.unitsPerMeter > 0.0)) {
        return 0.0;
    }
    double const err = facts.floorZ + facts.eyeM * facts.unitsPerMeter - facts.drawnZ;
    if (std::abs(err) <= limits.deadbandUnits) return 0.0;
    double const rate = (facts.opening ? limits.openingRateMS : limits.rateMS) * facts.unitsPerMeter;
    double const most = rate * std::clamp(facts.dtS, 0.0, 0.1);
    return std::clamp(err, -most, most);
}

std::optional<double> AuditEyeM(std::optional<double> headsetEyeM, std::optional<double> shepardEyeM, double bodyScale) {
    if (headsetEyeM && *headsetEyeM >= 1.0 && *headsetEyeM <= 2.5) return headsetEyeM;  // (the fake headset's floor can read 0)
    if (shepardEyeM && *shepardEyeM > 0.0 && bodyScale > 0.0 && std::isfinite(*shepardEyeM * bodyScale)) return *shepardEyeM * bodyScale;
    return std::nullopt;
}

std::optional<EyeHeightVerdict> EyeHeightAuditStep(EyeHeightAudit& audit, double eyesZ, double floorZ, std::optional<double> expectedM,
    double unitsPerMeter, double dtS, double tripM, double tripS) {
    if (!expectedM || !(unitsPerMeter > 0.0) || !std::isfinite(eyesZ) || !std::isfinite(floorZ)) return std::nullopt;
    double const dt = std::max(0.0, dtS);
    EyeHeightVerdict v;
    v.offM = (eyesZ - floorZ) / unitsPerMeter - *expectedM;
    audit.checkedS += dt;
    if (std::abs(v.offM) > std::abs(audit.offMaxM)) audit.offMaxM = v.offM;
    if (std::abs(v.offM) >= tripM) {
        audit.offS += dt;
        v.trip = audit.offS >= tripS;
    }
    return v;
}

char const* Name(LookVerdict verdict) {
    switch (verdict) {
        case LookVerdict::Short: return "short";
        case LookVerdict::Settled: return "settled";
        case LookVerdict::Near: return "near";
        case LookVerdict::Slow: return "slow";
        case LookVerdict::Off: return "off";
        case LookVerdict::Drifted: return "drifted";
    }
    return "?";
}

LookVerdict JudgeLook(LookResult const& look, LookAuditLimits const& limits) {
    if (look.settleS >= 0.0) {
        if (look.driftS >= limits.aversionS) return LookVerdict::Drifted;
        bool const turned = look.fromDeg > limits.offDeg;  // (a start within offDeg had no turn to make)
        return turned && look.settleS > look.allowedS ? LookVerdict::Slow : LookVerdict::Settled;
    }
    if (look.durationS < look.allowedS) return LookVerdict::Short;
    if (look.awayS >= limits.driftS) return LookVerdict::Off;
    if (look.nearestDeg <= limits.offDeg) return LookVerdict::Near;
    double const progress = (look.fromDeg - look.nearestDeg) / std::max(look.fromDeg - limits.onDeg, 1e-3);
    return progress < limits.minProgress ? LookVerdict::Off : LookVerdict::Short;
}

namespace {

void EndLook(LookAudit& audit, LookAudit::Track& track, LookAuditLimits const& limits) {
    track.look.durationS = std::max(0.0, track.lastS - track.look.startS);
    track.look.open = false;
    track.look.verdict = JudgeLook(track.look, limits);
    if (audit.done.size() < limits.maxLooks) {
        audit.done.push_back(std::move(track.look));
    } else {
        ++audit.dropped;
    }
}

}  // namespace

void LookAuditSample(LookAudit& audit, double atS, std::span<LookSample const> people, LookAuditLimits const& limits) {
    // A gap (a cut's settle, a pause): every look ends at its last sample.
    if (audit.lastS >= 0.0 && atS - audit.lastS > limits.gapS) {
        for (LookAudit::Track& t : audit.open) EndLook(audit, t, limits);
        audit.open.clear();
    }
    std::vector<LookAudit::Track> kept;
    kept.reserve(audit.open.size());
    for (LookSample const& s : people) {
        auto const it = std::find_if(audit.open.begin(), audit.open.end(), [&](LookAudit::Track const& t) { return t.who == s.who; });
        if (!s.meant) {
            if (it != audit.open.end()) {
                EndLook(audit, *it, limits);
                audit.open.erase(it);
            }
            continue;
        }
        LookAudit::Track track;
        if (it != audit.open.end()) {
            track = std::move(*it);
            audit.open.erase(it);
        } else {
            if (!s.offDeg) continue;  // a look begins at its first sample with a face
            track.who = s.who;
            track.look.who = s.name;
            track.look.startS = atS;
            track.look.fromDeg = *s.offDeg;
            track.look.allowedS = limits.graceS + std::max(0.0, *s.offDeg - limits.onDeg) / std::max(limits.turnDegPerS, 1e-3);
            track.lastS = atS;
        }
        double const step = std::max(0.0, atS - track.lastS);
        if (s.offDeg) {
            double const off = *s.offDeg;
            track.look.nearestDeg = std::min(track.look.nearestDeg, off);
            if (off <= limits.onDeg) {
                if (track.onSinceS < 0.0) track.onSinceS = atS;
                if (track.look.settleS < 0.0 && atS - track.onSinceS >= limits.settleHoldS - 1e-9) {
                    track.look.settleS = track.onSinceS - track.look.startS;
                }
            } else {
                track.onSinceS = -1.0;
            }
            if (track.look.settleS >= 0.0) {
                if (off > limits.offDeg) {
                    track.driftRunS += step;
                    track.look.driftS = std::max(track.look.driftS, track.driftRunS);
                    track.look.driftMaxDeg = std::max(track.look.driftMaxDeg, off);
                } else {
                    track.driftRunS = 0.0;
                }
            } else if (atS - track.look.startS > track.look.allowedS) {  // past its turn's time, not on the eyes
                track.awayRunS = off > limits.offDeg ? track.awayRunS + step : 0.0;
                track.look.awayS = std::max(track.look.awayS, track.awayRunS);
            }
        }
        track.lastS = atS;
        kept.push_back(std::move(track));
    }
    // Anyone not in this sample (hidden, gone, left the scene's people): their look ends.
    for (LookAudit::Track& t : audit.open) EndLook(audit, t, limits);
    audit.open = std::move(kept);
    audit.lastS = atS;
}

std::vector<LookResult> LookAuditLooks(LookAudit const& audit, LookAuditLimits const& limits) {
    std::vector<LookResult> out = audit.done;
    for (LookAudit::Track const& t : audit.open) {
        LookResult r = t.look;
        r.durationS = std::max(0.0, t.lastS - r.startS);
        r.open = true;
        r.verdict = JudgeLook(r, limits);
        out.push_back(std::move(r));
    }
    std::stable_sort(out.begin(), out.end(), [](LookResult const& a, LookResult const& b) { return a.startS < b.startS; });
    return out;
}

std::string LookAuditJson(LookAudit const& audit, LookAuditLimits const& limits) {
    std::vector<LookResult> const looks = LookAuditLooks(audit, limits);
    int count[6] = {};
    std::string list;
    for (LookResult const& l : looks) {
        ++count[static_cast<int>(l.verdict)];
        std::string who;
        for (char const c : l.who) {
            if (c == '"' || c == '\\') who += '\\';
            if (static_cast<unsigned char>(c) >= 0x20) who += c;
        }
        list += std::format("{}{{\"who\": \"{}\", \"startS\": {:.1f}, \"durationS\": {:.1f}, \"fromDeg\": {:.0f}, \"allowedS\": {:.1f}, "
                            "\"settleS\": {:.1f}, \"nearestDeg\": {:.0f}, \"driftS\": {:.1f}, \"driftMaxDeg\": {:.0f}, \"awayS\": {:.1f}, "
                            "\"open\": {}, \"verdict\": \"{}\"}}",
            list.empty() ? "" : ", ", who, l.startS, l.durationS, l.fromDeg, l.allowedS, l.settleS, l.nearestDeg, l.driftS, l.driftMaxDeg,
            l.awayS, l.open ? "true" : "false", Name(l.verdict));
    }
    int const judged = static_cast<int>(looks.size()) - count[static_cast<int>(LookVerdict::Short)];
    return std::format("{{\"judged\": {}, \"settled\": {}, \"near\": {}, \"slow\": {}, \"off\": {}, \"drifted\": {}, \"short\": {}, "
                       "\"dropped\": {}, \"list\": [{}]}}",
        judged, count[static_cast<int>(LookVerdict::Settled)], count[static_cast<int>(LookVerdict::Near)],
        count[static_cast<int>(LookVerdict::Slow)], count[static_cast<int>(LookVerdict::Off)], count[static_cast<int>(LookVerdict::Drifted)],
        count[static_cast<int>(LookVerdict::Short)], audit.dropped, list);
}

bool NoteEyeFromHead(EyeFromHead& state, Vec3 const& sample, double leanUnits, EyeFromHeadLimits const& limits) {
    if (!(std::abs(leanUnits) <= limits.stillUnits) || !(std::abs(sample.x) <= limits.maxForwardUnits) ||
        !(std::abs(sample.y) <= limits.maxRightUnits) || !(sample.z >= limits.minUpUnits && sample.z <= limits.maxUpUnits)) {
        return false;
    }
    if (!state.learned) {
        state.eye = sample;
        state.learned = true;
    } else {
        double const g = std::clamp(limits.gain, 0.0, 1.0);
        state.eye.x += (sample.x - state.eye.x) * g;
        state.eye.y += (sample.y - state.eye.y) * g;
        state.eye.z += (sample.z - state.eye.z) * g;
    }
    ++state.samples;
    return true;
}

Vec3 EyeFromHeadOr(EyeFromHead const& state, Vec3 const& fallback) {
    return state.learned ? state.eye : fallback;
}

bool EyesStandIn(bool on, double flatUnits, EyesStandInLimits const& limits) {
    if (limits.onUnits <= 0.0) return true;
    if (!std::isfinite(flatUnits)) return false;
    return flatUnits > (on ? limits.offUnits : limits.onUnits);
}

SeatStep StepSeat(SeatState& state, Vec3 const& head, double h, bool crouched, double dtS, SeatLimits const& limits) {
    SeatStep out;
    if (!std::isfinite(h)) return out;
    if (!state.on) {
        if (h >= limits.standUnits && !crouched) {
            state.standUnits = state.haveStand ? state.standUnits + (h - state.standUnits) * limits.standGain : h;
            state.haveStand = true;
            state.headAtStand = head;
        }
        bool const sits = !crouched && (state.haveStand ? h < state.standUnits - limits.sitDropUnits : h < limits.sitUnits);
        if (sits) {
            state.on = true;
            state.following = true;
            state.ref = state.haveStand ? state.headAtStand : head;
            out.sat = true;
        }
    } else if (state.haveStand ? h > state.standUnits - limits.upAgainUnits : h >= limits.standUnits) {
        state.on = false;
        out.stood = true;
    }
    if (!state.following) return out;
    Vec3 const diff{head.x - state.ref.x, head.y - state.ref.y, head.z - state.ref.z};
    double const len = std::sqrt(diff.x * diff.x + diff.y * diff.y + diff.z * diff.z);
    if (len <= limits.deadbandUnits) {
        state.following = state.on;  // up again and there: done
        return out;
    }
    double const most = limits.rateUnitsPerS * std::clamp(dtS, 0.0, 0.1);
    double const k = len <= most ? 1.0 : most / len;
    out.move = {diff.x * k, diff.y * k, diff.z * k};
    state.ref = {state.ref.x + out.move.x, state.ref.y + out.move.y, state.ref.z + out.move.z};
    state.followedUnits += len * k;
    return out;
}

char const* Name(SeatPhase phase) {
    switch (phase) {
    case SeatPhase::Standing: return "standing";
    case SeatPhase::SittingDown: return "sitting down";
    case SeatPhase::Seated: return "seated";
    case SeatPhase::GettingUp: return "getting up";
    }
    return "?";
}

bool SeatHolds(SeatPlaceState const& state) {
    return state.phase != SeatPhase::Standing;
}

bool SeatedBody(SeatPlaceState const& state) {
    return state.phase == SeatPhase::Seated || state.phase == SeatPhase::GettingUp;
}

bool SeatAtScenePlace(SeatPlaceFacts const& facts, OpeningLimits const& limits) {
    if (!facts.known || !std::isfinite(facts.flatUnits) || !std::isfinite(facts.riseUnits)) return false;
    return facts.flatUnits > limits.stayUnits && std::abs(facts.riseUnits) <= limits.riseMaxUnits;
}

AfterLoad DecideAfterLoad(AfterLoadFacts const& facts, AfterLoadLimits const& limits) {
    if (!facts.guardOnly) return AfterLoad::Never;
    if (!facts.sameWorld && !(limits.otherWorlds && facts.worldKnown)) return AfterLoad::Never;
    if (facts.streaming || !std::isfinite(facts.drawnS) || !std::isfinite(facts.sinceOpenS)) return AfterLoad::Wait;
    double const drawn = facts.sameWorld ? limits.drawnS : std::max(limits.drawnS, limits.otherWorldDrawnS);
    return facts.drawnS >= drawn && facts.sinceOpenS >= limits.sinceOpenS ? AfterLoad::Hand : AfterLoad::Wait;
}

char const* Name(AfterLoad verdict) {
    switch (verdict) {
    case AfterLoad::Never: return "never";
    case AfterLoad::Wait: return "wait";
    case AfterLoad::Hand: return "hand over";
    }
    return "?";
}

double SeatScale(double eyeM, double unitsPerMeter, double standAboveFloorUnits) {
    if (!(std::isfinite(eyeM) && eyeM > 0.5 && eyeM < 2.6 && std::isfinite(unitsPerMeter) && unitsPerMeter > 0.0 &&
            std::isfinite(standAboveFloorUnits) && standAboveFloorUnits > 50.0)) {
        return 1.0;
    }
    return std::clamp(eyeM * unitsPerMeter / standAboveFloorUnits, 0.7, 1.4);
}

SeatPlaceStep StepSeatPlace(SeatPlaceState& state, Vec3 const& head, double h, bool crouched, double dtS, double scale,
    SeatPlaceLimits const& limits) {
    SeatPlaceStep out;
    if (!std::isfinite(h) || !std::isfinite(head.x) || !std::isfinite(head.y) || !std::isfinite(head.z)) return out;
    if (std::hypot(head.x, head.y) > limits.maxFlatUnits) return out;  // a stale mesh after a teleport: not his pose
    double const dt = std::isfinite(dtS) ? std::clamp(dtS, 0.0, 0.25) : 0.0;
    double const k = std::isfinite(scale) && scale > 0.0 ? scale : 1.0;
    state.sinceCutS += dt;
    bool const settled = state.sinceCutS >= limits.cooldownS;
    bool const standing = state.haveStand ? h > state.standUnits - limits.upAgainUnits : h >= limits.standUnits;
    // Still: within stillUnits of the reference for stillS (a move past it starts the count again).
    auto still = [&]() {
        double const d = std::sqrt((head.x - state.stillAt.x) * (head.x - state.stillAt.x) + (head.y - state.stillAt.y) * (head.y - state.stillAt.y) +
                                   (head.z - state.stillAt.z) * (head.z - state.stillAt.z));
        if (d > limits.stillUnits) {
            state.stillAt = head;
            state.stillS = 0.0;
            return false;
        }
        state.stillS += dt;
        return state.stillS >= limits.stillS;
    };
    auto begin = [&](SeatPhase phase) {
        state.phase = phase;
        state.stillAt = head;
        state.stillS = 0.0;
        state.waitS = 0.0;
        out.began = true;
    };
    auto cut = [&](SeatCut which) {
        out.cut = which;
        out.move = {(head.x - state.from.x) * k, (head.y - state.from.y) * k, (head.z - state.from.z) * k};
        state.movedUnits += std::sqrt(out.move.x * out.move.x + out.move.y * out.move.y + out.move.z * out.move.z);
        state.from = head;
        state.sinceCutS = 0.0;
    };
    switch (state.phase) {
    case SeatPhase::Standing: {
        if (h >= limits.standUnits && !crouched) {
            state.standUnits = state.haveStand ? state.standUnits + (h - state.standUnits) * limits.standGain : h;
            state.haveStand = true;
            state.from = head;
        }
        bool const sits = !crouched && (state.haveStand ? h < state.standUnits - limits.sitDropUnits : h < limits.sitUnits);
        if (sits && settled) {
            if (!state.haveStand) state.from = head;  // an opening that cut to him seated: only what moves after counts
            begin(SeatPhase::SittingDown);
        }
        break;
    }
    case SeatPhase::SittingDown:
        state.waitS += dt;
        if (standing || crouched) {
            state.phase = SeatPhase::Standing;  // up again before the seat: nothing moved
            out.undone = true;
        } else if (still() || state.waitS >= limits.maxWaitS) {
            cut(SeatCut::Down);
            state.seatedUnits = h;
            state.phase = SeatPhase::Seated;
            ++state.seats;
        }
        break;
    case SeatPhase::Seated:
        if (h > state.seatedUnits + limits.riseUnits && settled) begin(SeatPhase::GettingUp);
        break;
    case SeatPhase::GettingUp:
        state.waitS += dt;
        if (standing) {
            if (still() || state.waitS >= limits.maxWaitS) {
                cut(SeatCut::Up);
                state.phase = SeatPhase::Standing;
            }
        } else if (h < state.seatedUnits + limits.riseUnits * 0.5) {
            state.phase = SeatPhase::Seated;  // sat back: still the same seat
            out.undone = true;
        } else {
            still();  // the settle counts only at standing height
            state.stillS = 0.0;
        }
        break;
    }
    return out;
}

HeadDriveStep StepHeadDrive(HeadDriveState& state, HeadDriveFacts const& facts, HeadDriveLimits const& limits) {
    HeadDriveStep out;
    double const dt = std::isfinite(facts.dtS) ? std::clamp(facts.dtS, 0.0, 0.25) : 0.0;
    if (!facts.scene || !facts.withHim || facts.seated) {
        // Out of the scene, apart from him (the scene's own rules hide or show him then) or seated (StepSeat): let go.
        state.overS = state.underS = 0.0;
        if (state.hidden) {
            state.hidden = false;
            out.change = HeadDriveChange::Shown;
        }
        return out;
    }
    out.hidden = state.hidden;
    if (facts.dip) {
        return out;  // under a dip nothing changes: the dip covers it, and the composition after it decides
    }
    out.drive = true;
    double const gap = facts.headFromEyesM;
    if (!std::isfinite(gap)) {
        return out;
    }
    if (gap > limits.hideAboveM) {
        state.underS = 0.0;
        state.overS += dt;
        if (!state.hidden && state.overS >= limits.dwellS) {
            state.hidden = true;
            out.change = HeadDriveChange::Hid;
        }
    } else if (gap < limits.showBelowM) {
        state.overS = 0.0;
        state.underS += dt;
        if (state.hidden && state.underS >= limits.dwellS) {
            state.hidden = false;
            out.change = HeadDriveChange::Shown;
        }
    } else {
        state.overS = state.underS = 0.0;
    }
    out.hidden = state.hidden;
    return out;
}

char const* Name(HeadDriveChange change) {
    switch (change) {
    case HeadDriveChange::None: return "none";
    case HeadDriveChange::Hid: return "hid";
    case HeadDriveChange::Shown: return "shown";
    }
    return "?";
}

double LegsStandWanted(LegsStandFacts const& facts) {
    if (!(facts.viewAway || facts.withHim) || facts.seated || facts.walking) {
        return 0.0;
    }
    double const speed = std::isfinite(facts.viewSpeedUps) ? facts.viewSpeedUps : 0.0;
    return speed < 15.0 ? 1.0 : speed > 60.0 ? 0.0 : 1.0 - (speed - 15.0) / 45.0;
}

double StepLegsStand(double current, double wanted, double dtS) {
    double const step = dtS * 4.0;  // a quarter of a second from one to the other
    return current + std::clamp(wanted - current, -step, step);
}

bool Insists(Insistence& state, Vec3 const& wanted, double movedUnits, InsistLimits const& limits) {
    if (movedUnits > limits.maxUnits) {
        state.count = 0;
        return false;
    }
    double const dx = wanted.x - state.at.x;
    double const dy = wanted.y - state.at.y;
    double const dz = wanted.z - state.at.z;
    bool const same = state.count > 0 && std::sqrt(dx * dx + dy * dy + dz * dz) <= limits.sameUnits;
    state.count = same ? state.count + 1 : 1;
    state.at = wanted;
    return state.count >= limits.ticks;
}

bool HoldStart(std::vector<HeldStart>& held, std::uint64_t id, std::uint64_t nowMs) {
    for (HeldStart& h : held) {
        if (h.id == id) {
            ++h.times;
            return false;
        }
    }
    if (id == 0 || held.size() >= 8) {
        return false;
    }
    held.push_back({id, nowMs, 1});
    return true;
}

std::optional<std::uint64_t> ReleaseStart(std::vector<HeldStart>& held, bool free, std::uint64_t nowMs, std::uint64_t maxAgeMs,
    std::vector<std::uint64_t>* expired) {
    for (auto it = held.begin(); it != held.end();) {
        if (maxAgeMs != 0 && nowMs - it->heldMs > maxAgeMs) {
            if (expired != nullptr) {
                expired->push_back(it->id);
            }
            it = held.erase(it);
        } else {
            ++it;
        }
    }
    if (!free || held.empty()) {
        return std::nullopt;
    }
    std::uint64_t const id = held.front().id;
    held.erase(held.begin());
    return id;
}

ClearStep KeepClear(Vec3 const& place, Vec3 const& next, std::span<Vec3 const> people, double clearUnits) {
    ClearStep out;
    out.place = next;
    if (clearUnits <= 0.0) {
        out.moved = std::hypot(next.x - place.x, next.y - place.y) >= 1e-6;
        return out;
    }
    // Each person's room: the clearance, or for someone already nearer (they walked up, or the squad's formation stood them
    // there) the distance they stand at now: a step away is taken as it is, a step nearer slides round them at that distance
    // (it used to be refused whole: Zabaleta's wander with Tali at the clearance's edge moved 0.24 m in 3 s, 2026-11-12).
    auto const room = [&](Vec3 const& p) { return std::min(clearUnits, std::hypot(place.x - p.x, place.y - p.y)); };
    for (int pass = 0; pass < 4; ++pass) {
        Vec3 const* nearest = nullptr;
        double nearestDist = 0.0;
        double deepest = 1e-6;
        for (Vec3 const& p : people) {
            double const d = std::hypot(out.place.x - p.x, out.place.y - p.y);
            if (room(p) - d > deepest) {
                nearest = &p;
                nearestDist = d;
                deepest = room(p) - d;
            }
        }
        if (nearest == nullptr) {
            break;
        }
        out.held = true;
        // Push the step's end out to the person's room along the line from them; the step's part around them stays.
        double ox = out.place.x - nearest->x, oy = out.place.y - nearest->y;
        if (nearestDist < 1e-6) {
            ox = place.x - nearest->x;  // the step landed on the person: back along the way it came
            oy = place.y - nearest->y;
        }
        double const len = std::hypot(ox, oy);
        if (len < 1e-6) {
            out.place = place;
            break;
        }
        double const r = room(*nearest);
        out.place.x = nearest->x + ox / len * r;
        out.place.y = nearest->y + oy / len * r;
    }
    // Still within someone's room after the passes (two people closer together than two clearances: no way between them): the
    // step is held where it started.
    for (Vec3 const& p : people) {
        double const d = std::hypot(out.place.x - p.x, out.place.y - p.y);
        if (d < room(p) - 1e-6) {
            out.place = place;
            out.held = true;
            break;
        }
        out.held = out.held || d < clearUnits - 1e-6;
    }
    out.moved = std::hypot(out.place.x - place.x, out.place.y - place.y) >= 1e-6;
    return out;
}

char const* Name(Mode mode) {
    switch (mode) {
    case Mode::Vr:
        return "vr";
    case Mode::Screen:
        return "screen";
    case Mode::World:
        return "world";
    }
    return "?";
}

interact::Rect DefaultSubtitleCrop(std::uint32_t width, std::uint32_t height) {
    // The line across the stage, its bottom row at stage y 564..575 (measured), up to three rows above it (a long line wraps
    // upward from SubtitleConversation's anchor at 605.6); the wheel's top row starts at 590.
    return StageBand(width, height, 80.0f, 1200.0f, 480.0f, 586.0f);
}

interact::Rect DefaultWheelCrop(std::uint32_t width, std::uint32_t height) {
    // The ring centred on (640, 643), its rows at stage y 590..680 (measured). The replies' text runs from the ring's arms outward,
    // about 9.6 stage px a character: "The Council won't help us." began at 738 and ended past 970 (the owner's headset run,
    // 2026-11-11: the band then ended at 950 and the rest, "us.", stayed on the HUD panel). 540 px to each side holds a reply of
    // about 45 characters.
    return StageBand(width, height, 100.0f, 1180.0f, 586.0f, 712.0f);
}

float WheelQuadWidth(float wheelWidthM, float cropWidth) {
    // wheelWidthM is the width of the ring's 620 stage px (330..950, the band until 2026-11-11): the text keeps its size however
    // wide the band is.
    constexpr float kRingBand = 620.0f / kStageWidth;
    if (!(cropWidth > 0.0f) || !(wheelWidthM > 0.0f)) {
        return 0.0f;
    }
    return wheelWidthM * cropWidth / kRingBand;
}

bool SubtitlePoint(XrVector3f const& face, XrVector3f const& eyes, float belowM, float towardM, XrVector3f& out) {
    XrVector3f const to{eyes.x - face.x, 0.0f, eyes.z - face.z};  // level: the line stays upright under the face
    float const d = std::sqrt(to.x * to.x + to.z * to.z);
    if (!(d > 0.05f)) {
        return false;
    }
    float const toward = std::clamp(towardM, 0.0f, d * 0.5f);
    out = {face.x + to.x / d * toward, face.y - std::max(0.0f, belowM), face.z + to.z / d * toward};
    return true;
}

Follow FollowHead(Vec3 const& place, Vec3 const& anchor, Vec3 const& headNow, double threshold) {
    double const dx = headNow.x - anchor.x;
    double const dy = headNow.y - anchor.y;
    double const dz = headNow.z - anchor.z;
    if (!(std::sqrt(dx * dx + dy * dy + dz * dz) > threshold)) {
        return {place, anchor, false};
    }
    return {{place.x + dx, place.y + dy, place.z + dz}, headNow, true};
}

bool FollowHeadSettled(FollowState& state, Vec3 const& headNow, double threshold, int settle) {
    Follow const f = FollowHead(state.place, state.anchor, headNow, threshold);
    if (!f.jumped) {
        state.away = 0;
        return false;
    }
    if (++state.away < std::max(1, settle)) {
        return false;
    }
    state.place = f.place;
    state.anchor = f.anchor;
    state.away = 0;
    return true;
}

HeadFollow HeadFollowFor(bool settling, bool viewWalksToHim, bool openedWithoutCut, double moveUnits, double stayMaxUnits) {
    if (settling || viewWalksToHim) {
        return HeadFollow::Anchor;
    }
    if (openedWithoutCut && moveUnits < stayMaxUnits) {
        return HeadFollow::Anchor;
    }
    return HeadFollow::Follow;
}

namespace {
double MarkDistance(Vec3 a, Vec3 b) {
    return std::hypot(a.x - b.x, a.y - b.y, a.z - b.z);
}
} // namespace

void MarkWalk::Jump(Vec3 wanted, Vec3 standing, double nowS, double minUnits) {
    wanted_ = wanted;
    wantedAtS_ = nowS;
    phase_ = MarkDistance(wanted, standing) > std::max(0.0, minUnits) ? WalkPhase::Waiting : WalkPhase::Idle;
}

bool MarkWalk::StartIfSettled(Vec3 standing, double nowS, double settleS, double minUnits) {
    if (phase_ != WalkPhase::Waiting) {
        return false;
    }
    if (!(MarkDistance(wanted_, standing) > std::max(0.0, minUnits))) {
        End();
        return false;
    }
    if (nowS - wantedAtS_ < std::max(0.0, settleS)) {
        return false;
    }
    phase_ = WalkPhase::Walking;
    return true;
}

double BeyondWalk(Vec3 standing, Vec3 actual, Vec3 mark, double speedUnitsPerS, double elapsedS) {
    Vec3 const end = StepTowardMark(standing, mark, speedUnitsPerS, elapsedS).place;
    Vec3 const delta{end.x - standing.x, end.y - standing.y, end.z - standing.z};
    double const lengthSq = delta.x * delta.x + delta.y * delta.y + delta.z * delta.z;
    double const along = lengthSq > 1e-12 ? std::clamp(((actual.x - standing.x) * delta.x +
        (actual.y - standing.y) * delta.y + (actual.z - standing.z) * delta.z) / lengthSq, 0.0, 1.0) : 0.0;
    return MarkDistance(actual, {standing.x + along * delta.x, standing.y + along * delta.y, standing.z + along * delta.z});
}

bool MayReface(double playerFromMarkUnits, double headAboveLocationUnits, double atMarkUnits, double seatedHeadUnits) {
    return playerFromMarkUnits > atMarkUnits && headAboveLocationUnits >= seatedHeadUnits;
}

bool ShowBarkSubtitle(BarkSubtitleState& state, bool enabled, int subtitlesOption, std::uint64_t textHash, double nowS, double everyS) {
    if (!enabled || subtitlesOption != 0 || textHash == 0) {
        state = {};
        return false;
    }
    if (state.text != textHash || state.shownS < 0.0 || nowS - state.shownS >= everyS || nowS < state.shownS) {
        state.text = textHash;
        state.shownS = nowS;
        return true;
    }
    return false;
}

int AiEnableDeficit(int counter) {
    return counter > 0 ? 0 : 1 - counter;
}

bool WalkWorthIt(double distanceUnits, double offFacingDeg, double longUnits, double stepOffDeg) {
    return distanceUnits >= longUnits || std::abs(Wrap180(offFacingDeg)) <= stepOffDeg;
}

WalkStep StepTowardMark(Vec3 standing, Vec3 mark, double speedUnitsPerS, double dtS) {
    double const distance = MarkDistance(standing, mark);
    if (distance <= 1e-6) {
        return {mark, {}, true};
    }
    if (!(dtS > 0.0) || !(speedUnitsPerS > 0.0)) {
        return {standing, {}, false};
    }
    double const fraction = std::min(1.0, speedUnitsPerS * dtS / distance);
    Vec3 const delta{(mark.x - standing.x) * fraction, (mark.y - standing.y) * fraction, (mark.z - standing.z) * fraction};
    return {{standing.x + delta.x, standing.y + delta.y, standing.z + delta.z},
            {delta.x / dtS, delta.y / dtS, delta.z / dtS}, fraction == 1.0};
}

bool StepAwayBody(AwayBody& state, double apartM, double dt, AwayBodySettings const& settings) {
    bool const wants = state.hidden ? apartM <= settings.showM : apartM > settings.hideM;  // wants the other state
    state.s = wants ? state.s + std::max(0.0, dt) : 0.0;
    if (state.s < (state.hidden ? settings.showAfterS : settings.hideAfterS)) {
        return false;
    }
    state.hidden = !state.hidden;
    state.s = 0.0;
    return true;
}

} // namespace mevr::vr::conversation_world
