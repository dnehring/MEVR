// SPDX-License-Identifier: MIT
#include "game/QaCombo.hpp"

#include "core/Log.hpp"
#include "core/WriteJournal.hpp"
#include "core/vr/TestRequest.hpp"
#include "engine/Engine.hpp"
#include "game/Player.hpp"
#include "game/PowerWheel.hpp"
#include "game/SquadWeapons.hpp"
#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
#include "game/SequelPowers.hpp"
#endif
#include "ue3/Handles.hpp"
#include "ue3/Memory.hpp"
#include "ue3/Params.hpp"
#include "ue3/Reflect.hpp"
#include "ue3/Runtime.hpp"

#include <cctype>
#include <cstdint>
#include <cmath>
#include <format>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

namespace mevr::game::qa_combo {
namespace {

namespace json = vr::test_request;

#if defined(MEVR_GAME_LE1)
constexpr char kGame[] = "LE1";
#elif defined(MEVR_GAME_LE2)
constexpr char kGame[] = "LE2";
#else
constexpr char kGame[] = "LE3";
#endif

// The carried weapons (every game): the pawn's inventory chain. Rows: engine/ReflectCheck's CheckLe2Squad (LE2), and LE1's and
// LE3's own InvManager rows.
ue3::FieldRef gInvManager{"Engine.Pawn", "InvManager", ue3::kEveryGame};
ue3::FieldRef gInventoryChain{"Engine.InventoryManager", "InventoryChain", ue3::kEveryGame};
ue3::FieldRef gNextInventory{"Engine.Inventory", "Inventory", ue3::kEveryGame};
ue3::FieldRef gWeapon{"Engine.Pawn", "Weapon", ue3::kEveryGame};
// `place`: the game's own Actor.SetLocation (the pawn) and SetRotation (the pawn and its controller). Rows: every game's
// Engine.Actor.SetLocation / SetRotation in engine/ReflectCheck.
ue3::FunctionRef gSetLocation{"Engine.Actor.SetLocation", ue3::kEveryGame};
ue3::FunctionRef gSetRotation{"Engine.Actor.SetRotation", ue3::kEveryGame};

#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
// The game's own grant (research/88 section 4): SFXPowerManager's AddPower and GetPowerByClass on both sequels, the class loaded
// as the game loads a career's (SFXEngine.LoadSeekFreeObject through BIOEngine.ini's DynamicLoadMapping). Rows:
// engine/ReflectCheck's CheckQaCombo.
ue3::FunctionRef gAddPower{"SFXGame.SFXPowerManager.AddPower", ue3::kEveryGame};
ue3::FunctionRef gGetPowerByClass{"SFXGame.SFXPowerManager.GetPowerByClass", ue3::kEveryGame};
#if defined(MEVR_GAME_LE2)
ue3::FunctionRef gLoadSeekFree{"SFXGame.SFXEngine.LoadSeekFreeObject", ue3::kEveryGame};  // ME3 has none
#endif
ue3::FunctionRef gDynamicLoad{"Core.Object.DynamicLoadObject", ue3::kEveryGame};
ue3::ClassRef gClassClass{"Core.Class", ue3::kEveryGame};
#if defined(MEVR_GAME_LE3)
ue3::FieldRef& gRank = le3_powers::rank;
ue3::FieldRef& gPowerName = le3_powers::name;
ue3::FieldRef gEvolvedChoices{"SFXGame.SFXPowerCustomActionBase", "EvolvedChoices", ue3::kEveryGame};
#else
ue3::FieldRef& gRank = sequel_powers::rank;
ue3::FieldRef& gPowerName = sequel_powers::name;
#endif
#endif

[[maybe_unused]] std::string Lower(std::string text) {
    for (char& c : text) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return text;
}

// "Class SFXGame.SFXPawn_PlayerVanguard" -> "SFXGame.SFXPawn_PlayerVanguard"; "SFXPawn_PlayerVanguard_0" for an object.
std::string ClassPath(ue3::Object const* object) {
    if (object == nullptr) return "None";
    std::string full = ue3::runtime::FullName(reinterpret_cast<ue3::Object const*>(ue3::runtime::Get().ClassOf(object)));
    auto const space = full.find(' ');
    return space == std::string::npos ? full : full.substr(space + 1);
}

// "World BioP_ProFre.TheWorld" -> "BioP_ProFre.TheWorld" (as `mevr state` prints it, its class word dropped).
std::string WithoutClass(std::string const& full) {
    auto const space = full.find(' ');
    return space == std::string::npos ? full : full.substr(space + 1);
}

[[maybe_unused]] std::string Short(std::string const& path) {
    auto const dot = path.rfind('.');
    return dot == std::string::npos ? path : path.substr(dot + 1);
}

std::string WeaponsJson(ue3::Object* pawn) {
    std::string out;
    ue3::Object* const manager = gInvManager.Read<ue3::Object*>(pawn).value_or(nullptr);
    ue3::Object* item = ue3::runtime::IsAlive(manager) ? gInventoryChain.Read<ue3::Object*>(manager).value_or(nullptr) : nullptr;
    for (int n = 0; n < 32 && ue3::runtime::IsAlive(item); ++n) {
        out += (out.empty() ? "" : ", ") + json::JsonString(ClassPath(item));
        item = gNextInventory.Read<ue3::Object*>(item).value_or(nullptr);
    }
    return "[" + out + "]";
}

#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
std::string PowerNameOf(ue3::Object* power) {
    auto const name = gPowerName.Read<ue3::Name>(power);
    return name ? ue3::runtime::NameText(*name) : std::string("None");
}

std::string PowersJson(ue3::Object* pawn) {
    std::string out;
    sequel_powers::ForEach(pawn, [&](ue3::Object* power) {
        std::string row = std::format("{{\"name\": {}, \"class\": {}, \"rank\": {}", json::JsonString(PowerNameOf(power)),
            json::JsonString(ClassPath(power)), json::JsonNumber(gRank.Read<float>(power).value_or(-1.0f)));
#if defined(MEVR_GAME_LE3)
        if (auto const* choices = gEvolvedChoices.In<int>(power)) {
            row += std::format(", \"evolvedChoices\": [{}, {}, {}, {}, {}, {}]", choices[0], choices[1], choices[2], choices[3],
                choices[4], choices[5]);
        }
#else
        // ForEach hands over the evolved instance where the manager has one: its class differs from the base's.
        row += std::format(", \"evolved\": {}", Lower(ClassPath(power)).find("evolved") != std::string::npos ? "true" : "false");
#endif
        out += (out.empty() ? "" : ", ") + row + "}";
    });
    return "[" + out + "]";
}

// A class by its short name among GObjects' classes (the class class's instances): right after a seek-free load FindClass's
// index can miss it (the power VFX session, 2026-11-23); taken in the same call, before a collection frees the unheld package.
[[maybe_unused]] ue3::Class* ScanClass(std::string const& path) {
    ue3::Reflection& r = ue3::runtime::Get();
    ue3::Class* const classClass = gClassClass.Get();
    if (classClass == nullptr) return nullptr;
    std::string const name = Short(path);
    for (std::int32_t i = 0, n = r.ObjectCount(); i < n; ++i) {
        ue3::Object* const object = r.ObjectAt(i);
        if (object == nullptr || r.ClassOf(object) != classClass || r.NameText(object) != name) continue;
        if (ClassPath(object) == "Core.Class") return reinterpret_cast<ue3::Class*>(object);
    }
    return nullptr;
}

// The class by path: in memory, else loaded the way the game loads a career's class (research/88 section 4).
ue3::Class* LoadClass(std::string const& path, std::string const& package, std::string& how) {
    ue3::Reflection& r = ue3::runtime::Get();
    if (ue3::Class* const cls = r.FindClass(path)) {
        how = "in memory";
        return cls;
    }
    ue3::Object* const engine = ue3::runtime::GameEngine();
#if defined(MEVR_GAME_LE2)
    // ME2: the game's own SFXEngine.LoadSeekFreeObject through BIOEngine.ini's DynamicLoadMapping (the class package first).
    auto loadSeekFree = [&](std::string const& name) -> ue3::Class* {
        ue3::Function* const fn = gLoadSeekFree.Get();
        if (fn == nullptr || engine == nullptr || gClassClass.Get() == nullptr) return nullptr;
        ue3::Params load(r, fn);
        ue3::memory::OwnedString const text(ue3::memory::Widen(name));
        load.Set("ObjectName", text.Get());
        load.Set("ObjectClass", reinterpret_cast<ue3::Object*>(gClassClass.Get()));
        ue3::runtime::Call(engine, fn, load);
        ue3::Object* const loaded = load.Return<ue3::Object*>().value_or(nullptr);
        log::Info("qa: SFXEngine.LoadSeekFreeObject({}) -> {}", name, ue3::runtime::FullName(loaded));
        r.ForgetClassIndex();  // the new package's classes (the index was built without them)
        ue3::Class* const found = r.FindClass(path);
        return found != nullptr ? found : ScanClass(path);
    };
    if (!package.empty()) {
        if (ue3::Class* const cls = loadSeekFree(package)) {
            how = "loaded with " + package;
            return cls;
        }
    }
    if (ue3::Class* const cls = loadSeekFree(path)) {
        how = "loaded by its own mapping";
        return cls;
    }
#else
    (void)package;  // ME3 has no SFXEngine.LoadSeekFreeObject (only its Replicate... form): DynamicLoadObject alone
#endif
    if (ue3::Function* const fn = gDynamicLoad.Get(); fn != nullptr && engine != nullptr && gClassClass.Get() != nullptr) {
        ue3::Params load(r, fn);
        ue3::memory::OwnedString const text(ue3::memory::Widen(path));
        load.Set("ObjectName", text.Get());
        load.Set("ObjectClass", reinterpret_cast<ue3::Object*>(gClassClass.Get()));
        load.SetBool("MayFail", true);
        ue3::runtime::Call(engine, fn, load);
        r.ForgetClassIndex();
        if (ue3::Class* const cls = reinterpret_cast<ue3::Class*>(load.Return<ue3::Object*>().value_or(nullptr))) {
            how = "DynamicLoadObject";
            return cls;
        }
    }
    how = "not loaded (no mapping takes it: give the class package, ME2's SFXGamePawns.SFXCharacterClass_<Class>)";
    return nullptr;
}

std::string Power(std::istringstream& words) {
    std::string path, package;
    float rank = 1.0f;
    words >> path;
    if (!(words >> rank)) rank = 1.0f;
    words >> package;
    if (path.empty() || !std::isfinite(rank) || rank < 0.0f || rank > 6.0f) {
        return "qa: usage: mevr qa power <Package.Class> [rank] [class package object]";
    }
    ue3::Object* const pawn = player::BioPawn(player::Controller());
    ue3::Object* const manager = pawn != nullptr ? sequel_powers::ManagerOf(pawn) : nullptr;
    if (!ue3::runtime::IsAlive(manager)) return "qa: no player pawn with a power manager";
    std::string how;
    ue3::Class* const cls = LoadClass(path, package, how);
    if (cls == nullptr) return "qa: power " + path + ": " + how;
    ue3::Reflection& r = ue3::runtime::Get();
    ue3::Object* power = nullptr;
    bool added = false;
    if (ue3::Function* const get = gGetPowerByClass.Get()) {
        ue3::Params parms(r, get);
        parms.Set("PowerClass", reinterpret_cast<ue3::Object*>(cls));
        if (ue3::runtime::Call(manager, get, parms)) power = parms.Return<ue3::Object*>().value_or(nullptr);
    }
    if (power == nullptr) {
        ue3::Function* const add = gAddPower.Get();
        if (add == nullptr) return "qa: SFXPowerManager.AddPower not found";
        ue3::Params parms(r, add);
        parms.Set("PowerClass", reinterpret_cast<ue3::Object*>(cls));
        ue3::runtime::Call(manager, add, parms);
        power = parms.Return<ue3::Object*>().value_or(nullptr);
        added = power != nullptr;
    }
    if (!ue3::runtime::IsAlive(power)) return std::format("qa: power {} ({}): AddPower gave nothing", path, how);
    float before = gRank.Read<float>(power).value_or(-1.0f);
    if (float* const slot = gRank.In<float>(power); slot != nullptr && before != rank) {
        *slot = rank;
        write_journal::Wrote("QaCombo.Rank", slot, sizeof(float));
    }
    log::Info("qa: power {} ({}): {}, rank {} -> {}", path, how, added ? "added through SFXPowerManager.AddPower" : "already there", before,
        rank);
    return std::format("qa: power {} ({}): {} {}, rank {} -> {}", path, how, added ? "added" : "already there",
        ue3::runtime::FullName(power), before, rank);
}

std::string Rank(std::istringstream& words) {
    std::string which;
    float rank = -1.0f;
    words >> which >> rank;
    if (which.empty() || !std::isfinite(rank) || rank < 0.0f || rank > 6.0f) return "qa: usage: mevr qa rank <PowerName|Class> <rank>";
    ue3::Object* const pawn = player::BioPawn(player::Controller());
    if (pawn == nullptr) return "qa: no player pawn";
    std::string const want = Lower(which);
    std::string out;
    sequel_powers::ForEach(pawn, [&](ue3::Object* power) {
        if (!out.empty()) return;
        std::string const cls = ClassPath(power);
        if (Lower(PowerNameOf(power)) != want && Lower(cls) != want && Lower(Short(cls)) != want) return;
        float* const slot = gRank.In<float>(power);
        if (slot == nullptr) {
            out = "qa: " + cls + ": no Rank field";
            return;
        }
        float const before = *slot;
        *slot = rank;
        write_journal::Wrote("QaCombo.Rank", slot, sizeof(float));
        out = std::format("qa: {} ({}) rank {} -> {}", PowerNameOf(power), cls, before, rank);
        log::Info("{}", out);
    });
    return out.empty() ? "qa: the player has no power " + which + " (mevr qa status lists them)" : out;
}
#endif

std::string Place(std::istringstream& words) {
    float x = 0.0f, y = 0.0f, z = 0.0f, yaw = 0.0f;
    if (!(words >> x >> y >> z) || !std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z)) {
        return "qa: usage: mevr qa place <x> <y> <z> [yaw degrees]";
    }
    bool const turn = static_cast<bool>(words >> yaw) && std::isfinite(yaw);
    ue3::Object* const controller = player::Controller();
    ue3::Object* const pawn = controller != nullptr ? player::Pawn(controller) : nullptr;
    ue3::Function* const move = gSetLocation.Get();
    if (pawn == nullptr || move == nullptr) return "qa: no player pawn or Actor.SetLocation";
    ue3::Params parms(ue3::runtime::Get(), move);
    parms.Set("NewLocation", ue3::Vector{x, y, z});
    bool const moved = ue3::runtime::Call(pawn, move, parms) && parms.ReturnBool().value_or(false);
    std::string out = std::format("qa: Actor.SetLocation({:.0f}, {:.0f}, {:.0f}) {}", x, y, z, moved ? "moved the pawn" : "refused (blocked?)");
    if (turn) {
        if (ue3::Function* const rotate = gSetRotation.Get()) {
            ue3::Rotator const facing{0, static_cast<std::int32_t>(std::lround(yaw * 65536.0 / 360.0)) & 0xFFFF, 0};
            for (ue3::Object* actor : {pawn, controller}) {
                ue3::Params turnParms(ue3::runtime::Get(), rotate);
                turnParms.Set("NewRotation", facing);
                ue3::runtime::Call(actor, rotate, turnParms);
            }
            out += std::format(", facing {:.0f} deg", yaw);
        }
    }
    log::Info("{}", out);
    return out;
}

std::string Status() {
    ue3::Object* const controller = player::Controller();
    ue3::Object* const pawn = controller != nullptr ? player::BioPawn(controller) : nullptr;
    void const* const world = engine::World();
    std::string place = "null";
    if (pawn != nullptr) {
        auto const at = player::Location(pawn);
        auto const facing = player::Rotation(pawn);
        if (at) {
            place = std::format("{{\"x\": {}, \"y\": {}, \"z\": {}, \"yaw\": {}}}", json::JsonNumber(at->x), json::JsonNumber(at->y),
                json::JsonNumber(at->z), facing ? json::JsonNumber((facing->yaw & 0xFFFF) * 360.0 / 65536.0) : std::string("null"));
        }
    }
    std::string const powers =
#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
        pawn != nullptr ? PowersJson(pawn) : std::string("[]");
#else
        "[]";  // ME1's are the wheel's roster (its talents' powers)
#endif
    ue3::Object* const weapon = pawn != nullptr ? gWeapon.Read<ue3::Object*>(pawn).value_or(nullptr) : nullptr;
    return std::format("{{\"game\": {}, \"world\": {}, \"pawnClass\": {}, \"place\": {}, \"powers\": {}, \"weapons\": {}, "
                       "\"currentWeapon\": {}, \"wheel\": {}, \"squad\": {}}}",
        json::JsonString(kGame),
        json::JsonString(world != nullptr ? WithoutClass(ue3::runtime::FullName(static_cast<ue3::Object const*>(world))) : std::string("None")),
        json::JsonString(pawn != nullptr ? ClassPath(pawn) : std::string("None")), place, powers,
        pawn != nullptr ? WeaponsJson(pawn) : std::string("[]"), json::JsonString(ClassPath(weapon)), power_wheel::StatusJson(),
        squad_weapons::StatusJson());
}

} // namespace

std::string Command(std::string_view args) {
    std::istringstream words{std::string(args)};
    std::string verb;
    words >> verb;
    if (!ue3::runtime::Up()) return "qa: the reflection layer is down";
    if (verb == "status" || verb.empty()) return Status();
    if (verb == "place") return Place(words);
#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
    if (verb == "power") return Power(words);
    if (verb == "rank") return Rank(words);
#else
    if (verb == "power" || verb == "rank") {
        return "qa: ME1's powers are bonus talents through the game's console: GiveBonusTalent <BonusID>, ScaleTalentByIncrement <BonusID> <rank>";
    }
#endif
    return "qa: mevr qa status | place <x> <y> <z> [yaw] | power <Package.Class> [rank] [class package] | rank <PowerName|Class> <rank>";
}

} // namespace mevr::game::qa_combo
