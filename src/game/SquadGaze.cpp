// SPDX-License-Identifier: MIT
#include "game/SquadGaze.hpp"

#include "core/Ini.hpp"
#include "core/Log.hpp"
#include "core/vr/SquadContext.hpp"
#include "core/vr/SquadGaze.hpp"
#include "engine/GameAdapter.hpp"
#include "engine/SettingsFile.hpp"
#include "game/ConversationWorld.hpp"
#include "game/Player.hpp"
#include "game/SquadContext.hpp"
#include "game/SquadWeapons.hpp"
#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
#include "game/SequelConversationWorld.hpp"
#endif
#include "ue3/Handles.hpp"
#include "ue3/Params.hpp"
#include "ue3/Runtime.hpp"

#include <Windows.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <format>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

namespace mevr::game::squad_gaze {
namespace {

namespace sg = vr::squad_gaze;
constexpr double kPi = 3.14159265358979323846;
constexpr double kUnitsPerM = 100.0;

// ---- The look-at chain (each game's; the same calls as game/SequelLook.inc and ME1's conversation world) ----------------

ue3::FieldRef gWorldInfo{"Engine.Actor", "WorldInfo", ue3::kEveryGame};
ue3::FieldRef gPawnList{"Engine.WorldInfo", "PawnList", ue3::kEveryGame};
ue3::FieldRef gNextPawn{"Engine.Pawn", "NextPawn", ue3::kEveryGame};
ue3::FieldRef gHidden{"Engine.Actor", "bHidden", ue3::kEveryGame};
ue3::FunctionRef gIsDead{engine::adapter::kIsDeadFunction, ue3::kEveryGame};
ue3::FunctionRef gIsHostile{engine::adapter::kIsHostileFunction, ue3::kEveryGame};
ue3::FunctionRef gSetLocation{"Engine.Actor.SetLocation", ue3::kEveryGame};
ue3::FunctionRef gActorSpawn{"Engine.Actor.Spawn", ue3::kEveryGame};
ue3::FieldRef gActorStatic{"Engine.Actor", "bStatic", ue3::kEveryGame};
ue3::FieldRef gActorNoDelete{"Engine.Actor", "bNoDelete", ue3::kEveryGame};
ue3::ClassRef gPointClass{"SFXGame.BioLookAtTarget", ue3::kEveryGame};

#if defined(MEVR_GAME_LE3)
ue3::FieldRef gActorModules{"Engine.Actor", "Modules", ue3::kEveryGame};
ue3::ClassRef gLookModuleClass{"SFXGame.SFXModule_LookAt", ue3::kEveryGame};
ue3::FieldRef gLookTarget{"SFXGame.SFXModule_LookAt", "m_pTarget", ue3::kEveryGame};
ue3::FieldRef gLookRank{"SFXGame.SFXModule_LookAt", "m_nRank", ue3::kEveryGame};
ue3::FunctionRef gChangeTarget{"SFXGame.SFXModule_LookAt.ChangeTarget", ue3::kEveryGame};

ue3::Object* LookHolder(ue3::Object* actor) {
    if (actor == nullptr || !ue3::runtime::IsAlive(actor)) return nullptr;
    auto const modules = gActorModules.ElementsOf(actor, 32);
    if (!modules || modules->stride != static_cast<std::int32_t>(sizeof(void*))) return nullptr;
    for (std::int32_t i = 0; i < modules->count; ++i) {
        ue3::Object* const m = *static_cast<ue3::Object**>(modules->At(i));
        if (m != nullptr && ue3::runtime::IsAlive(m) && ue3::IsA(m, gLookModuleClass)) return m;
    }
    return nullptr;
}
bool SetLook(ue3::Object* actor, ue3::Object* target, std::int32_t rank) {
    ue3::Object* const holder = LookHolder(actor);
    ue3::Function* const fn = gChangeTarget.Get();
    if (holder == nullptr || fn == nullptr) return false;
    ue3::Params p(ue3::runtime::Get(), fn);
    if (!p.Valid() || !p.Set("Target", target) || !p.Set("a_eTransition", std::uint8_t{0}) || !p.Set("nRank", rank)) return false;
    return ue3::runtime::Call(holder, fn, p);
}
#else
ue3::FieldRef gPawnLookData{"SFXGame.BioPawn", "m_oLookAtData", ue3::kEveryGame};
ue3::FieldRef gLookTarget{"SFXGame.BioLookAt", "m_oTarget", ue3::kEveryGame};
ue3::FieldRef gLookRank{"SFXGame.BioLookAt", "m_nRank", ue3::kEveryGame};
ue3::FunctionRef gSetLookAt{"SFXGame.BioPawn.SetLookAtTarget", ue3::kEveryGame};

ue3::Object* LookHolder(ue3::Object* actor) {
    if (actor == nullptr || !ue3::runtime::IsAlive(actor) || !player::IsBioPawn(actor)) return nullptr;
    ue3::Object* const data = gPawnLookData.Read<ue3::Object*>(actor).value_or(nullptr);
    return data != nullptr && ue3::runtime::IsAlive(data) ? data : nullptr;
}
bool SetLook(ue3::Object* actor, ue3::Object* target, std::int32_t rank) {
    ue3::Function* const fn = gSetLookAt.Get();
    if (actor == nullptr || !ue3::runtime::IsAlive(actor) || !player::IsBioPawn(actor) || fn == nullptr) return false;
    ue3::Params p(ue3::runtime::Get(), fn);
    if (!p.Valid() || !p.Set("oTarget", target) || !p.Set("a_eTransition", std::uint8_t{0}) || !p.Set("nRank", rank)) return false;
    return ue3::runtime::Call(actor, fn, p);
}
#endif

struct Look {
    bool known = false;
    ue3::Object* target = nullptr;
    std::int32_t rank = 0;
};
Look LookOf(ue3::Object* actor) {
    Look out;
    ue3::Object* const holder = LookHolder(actor);
    if (holder == nullptr) return out;
    out.known = true;
    out.target = gLookTarget.Read<ue3::Object*>(holder).value_or(nullptr);
    out.rank = gLookRank.Read<std::int32_t>(holder).value_or(0);
    return out;
}

bool CallBool(ue3::Object* self, ue3::Function* fn, ue3::Object* other = nullptr) {
    if (self == nullptr || fn == nullptr || !ue3::runtime::IsAlive(self)) return false;
    ue3::Params p(ue3::runtime::Get(), fn);
    if (!p.Valid() || (other != nullptr && !p.Set("Other", other))) return false;
    return ue3::runtime::Call(self, fn, p) && p.ReturnBool().value_or(false);
}

bool PutAt(ue3::Object* actor, sg::Vec3 const& atM) {
    ue3::Function* const fn = gSetLocation.Get();
    if (actor == nullptr || fn == nullptr) return false;
    ue3::Params p(ue3::runtime::Get(), fn);
    ue3::Vector const v{static_cast<float>(atM.x * kUnitsPerM), static_cast<float>(atM.y * kUnitsPerM), static_cast<float>(atM.z * kUnitsPerM)};
    return p.Valid() && p.Set("NewLocation", v) && ue3::runtime::Call(actor, fn, p);
}

// ---- State ----------------------------------------------------------------------------------------------------------

struct Settings {
    bool on = false;          // [Squad] idleGaze
    std::int32_t rank = 10;   // [Squad] idleGazeRank: below the conversation world's 100 and the game's authored 99999
    double nearPlayerM = 15.0;  // [Squad] idleGazeRangeM: squadmates this near the player take part
};
Settings gSettings;
std::optional<bool> gOverride;
std::uint64_t gSettingsMs = 0;
std::string gSettingsText;

struct Mate {
    ue3::Kept pawn;
    ue3::Kept point;                 // its BioLookAtTarget for points round the room (made on first need)
    ue3::Object* given = nullptr;    // the target we gave its chain (nullptr: none)
    sg::Kind kind = sg::Kind::Rest;
    std::uint64_t target = 0;
    sg::Vec3 at;
    bool yielded = false;           // the game's own look holds its chain
    std::string name;
};
std::vector<Mate> gMates;
std::vector<sg::Candidate> gPeople;  // refreshed twice a second
struct Seen {
    std::uint64_t id = 0;
    sg::Vec3 at;
};
std::vector<Seen> gLastSeen;         // where each person stood at the last refresh (moving: more than 0.4 m/s since)
std::uint64_t gPeopleMs = 0;
std::uint64_t gStepMs = 0;
sg::Scheduler gScheduler;
ue3::Object const* gWorld = nullptr;
bool gActive = false;
std::string gWhy = "not started";
unsigned gGiven = 0, gYields = 0, gRefused = 0, gReleased = 0, gPointsMade = 0;
bool gPointFailed = false;
double gClockS = 0.0;

void RefreshSettings() {
    std::uint64_t const now = GetTickCount64();
    if (gSettingsMs != 0 && now - gSettingsMs < 1000) return;
    gSettingsMs = now;
    ini::Loaded const loaded = vr::settings_file::Load(engine::SettingsFile());
    Settings s;
    if (auto const v = ini::GetNumber(loaded.file, "Squad", "idleGaze")) s.on = *v != 0.0;
    if (auto const v = ini::GetNumber(loaded.file, "Squad", "idleGazeRank")) s.rank = static_cast<std::int32_t>(std::clamp(*v, 1.0, 99.0));
    if (auto const v = ini::GetNumber(loaded.file, "Squad", "idleGazeRangeM")) s.nearPlayerM = std::clamp(*v, 3.0, 40.0);
    if (gOverride) s.on = *gOverride;
    std::string const text = std::format("idleGaze {} (rank {}, squadmates within {:.0f} m){}", s.on ? 1 : 0, s.rank, s.nearPlayerM,
                                         gOverride ? " (this session's `mevr gaze`)" : "");
    if (text != gSettingsText) {
        gSettingsText = text;
        log::Info("squad gaze: [Squad] {}", text);
    }
    gSettings = s;
}

std::uint64_t IdOf(ue3::Object const* o) {
    return reinterpret_cast<std::uintptr_t>(o);
}

std::optional<sg::Vec3> HeadOf(ue3::Object* pawn) {
    auto const at = player::Location(pawn);
    if (!at) return std::nullopt;
    double const half = player::CollisionHalfHeight(pawn).value_or(90.0);
    return sg::Vec3{at->x / kUnitsPerM, at->y / kUnitsPerM, (at->z + 0.8 * half) / kUnitsPerM};
}

ue3::Object* EnsurePoint(Mate& m, ue3::Object* controller, sg::Vec3 const& at) {
    if (ue3::Object* const live = m.point.Live()) return live;
    if (gPointFailed) return nullptr;
    ue3::Class* const cls = gPointClass.Get();
    ue3::Function* const spawn = gActorSpawn.Get();
    if (controller == nullptr || cls == nullptr || spawn == nullptr) {
        gPointFailed = true;
        log::Warn("squad gaze: no BioLookAtTarget class or Actor.Spawn: no glances round the room (people and the player only)");
        return nullptr;
    }
    // As the conversation world's eyes stand-in: the class default's bStatic and bNoDelete off for the spawn, put back after.
    ue3::Reflection& r = ue3::runtime::Get();
    ue3::Object* defaults = nullptr;
    for (std::int32_t i = 0, n = r.ObjectCount(); i < n && defaults == nullptr; ++i) {
        ue3::Object* const o = r.ObjectAt(i);
        if (o != nullptr && r.ClassOf(o) == cls && (r.FlagsOf(o) & 0x200) != 0) defaults = o;  // RF_ClassDefaultObject
    }
    bool const wasStatic = defaults != nullptr && gActorStatic.ReadBool(defaults).value_or(false);
    bool const wasNoDelete = defaults != nullptr && gActorNoDelete.ReadBool(defaults).value_or(false);
    if (wasStatic) gActorStatic.WriteBool(defaults, false);
    if (wasNoDelete) gActorNoDelete.WriteBool(defaults, false);
    ue3::Params p(r, spawn);
    p.Set("SpawnClass", cls);
    p.Set("SpawnOwner", controller);
    p.Set("SpawnLocation", ue3::Vector{static_cast<float>(at.x * kUnitsPerM), static_cast<float>(at.y * kUnitsPerM),
                                       static_cast<float>(at.z * kUnitsPerM)});
    p.SetBool("bNoCollisionFail", true);
    ue3::runtime::Call(controller, spawn, p);
    if (wasStatic) gActorStatic.WriteBool(defaults, true);
    if (wasNoDelete) gActorNoDelete.WriteBool(defaults, true);
    ue3::Object* const made = p.Return<ue3::Object*>().value_or(nullptr);
    if (made == nullptr || !ue3::IsA(made, gPointClass)) {
        gPointFailed = true;
        log::Warn("squad gaze: Actor.Spawn made no BioLookAtTarget: no glances round the room (people and the player only)");
        return nullptr;
    }
    m.point = ue3::Kept(made);
    ++gPointsMade;
    return made;
}

// Every look we gave taken back (the chain to no target at our rank, where it still holds ours).
void ReleaseAll(char const* why) {
    unsigned released = 0;
    for (Mate& m : gMates) {
        ue3::Object* const pawn = m.pawn.Live();
        if (pawn != nullptr && m.given != nullptr && LookOf(pawn).target == m.given && SetLook(pawn, nullptr, gSettings.rank)) ++released;
        m.given = nullptr;
        m.kind = sg::Kind::Rest;
    }
    gReleased += released;
    if (released != 0) log::Info("squad gaze: {} look{} taken back ({})", released, released == 1 ? "" : "s", why);
}

void StandDown(char const* why) {
    if (gActive) {
        ReleaseAll(why);
        log::Info("squad gaze: stands down ({})", why);
    }
    gActive = false;
    gWhy = why;
    gScheduler.Forget();
}

// Why the squad's looks are someone else's now (nullptr: they are ours).
char const* Busy(ue3::Object* controller) {
    if (player::GameMode(controller).value_or(255) != 0) return "not on foot (a conversation, a scene, a menu or a vehicle)";
    if (conversation_world::InWorld() || conversation_world::MomentViewOn()) return "a conversation or a moment in the world";
#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
    if (sequel_conversation_world::InWorld() || sequel_conversation_world::MomentViewOn()) return "a conversation or a moment in the world";
#endif
    vr::squad_context::Scene const& scene = squad_context::Scene();
    if (scene.combat) return "a fight (the game's combat state)";
    // The squad draws when Shepard draws and stands at ease when he puts his away (the owner, 2026-12-05): idle looks belong
    // to the holstered squad.
    if (scene.shepardWeapon >= 0) return "Shepard's weapon drawn (the squad's out too)";
    for (vr::squad_context::Hostile const& h : scene.hostiles) {
        if (h.health <= 0.0f) continue;
        double const dx = h.position.x - scene.player.x, dy = h.position.y - scene.player.y;
        if (std::hypot(dx, dy) < 3000.0) return "a hostile within 30 m";
    }
    return nullptr;
}

void RefreshPeople(ue3::Object* world, ue3::Object* playerPawn, sg::Vec3 const& around, double dtS) {
    std::vector<sg::Candidate> people;
    std::vector<Seen> seen;
    ue3::Function* const dead = gIsDead.Get();
    ue3::Function* const hostile = gIsHostile.Get();
    int guard = 0;
    for (ue3::Object* p = gPawnList.Read<ue3::Object*>(world).value_or(nullptr); p != nullptr && guard < 512 && people.size() < 16;
         p = gNextPawn.Read<ue3::Object*>(p).value_or(nullptr), ++guard) {
        if (!ue3::runtime::IsAlive(p)) break;  // a level torn down under us leaves freed pawns in the list
        if (p == playerPawn || gHidden.ReadBool(p).value_or(false) || !player::IsBioPawn(p)) continue;
        auto const head = HeadOf(p);
        if (!head || std::hypot(head->x - around.x, head->y - around.y) > 15.0) continue;
        if (CallBool(p, dead) || CallBool(playerPawn, hostile, p)) continue;
        sg::Candidate c{IdOf(p), *head, false};
        auto const last = std::find_if(gLastSeen.begin(), gLastSeen.end(), [&](Seen const& s) { return s.id == c.id; });
        if (last != gLastSeen.end() && dtS > 0.05) {
            c.moving = std::hypot(head->x - last->at.x, head->y - last->at.y) / dtS > 0.4;
        }
        people.push_back(c);
        seen.push_back({c.id, *head});
    }
    gPeople = std::move(people);
    gLastSeen = std::move(seen);
}

// The scheduler's pick given to the squadmate's chain (only when it changed, and only while the chain is free or ours).
void Apply(Mate& m, ue3::Object* pawn, ue3::Object* controller, ue3::Object* playerPawn, sg::Choice const& c) {
    // A squadmate's chain may not exist until its first look (ME2's henchmen read no BioLookAt on foot, 2026-12-05): the first
    // set makes it, so an unknown chain counts as a free one.
    Look const now = LookOf(pawn);
    // Ours: no target, or the one we gave at our rank (the game may aim at the same pawn at its own rank).
    bool const ours = now.target == nullptr || (m.given != nullptr && now.target == m.given && now.rank <= gSettings.rank);
    if (!ours) {
        if (!m.yielded) {
            m.yielded = true;
            ++gYields;
            log::Info("squad gaze: {}: the game's own look holds it ({} at rank {}): left alone", m.name,
                      ue3::runtime::FullName(now.target), now.rank);
        }
        m.given = nullptr;
        m.kind = sg::Kind::Rest;
        return;
    }
    if (m.yielded) {
        m.yielded = false;
        log::Info("squad gaze: {}: the game let go of its look: glancing again", m.name);
    }
    bool const samePoint = c.kind != sg::Kind::Around ||
        (std::abs(c.at.x - m.at.x) < 1e-6 && std::abs(c.at.y - m.at.y) < 1e-6 && std::abs(c.at.z - m.at.z) < 1e-6);
    if (c.kind == m.kind && c.target == m.target && samePoint && (c.kind == sg::Kind::Rest || now.target == m.given)) return;
    ue3::Object* want = nullptr;
    switch (c.kind) {
    case sg::Kind::Rest: break;
    case sg::Kind::Player: want = playerPawn; break;
    case sg::Kind::Person: want = reinterpret_cast<ue3::Object*>(static_cast<std::uintptr_t>(c.target)); break;
    case sg::Kind::Around:
        want = EnsurePoint(m, controller, c.at);
        if (want != nullptr && !PutAt(want, c.at)) want = nullptr;
        break;
    }
    if (want != nullptr && !ue3::runtime::IsAlive(want)) want = nullptr;
    m.kind = c.kind;
    m.target = c.target;
    m.at = c.at;
    if (want == now.target) {
        m.given = want;  // already there (a new point for the same stand-in: moved above)
        return;
    }
    bool const called = SetLook(pawn, want, gSettings.rank);
    Look const after = LookOf(pawn);
    bool const set = called && after.known && after.target == want;
    if (set) {
        ++gGiven;
        m.given = want;
    } else {
        ++gRefused;
        if (gRefused <= 3) {
            log::Info("squad gaze: {}: the chain did not take {} at rank {} (the call {}; the chain {}: {} at rank {})", m.name,
                      want != nullptr ? ue3::runtime::FullName(want) : std::string("no target"), gSettings.rank,
                      called ? "ran" : "failed", after.known ? "exists" : "is missing",
                      after.target != nullptr ? ue3::runtime::FullName(after.target) : std::string("none"), after.rank);
        }
    }
}

}  // namespace

void Tick(double deltaSeconds) {
    gClockS += std::max(0.0, deltaSeconds);
    RefreshSettings();
    if (!gSettings.on) {
        if (gActive) StandDown("turned off");
        gWhy = "off ([Squad] idleGaze = 0)";
        return;
    }
    if (!ue3::runtime::Up()) return;
    std::uint64_t const nowMs = GetTickCount64();
    if (gStepMs != 0 && nowMs - gStepMs < 100) return;  // 10 Hz
    gStepMs = nowMs;

    ue3::Object* const controller = player::Controller();
    ue3::Object* const playerPawn = controller != nullptr ? player::Pawn(controller) : nullptr;
    ue3::Object* const world = playerPawn != nullptr ? gWorldInfo.Read<ue3::Object*>(playerPawn).value_or(nullptr) : nullptr;
    if (world == nullptr) {
        if (gActive) StandDown("no player in a world");
        gMates.clear();
        gWorld = nullptr;
        return;
    }
    if (world != gWorld) {
        gWorld = world;
        gMates.clear();  // a new level: every kept object is gone with the old one
        gPeople.clear();
        gLastSeen.clear();
        gScheduler.Forget();
        gActive = false;
    }
    if (char const* const busy = Busy(controller)) {
        StandDown(busy);
        return;
    }

    // The squadmates near the player.
    auto const eyes = HeadOf(playerPawn);
    if (!eyes) return;
    std::vector<ue3::Object*> pawns;
    for (squad_weapons::MemberView const& mv : squad_weapons::Members()) {
        ue3::Object* const p = mv.pawn;
        if (p == nullptr || !ue3::runtime::IsAlive(p) || gHidden.ReadBool(p).value_or(false)) continue;
        auto const head = HeadOf(p);
        if (!head || std::hypot(head->x - eyes->x, head->y - eyes->y) > gSettings.nearPlayerM) continue;
        pawns.push_back(p);
        if (std::none_of(gMates.begin(), gMates.end(), [&](Mate const& m) { return m.pawn.Live() == p; })) {
            Mate m;
            m.pawn = ue3::Kept(p);
            m.name = mv.name.empty() ? ue3::runtime::FullName(p) : mv.name;
            gMates.push_back(std::move(m));
        }
    }
    std::erase_if(gMates, [&](Mate const& m) {
        ue3::Object* const p = m.pawn.Live();
        return p == nullptr || std::find(pawns.begin(), pawns.end(), p) == pawns.end();
    });
    if (gMates.empty()) {
        if (gActive) StandDown("no squadmate near");
        gWhy = "no squadmate within range";
        return;
    }
    if (!gActive) {
        gActive = true;
        gWhy = "glancing";
        log::Info("squad gaze: on: {} squadmate{} glance about", gMates.size(), gMates.size() == 1 ? "" : "s");
    }

    if (gPeopleMs == 0 || nowMs - gPeopleMs >= 500) {
        double const dtS = gPeopleMs == 0 ? 0.0 : static_cast<double>(nowMs - gPeopleMs) / 1000.0;
        gPeopleMs = nowMs;
        RefreshPeople(world, playerPawn, *eyes, dtS);
    }

    // The player's eyes and gaze: the camera's (in first person the player's head).
    sg::Input in;
    in.nowS = gClockS;
    in.havePlayer = true;
    in.playerEyes = *eyes;
    if (ue3::Object* const camera = player::Camera(controller)) {
        if (auto const pov = player::CameraPov(camera); pov && pov->location != nullptr && pov->rotation != nullptr) {
            in.playerEyes = {pov->location->x / kUnitsPerM, pov->location->y / kUnitsPerM, pov->location->z / kUnitsPerM};
            double const yaw = pov->rotation->yaw * 2.0 * kPi / 65536.0;
            double const pitch = static_cast<std::int16_t>(pov->rotation->pitch & 0xFFFF) * 2.0 * kPi / 65536.0;
            in.playerGaze = {std::cos(pitch) * std::cos(yaw), std::cos(pitch) * std::sin(yaw), std::sin(pitch)};
        }
    }
    std::vector<sg::Member> members;
    for (Mate const& m : gMates) {
        ue3::Object* const p = m.pawn.Live();
        auto const head = p != nullptr ? HeadOf(p) : std::nullopt;
        auto const rot = p != nullptr ? player::Rotation(p) : std::nullopt;
        if (!head || !rot) continue;
        members.push_back({IdOf(p), *head, rot->yaw * 2.0 * kPi / 65536.0});
    }
    in.members = members;
    in.people = gPeople;
    gScheduler.Update(in);

    for (Mate& m : gMates) {
        if (ue3::Object* const p = m.pawn.Live()) Apply(m, p, controller, playerPawn, gScheduler.Of(IdOf(p)));
    }
}

std::string Command(std::string_view args) {
    std::istringstream words{std::string(args)};
    std::string verb;
    words >> verb;
    if (verb == "on") gOverride = true;
    else if (verb == "off") gOverride = false;
    else if (verb == "auto") gOverride.reset();
    else if (!verb.empty() && verb != "status") return "usage: mevr gaze [status | on | off | auto]";
    gSettingsMs = 0;
    RefreshSettings();
    std::string out = std::format("squad gaze: {}; {}; {} looks given, {} refused, {} yields to the game's own, {} taken back, {} "
                                  "points made, {} picks",
        gSettingsText, gWhy, gGiven, gRefused, gYields, gReleased, gPointsMade, gScheduler.Picks());
    for (Mate const& m : gMates) {
        Look const look = m.pawn.Live() != nullptr ? LookOf(m.pawn.Live()) : Look{};
        out += std::format("; {}: {}{} (chain: {})", m.name, sg::Name(m.kind), m.yielded ? ", the game's look holds it" : "",
                           !look.known ? std::string("missing")
                                       : std::format("{} at rank {}", look.target != nullptr ? ue3::runtime::FullName(look.target)
                                                                                             : std::string("none"), look.rank));
    }
    return out;
}

std::string StatusJson() {
    return std::format("{{\"on\": {}, \"active\": {}, \"mates\": {}, \"given\": {}, \"refused\": {}, \"yields\": {}, \"picks\": {}}}",
        gSettings.on ? "true" : "false", gActive ? "true" : "false", gMates.size(), gGiven, gRefused, gYields, gScheduler.Picks());
}

void Shutdown() {
    if (ue3::runtime::Up()) ReleaseAll("shutdown");
    gMates.clear();
    gPeople.clear();
    gActive = false;
}

}  // namespace mevr::game::squad_gaze
