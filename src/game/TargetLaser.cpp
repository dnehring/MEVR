// SPDX-License-Identifier: MIT

// ME3 only (see the header).
#if defined(MEVR_GAME_LE3)

#include "game/TargetLaser.hpp"

#include "core/Ini.hpp"
#include "core/Log.hpp"
#include "core/WriteJournal.hpp"
#include "core/vr/SettingsFile.hpp"
#include "core/vr/TargetLaser.hpp"
#include "engine/CallFunction.hpp"
#include "engine/ProcessEvent.hpp"
#include "engine/SettingsFile.hpp"
#include "engine/XrToUnreal.hpp"
#include "game/HandAim.hpp"
#include "game/Player.hpp"
#include "game/WorldTrace.hpp"
#include "ue3/Handles.hpp"
#include "ue3/Params.hpp"
#include "ue3/Runtime.hpp"

#include <Windows.h>

#include <array>
#include <cmath>
#include <format>
#include <optional>
#include <sstream>
#include <vector>

namespace mevr::game::target_laser {
namespace {

namespace tl = vr::target_laser;

// Rows: engine/ReflectCheck CheckLe3TargetLaser. The weapon's and the beam's classes come with the mission's level.
constexpr char const* kLaserClass = "SFXWeapon_Heavy_Geth02LaserTarget";
ue3::ClassRef gLaserClass{"SFXGameContent.SFXWeapon_Heavy_Geth02LaserTarget", ue3::kEveryGame};
ue3::FieldRef gBeamEnabled{"SFXGameContent.SFXWeapon_Heavy_Geth02LaserTarget", "bBeamEnabled", ue3::kEveryGame};
ue3::FieldRef gOffline{"SFXGameContent.SFXWeapon_Heavy_Geth02LaserTarget", "bOffline", ue3::kEveryGame};
ue3::FieldRef gLaserComponent{"SFXGameContent.SFXWeapon_Heavy_Geth02LaserTarget", "LaserComponent", ue3::kEveryGame};
ue3::FieldRef gPaintLocation{"SFXGameContent.SFXWeapon_Heavy_Geth02LaserTarget", "PaintLocation", ue3::kEveryGame};
ue3::FunctionRef gBeamUpdate{"SFXGameContentLiveKismet.SFXSeqAct_ReaperFireTrace.Update", ue3::kEveryGame};
ue3::FieldRef gLinks{"Engine.SequenceOp", "VariableLinks", ue3::kEveryGame};
ue3::FieldRef gLinkProperty{gLinks, "PropertyName"};
ue3::FieldRef gLinkVariables{gLinks, "LinkedVariables"};
ue3::FieldRef gPawnWeapon{"Engine.Pawn", "Weapon", ue3::kEveryGame};
ue3::FieldRef gVelocity{"Engine.Actor", "Velocity", ue3::kEveryGame};
ue3::FunctionRef gSetLocation{"Engine.Actor.SetLocation", ue3::kEveryGame};
ue3::FieldRef gParameters{"Engine.ParticleSystemComponent", "InstanceParameters", ue3::kEveryGame};
ue3::FieldRef gParameterName{gParameters, "Name"};
ue3::FieldRef gParameterVector{gParameters, "Vector"};
ue3::ClassRef gFloatClass{"Engine.SeqVar_Float", ue3::kEveryGame};
ue3::ClassRef gBoolClass{"Engine.SeqVar_Bool", ue3::kEveryGame};
ue3::FieldRef gVarName{"Engine.SequenceVariable", "VarName", ue3::kEveryGame};
ue3::FieldRef gFloatValue{"Engine.SeqVar_Float", "FloatValue", ue3::kEveryGame};
ue3::FieldRef gBoolValue{"Engine.SeqVar_Bool", "bValue", ue3::kEveryGame};

struct Settings {
    bool handAim = true;      // [TargetLaser] handAim: the mark where the gun points; 0: the middle of the game's view
    bool easier = true;       // [TargetLaser] easier: the two numbers below; 0: the flat game's
    double coreScale = 1.5;   // [TargetLaser] coreScale: the core's radius (12 m) times this
    double turnScale = 0.7;   // [TargetLaser] turnScale: the beam's turn rate (by difficulty: 2, 7, 9 or 10 degrees a second) times this
};
Settings gSettings;
ULONGLONG gSettingsMs = 0;
std::string gSettingsText;
std::optional<bool> gAimOverride, gEasierOverride;  // `mevr laser ...`, this session

// The fight's named script variables, found once per laser.
struct Fight {
    ue3::Kept core;    // CoreRangeCheck (a float, game units)
    float coreGame = 0.0f;
    float coreOurs = 0.0f;
    ue3::Kept lock;    // LockActive
    ue3::Kept still;  // PlayerMoving: true while Shepard stands still, whatever its name says
    ue3::Kept beam;    // DeathBeamActive
};
Fight gFight;
ue3::Kept gLaser;
int gLooks = 0;
ULONGLONG gLookAt = 0;

std::uint32_t gHookEpoch = 0;
ue3::Function* gHookedTick = nullptr;
ue3::Function* gHookedUpdate = nullptr;
tl::TurnLimits gTurns;
// The script variables behind the beam actions' turn rates, as eased (to put back).
struct Eased {
    ue3::Kept variable;
    float game = 0.0f, ours = 0.0f;
};
std::vector<Eased> gEased;

struct Counts {
    unsigned held = 0, marks = 0, byView = 0, turns = 0, beamTicks = 0;
};
Counts gCounts;
struct Mark {
    ULONGLONG atMs = 0;
    ue3::Vector game{}, ours{};
    std::string what;
};
Mark gMark;
bool gLoggedMark = false;

void RefreshSettings() {
    ULONGLONG const now = GetTickCount64();
    if (gSettingsMs != 0 && now - gSettingsMs < 1000) return;
    gSettingsMs = now;
    ini::Loaded const loaded = vr::settings_file::Load(engine::SettingsFile());
    Settings s;
    if (auto const v = ini::GetNumber(loaded.file, "TargetLaser", "handAim")) s.handAim = *v != 0.0;
    if (auto const v = ini::GetNumber(loaded.file, "TargetLaser", "easier")) s.easier = *v != 0.0;
    if (auto const v = ini::GetNumber(loaded.file, "TargetLaser", "coreScale")) s.coreScale = tl::ClampCore(*v);
    if (auto const v = ini::GetNumber(loaded.file, "TargetLaser", "turnScale")) s.turnScale = tl::ClampTurn(*v);
    if (gAimOverride) s.handAim = *gAimOverride;
    if (gEasierOverride) s.easier = *gEasierOverride;
    gSettings = s;
    std::string const text = std::format("handAim {} (the mark where the gun points), easier {}: coreScale {:.2f}, turnScale {:.2f}",
        s.handAim ? 1 : 0, s.easier ? 1 : 0, s.coreScale, s.turnScale);
    if (text != gSettingsText) {
        gSettingsText = text;
        log::Info("target laser: [TargetLaser] {}", text);
    }
}

bool MoveMark(ue3::Object* mark, ue3::Vector const& to) {
    ue3::Function* const fn = gSetLocation.Get();
    if (fn == nullptr || !ue3::runtime::IsAlive(mark)) return false;
    ue3::Params p(ue3::runtime::Get(), fn);
    if (!p.Valid() || !p.Set("NewLocation", to)) return false;
    return ue3::runtime::Call(mark, fn, p);
}

// The weapon has just marked the middle of the game's view: the same trace from the gun, and the beam's end and the mark there.
void AfterLaserTick(ue3::Object* weapon, ue3::Function*, void*, void*) {
    if (!gSettings.handAim || weapon != gLaser.Raw() || gLaser.Live() == nullptr) return;
    if (!gBeamEnabled.ReadBool(weapon).value_or(false)) return;
    ue3::Object* const pawn = player::Pawn(player::Controller());
    auto const line = hand_aim::GunLine();
    if (pawn == nullptr || !line) {
        ++gCounts.byView;  // no gun line (controllers lost): the game's own mark stays
        return;
    }
    auto const at = [](engine::UnrealVector const& v) {
        return ue3::Vector{static_cast<float>(v.x), static_cast<float>(v.y), static_cast<float>(v.z)};
    };
    engine::UnrealVector const& o = line->from;
    engine::UnrealVector const& d = line->direction;
    ue3::Vector target = at({o.x + d.x * tl::kReachUnits, o.y + d.y * tl::kReachUnits, o.z + d.z * tl::kReachUnits});
    auto const hit = world_trace::Along(pawn, at(o), target, true, {}, 1);  // 1: as the game's own trace here, a bullet's
    if (hit) target = hit->location;

    ue3::Object* const mark = gPaintLocation.Read<ue3::Object*>(weapon).value_or(nullptr);
    if (mark != nullptr) gMark.game = player::Location(mark).value_or(ue3::Vector{});
    // The beam's end and its dot: the two vector parameters the game has just set, both the same place.
    ue3::Object* const beam = gLaserComponent.Read<ue3::Object*>(weapon).value_or(nullptr);
    if (ue3::runtime::IsAlive(beam)) {
        auto const list = gParameters.ElementsOf(beam, 64);
        for (std::int32_t i = 0; list && i < list->count; ++i) {
            void* const element = list->At(i);
            auto const name = gParameterName.Read<ue3::Name>(element);
            ue3::Vector* const value = gParameterVector.In<ue3::Vector>(element);
            if (!name || value == nullptr) continue;
            std::string const text = ue3::runtime::NameText(*name);
            if (text != "BeamEndLocation" && text != "DotLocation") continue;
            *value = target;
            write_journal::Wrote("TargetLaser.beam", value);
        }
    }
    if (mark != nullptr) MoveMark(mark, target);
    ++gCounts.marks;
    gMark.atMs = GetTickCount64();
    gMark.ours = target;
    gMark.what = hit ? ue3::runtime::FullName(hit->actor) : std::string("nothing (the ray's end)");
    if (!gLoggedMark) {
        gLoggedMark = true;
        log::Info("target laser: the mark by the gun: ({:.0f}, {:.0f}, {:.0f}) on {}; the game's own was ({:.0f}, {:.0f}, {:.0f})", target.x,
            target.y, target.z, gMark.what, gMark.game.x, gMark.game.y, gMark.game.z);
    }
}

// While firing, the weapon's state has a Tick of its own that calls this one from script (never through ProcessEvent).
void AfterLaserScriptTick(ue3::Object* weapon, ue3::Function* fn, void*) { AfterLaserTick(weapon, fn, nullptr, nullptr); }

// The script variable an action's TurnLimit comes from.
ue3::Object* TurnVariable(ue3::Object* action) {
    auto const links = gLinks.ElementsOf(action, 32);
    for (std::int32_t i = 0; links && i < links->count; ++i) {
        void* const link = links->At(i);
        auto const name = gLinkProperty.Read<ue3::Name>(link);
        if (!name || ue3::runtime::NameText(*name) != "TurnLimit") continue;
        auto const variables = gLinkVariables.ElementsOf(link, 8);
        if (!variables || variables->count < 1 || variables->stride != static_cast<int>(sizeof(ue3::Object*))) return nullptr;
        ue3::Object* const variable = *static_cast<ue3::Object**>(variables->At(0));
        return ue3::runtime::IsAlive(variable) ? variable : nullptr;
    }
    return nullptr;
}

// The Reaper's beam, each time it moves: its turn rate, once each time the script picks a new one (by difficulty, by round). The
// engine copies the linked script variable into the action before every Update, so the variable is what is eased, not the action.
void AfterBeamUpdate(ue3::Object* action, ue3::Function*, void*, void*) {
    if (action == nullptr) return;
    ++gCounts.beamTicks;
    ue3::Object* const variable = TurnVariable(action);
    float* const limit = variable != nullptr ? gFloatValue.In<float>(variable) : nullptr;
    if (limit == nullptr) return;
    float const was = *limit;
    float const wanted = gTurns.Next(variable, was, gSettings.easier ? gSettings.turnScale : 1.0);
    if (wanted == was) return;
    *limit = wanted;
    write_journal::Wrote("TargetLaser.turnLimit", limit);
    std::erase_if(gEased, [variable](Eased const& e) { return e.variable.Raw() == variable || e.variable.Live() == nullptr; });
    if (wanted < was) gEased.push_back({ue3::Kept(variable), was, wanted});
    ++gCounts.turns;
    log::Info("target laser: the Reaper's beam turns {:.2f} degrees a second (was {:.2f})", wanted, was);
}

void AfterBeamScriptUpdate(ue3::Object* action, ue3::Function* fn, void*) { AfterBeamUpdate(action, fn, nullptr, nullptr); }

// Both functions stream in with the mission: looked up again after each world change (game/BioticGod's Hook).
void Hook(ue3::Object* weapon) {
    std::uint32_t const epoch = ue3::detail::HandleEpoch();
    if (gHookEpoch != epoch) {
        gHookEpoch = epoch;
        gHookedTick = gHookedUpdate = nullptr;
    }
    ue3::Reflection& r = ue3::runtime::Get();
    if (ue3::Function* const fn = r.FindFunction(r.ClassOf(weapon), "Tick"); fn != nullptr && fn != gHookedTick) {
        engine::process_event::AddPostHandler(fn, &AfterLaserTick);
        engine::call_function::AddPostHandler(fn, &AfterLaserScriptTick);
        gHookedTick = fn;
        log::Info("target laser: watching {}", ue3::runtime::FullName(fn));
    }
    gBeamUpdate.Reset();
    if (ue3::Function* const fn = gBeamUpdate.Get(); fn != nullptr && fn != gHookedUpdate) {
        engine::process_event::AddPostHandler(fn, &AfterBeamUpdate);
        engine::call_function::AddPostHandler(fn, &AfterBeamScriptUpdate);
        gHookedUpdate = fn;
        log::Info("target laser: watching {}", gBeamUpdate.Path());
    }
}

// The fight's variables by their script names (one walk of the objects; the tower's use of the laser has none of them).
void LookForFight() {
    ue3::Reflection& r = ue3::runtime::Get();
    ue3::Class* const floats = gFloatClass.Get();
    ue3::Class* const bools = gBoolClass.Get();
    if (floats == nullptr || bools == nullptr) return;
    for (std::int32_t i = 0, n = r.ObjectCount(); i < n; ++i) {
        ue3::Object* const o = r.ObjectAt(i);
        if (o == nullptr) continue;
        ue3::Class* const cls = r.ClassOf(o);
        if ((cls != floats && cls != bools) || !r.IsAlive(o)) continue;
        auto const name = gVarName.Read<ue3::Name>(o);
        if (!name) continue;
        std::string const text = ue3::runtime::NameText(*name);
        if (cls == floats && text == "CoreRangeCheck") {
            gFight.core = ue3::Kept(o);
            gFight.coreGame = gFloatValue.Read<float>(o).value_or(0.0f);
        } else if (cls == bools && text == "LockActive") {
            gFight.lock = ue3::Kept(o);
        } else if (cls == bools && text == "PlayerMoving") {
            gFight.still = ue3::Kept(o);
        } else if (cls == bools && text == "DeathBeamActive") {
            gFight.beam = ue3::Kept(o);
        }
    }
    if (gFight.core.Raw() != nullptr) {
        log::Info("target laser: the Reaper fight: the core's radius {:.0f} units", gFight.coreGame);
    }
}

void StepCore() {
    ue3::Object* const core = gFight.core.Live();
    float* const value = core != nullptr ? gFloatValue.In<float>(core) : nullptr;
    if (value == nullptr || gFight.coreGame <= 0.0f) return;
    float const wanted = gSettings.easier ? static_cast<float>(gFight.coreGame * gSettings.coreScale) : gFight.coreGame;
    if (*value == wanted) return;
    float const was = *value;
    *value = wanted;
    gFight.coreOurs = wanted;
    write_journal::Wrote("TargetLaser.core", value);
    log::Info("target laser: the core's radius {:.0f} -> {:.0f} units", was, wanted);
}

// A hot reload or a switched-off feature leaves the fight as the game made it.
void PutBack() {
    if (ue3::Object* const core = gFight.core.Live(); core != nullptr && gFight.coreGame > 0.0f) {
        if (float* const value = gFloatValue.In<float>(core); value != nullptr && *value == gFight.coreOurs) {
            *value = gFight.coreGame;
            write_journal::Wrote("TargetLaser.core (back)", value);
        }
    }
    gFight = Fight{};
    for (Eased& e : gEased) {
        ue3::Object* const variable = e.variable.Live();
        float* const limit = variable != nullptr ? gFloatValue.In<float>(variable) : nullptr;
        if (limit == nullptr || *limit != e.ours) continue;
        *limit = e.game;
        write_journal::Wrote("TargetLaser.turnLimit (back)", limit);
    }
    gEased.clear();
}

std::optional<bool> Flag(ue3::Kept& kept) {
    ue3::Object* const o = kept.Live();
    auto const v = o != nullptr ? gBoolValue.Read<std::int32_t>(o) : std::nullopt;
    return v ? std::optional<bool>(*v != 0) : std::nullopt;
}

}  // namespace

void Tick() {
    if (!ue3::runtime::Up()) return;
    ue3::Object* const pawn = player::Pawn(player::Controller());
    ue3::Object* const weapon = pawn != nullptr ? gPawnWeapon.Read<ue3::Object*>(pawn).value_or(nullptr) : nullptr;
    ULONGLONG const now = GetTickCount64();
    if (weapon == nullptr || weapon != gLaser.Live()) {
        if (gLaser.Raw() != nullptr) {
            log::Info("target laser: put away: {} marks by the gun, {} by the view", gCounts.marks, gCounts.byView);
            PutBack();
            gLaser = {};
            gLooks = 0;
        }
        // The class exists only once the mission's level is in memory: looked up twice a second.
        if (weapon == nullptr || now < gLookAt || !ue3::runtime::IsAlive(weapon)) return;
        gLookAt = now + 500;
        ue3::Reflection& r = ue3::runtime::Get();
        if (r.NameText(r.ClassOf(weapon)) != kLaserClass) return;
        // A reload brings the level's classes back after the index of names was built, and the object count can come out the
        // same: rebuilt here (gotchas/stale-class-index), and this module's handles on them with it.
        r.ForgetClassIndex();
        gLaserClass.Reset();
        if (gLaserClass.Get() == nullptr) return;
        for (ue3::FieldRef* const f : {&gBeamEnabled, &gOffline, &gLaserComponent, &gPaintLocation}) f->Reset();
        gLaser = ue3::Kept(weapon);
        gLoggedMark = false;
        ++gCounts.held;
        log::Info("target laser: in the hand ({})", ue3::runtime::FullName(weapon));
    }
    RefreshSettings();
    if (now >= gLookAt) {
        gLookAt = now + 2000;
        Hook(weapon);
        if (gFight.core.Live() == nullptr && gLooks < 5) {
            ++gLooks;
            LookForFight();
        }
    }
    StepCore();
}

bool Is(ue3::Object* weapon) {
    if (!ue3::runtime::Up() || !ue3::runtime::IsAlive(weapon)) return false;
    if (weapon == gLaser.Live()) return true;
    ue3::Reflection& r = ue3::runtime::Get();
    return r.NameText(r.ClassOf(weapon)) == kLaserClass;
}

std::string StatusJson() {
    auto const flag = [](std::optional<bool> b) { return !b ? "null" : *b ? "true" : "false"; };
    ue3::Object* const laser = gLaser.Live();
    ue3::Object* const pawn = player::Pawn(player::Controller());
    auto const v = pawn != nullptr ? gVelocity.Read<ue3::Vector>(pawn) : std::nullopt;
    double const speed = v ? std::hypot(static_cast<double>(v->x), static_cast<double>(v->y), static_cast<double>(v->z)) : 0.0;
    ue3::Object* const core = gFight.core.Live();
    std::string text = std::format("{{\"held\":{},\"firing\":{},\"offline\":{},\"handAim\":{},\"easier\":{},", flag(laser != nullptr),
        flag(laser != nullptr ? gBeamEnabled.ReadBool(laser) : std::nullopt), flag(laser != nullptr ? gOffline.ReadBool(laser) : std::nullopt),
        flag(gSettings.handAim), flag(gSettings.easier));
    text += std::format("\"lock\":{},\"still\":{},\"speed\":{:.2f},\"deathBeam\":{},\"coreRadius\":{:.0f},", flag(Flag(gFight.lock)),
        flag(Flag(gFight.still)), speed, flag(Flag(gFight.beam)), core != nullptr ? gFloatValue.Read<float>(core).value_or(0.0f) : 0.0f);
    text += std::format("\"mark\":[{:.0f},{:.0f},{:.0f}],\"gameMark\":[{:.0f},{:.0f},{:.0f}],\"on\":\"{}\",\"marks\":{},\"byView\":{},\"turns\":{},\"beamTicks\":{}}}",
        gMark.ours.x, gMark.ours.y, gMark.ours.z, gMark.game.x, gMark.game.y, gMark.game.z, gMark.what,
        gCounts.marks, gCounts.byView, gCounts.turns, gCounts.beamTicks);
    return text;
}

void LogStats() {
    if (gCounts.held == 0) return;
    log::Info("    target laser: {}, {} marks by the gun, {} by the view, {} turn rates eased", gLaser.Raw() != nullptr ? "in the hand" : "away", gCounts.marks,
        gCounts.byView, gCounts.turns);
}

std::string Command(std::string const& arguments) {
    std::istringstream words(arguments);
    std::string verb, value;
    words >> verb >> value;
    if (verb.empty() || verb == "status") return "target laser: " + StatusJson();
    std::optional<bool>* const which = verb == "aim" ? &gAimOverride : verb == "easier" ? &gEasierOverride : nullptr;
    if (which == nullptr || (value != "on" && value != "off" && value != "auto")) {
        return "usage: mevr laser [status | aim on|off|auto | easier on|off|auto]";
    }
    *which = value == "auto" ? std::nullopt : std::optional<bool>(value == "on");
    gSettingsMs = 0;
    RefreshSettings();
    return "target laser: " + gSettingsText;
}

void Shutdown() {
    PutBack();
    gLaser = {};
}

} // namespace mevr::game::target_laser

#endif // MEVR_GAME_LE3
