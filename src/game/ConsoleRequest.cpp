// SPDX-License-Identifier: MIT
#include "game/ConsoleRequest.hpp"
#include "game/CaptureHold.hpp"
#include "game/LensEffects.hpp"
#include "game/Knockdown.hpp"
#include "game/HitReaction.hpp"
#include "game/MountedGun.hpp"
#include "game/ArmIk.hpp"
#include "game/CameraProbe.hpp"
#include "game/CameraShake.hpp"
#include "game/PowerVfx.hpp"
#include "game/QaCombo.hpp"
#include "game/BodyBase.hpp"
#include "game/BodyProbe.hpp"
#include "game/CollarCap.hpp"
#include "game/ConversationWorld.hpp"
#include "game/SequelConversationWorld.hpp"
#include "game/SceneAction.hpp"
#include "game/SkycarSeat.hpp"
#include "game/SkycarShell.hpp"
#include "game/HammerheadScope.hpp"
#include "game/ConversationExit.hpp"
#include "game/ConversationFlow.hpp"
#include "game/AuthoredMoment.hpp"

#include "game/SquadContext.hpp"
#include "game/SquadOrders.hpp"
#include "game/SquadPlace.hpp"
#include "game/SquadPowerWheel.hpp"
#include "game/SquadWeapons.hpp"
#include "game/Sprint.hpp"
#include "game/Voice.hpp"
#include "game/VrCover.hpp"

#include "core/Ini.hpp"
#include "core/Log.hpp"
#include "engine/Engine.hpp"
#include "engine/Skeleton.hpp"
#include "ue3/Handles.hpp"
#include "ue3/Memory.hpp"
#include "game/CallTrace.hpp"
#include "game/CockpitProbe.hpp"
#include "game/MakoGunner.hpp"
#include "game/GalaxyDump.hpp"
#include "game/HoloProbe.hpp"
#include "game/ArmFxProbe.hpp"
#include "game/GuiCursor.hpp"
#include "game/ScreenReticle.hpp"
#include "game/UiWorldFigure.hpp"
#include "game/InventoryProbe.hpp"
#include "game/GalaxyMap.hpp"
#include "game/GameMenuRequest.hpp"
#include "game/GunKick.hpp"
#include "game/AnimDriver.hpp"
#include "game/SquadGaze.hpp"
#include "game/DanceStage.hpp"
#include "game/Hair.hpp"
#include "game/HairLook.hpp"
#include "game/GunHand.hpp"
#include "game/HandContact.hpp"
#include "game/CombatStance.hpp"
#include "game/Holsters.hpp"
#include "game/Melee.hpp"
#include "game/OmniTool.hpp"
#include "game/WorldUi.hpp"
#include "game/Player.hpp"
#include "game/Le3WeaponAmmo.hpp"
#include "game/Le3Galaxy.hpp"
#include "game/Le3GalaxyProjector.hpp"
#include "game/Le3GalaxyRetention.hpp"
#include "game/Le3GalaxyCapture.hpp"
#if defined(MEVR_GAME_LE2)
#include "game/Le2GalaxyCapture.hpp"
#endif
#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
#include "game/FocusPause.hpp"  // `mevr focus` (research/95 section 2)
#endif
#include "game/PowerWheel.hpp"
#include "game/SoundPlace.hpp"
#include "game/Spectator.hpp"
#include "game/Thespian.hpp"
#include "game/Throwables.hpp"
#include "game/Traversal.hpp"
#include "game/Vent.hpp"
#include "game/Reload.hpp"
#include "game/ZoomedShots.hpp"
#include "game/SequelCooldowns.hpp"
#include "game/BioticGod.hpp"
#include "game/PausedBody.hpp"
#include "game/PoseCovers.hpp"
#include "core/WriteJournal.hpp"
#if defined(MEVR_GAME_LE2) && defined(MEVR_MOD_DLL)
#include "game/PlotEdit.hpp"
#endif
#include "mod/GameplayActions.hpp"

#include <Windows.h>
#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
#include <ShlObj.h>  // SHGetKnownFolderPath: "mevr save"'s career folder (ME2, ME3)

#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "ole32.lib")
#endif

#include <algorithm>
#include <atomic>
#include <charconv>
#include <cmath>
#include <filesystem>
#include <format>
#include <map>
#include <fstream>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>
#include <unordered_map>
#include <vector>

namespace mevr::game::console_request {
namespace {

std::atomic<int> gFrameCapHz{0};  // `mevr fpscap` (research/111), applied by FrameCap at each Tick

constexpr float kPollSeconds = 0.5f;
constexpr char const* kConsoleCommand = "Engine.PlayerController.ConsoleCommand";

float gSincePoll = 0.0f;
ue3::Function* gConsoleCommand = nullptr;
bool gLookedUp = false;

std::filesystem::path Directory() {
    wchar_t buffer[MAX_PATH]{};
    if (GetEnvironmentVariableW(L"LOCALAPPDATA", buffer, MAX_PATH) == 0) {
        return {};
    }
    return std::filesystem::path(buffer) / L"MEVR";
}

// Our reflection layer on every game (research/34; LE2's since M1, docs/le2-continuation-plan.md): the function, found
// once in the running game. With the layer off nothing is run (no LExSDKv2 fallback).
ue3::FunctionRef gConsoleCommandRef{kConsoleCommand, ue3::kEveryGame};
bool gToldNoMemory = false;
bool gToldParameters = false;

ue3::Object* PlayerController() {
    return ue3::runtime::LocalPlayerController();
}

ue3::Function* FindConsoleCommand() {
    return gConsoleCommandRef.Get();
}

// One command; bWriteToLog false, so what it prints comes back as the return value instead of going to the log.
// Both strings are in the engine's memory: ours goes in, the engine's comes back, and the block (ours) frees both.
// Nullopt: it can't be run (no allocator, or the parameters aren't as expected; logged once).
std::optional<std::string> Run(ue3::Object* pc, ue3::Function* function, std::string const& command) {
    if (!ue3::memory::Ready()) {
        if (!gToldNoMemory) {
            gToldNoMemory = true;
            log::Warn("console: the engine's allocator wasn't found (see the 'reflect:' lines): commands aren't run");
        }
        return std::nullopt;
    }
    ue3::Params parms(ue3::runtime::Get(), function);
    ue3::memory::OwnedString text(ue3::memory::Widen(command));
    if (!text.Valid() || !parms.Set("Command", text.Get()) || !parms.SetBool("bWriteToLog", false) ||
        !parms.Return<ue3::FString>()) {
        if (!gToldParameters) {
            gToldParameters = true;
            log::Warn("console: ConsoleCommand's parameters aren't (Command, bWriteToLog, a string ReturnValue): commands aren't run");
        }
        return std::nullopt;
    }
    ue3::runtime::Call(pc, function, parms);  // the native directly, never a generated wrapper
    ue3::FString returned = parms.Return<ue3::FString>().value_or(ue3::FString{});
    std::string output = ue3::memory::Narrow(returned);
    ue3::memory::FreeString(returned);
    return output;
}

// `mevr calltrace <seconds> <word> [-word...]` | `mevr calltrace off`: every script call and ProcessEvent whose
// function's path holds a word and no -word (case-insensitive), with its caller, to the log for that long
// (game/call_trace). Every game's console has it (T04, docs/trilogy-plan.md).
std::string CallTraceCommand(std::istream& words) {
    std::string first;
    words >> first;
    if (first == "off" || first.empty()) {
        return call_trace::Stop();
    }
    std::optional<double> const seconds = ini::Number(first);
    if (!seconds) {
        return "usage: mevr calltrace <seconds> <word> [word...] | off";
    }
    std::vector<std::string> filters;
    for (std::string word; words >> word;) {
        filters.push_back(word);
    }
    return call_trace::Start(*seconds, filters);
}

#if defined(MEVR_GAME_LE1)

// Our own lines, for the measuring loop (research/35 attempt 42): "mevr loc" prints the player's pawn's Location and
// Rotation, "mevr setloc X Y Z" moves the pawn there (Engine.Actor.SetLocation through ProcessEvent, on the game thread,
// which this tick is). The console's own `getall`/`displayall` print nowhere we can read, and the game has no way to
// jump to a known place: this is how a heavy spot is reached again and again without a person walking there.
ue3::FunctionRef gSetLocationRef{"Engine.Actor.SetLocation"};
// "mevr density [cellUU]": where the placed meshes are. Every live static mesh actor, dynamic/interp actor and
// SpeedTree actor in the loaded levels, binned into cells of the given side (default 2000 UU = 20 m), the densest
// cells first: the places to measure at.
ue3::ClassRef gStaticMeshActorBase{"Engine.StaticMeshActorBase"};
ue3::ClassRef gDynamicSMActor{"Engine.DynamicSMActor"};
ue3::ClassRef gSpeedTreeActor{"Engine.SpeedTreeActor"};

std::string Density(ue3::Object const* pawn, float cell) {
    ue3::Reflection& r = ue3::runtime::Get();
    struct Cell { long long key; long long cx; long long cy; int count; float z; };
    std::unordered_map<long long, Cell> cells;
    int seen = 0;
    std::int32_t const n = r.ObjectCount();
    for (std::int32_t i = 0; i < n; ++i) {
        ue3::Object* const o = r.ObjectAt(i);
        if (o == nullptr || !r.IsAlive(o)) {
            continue;
        }
        if (!ue3::IsA(o, gStaticMeshActorBase) && !ue3::IsA(o, gDynamicSMActor) && !ue3::IsA(o, gSpeedTreeActor)) {
            continue;
        }
        if (r.NameText(o).rfind("Default__", 0) == 0) {
            continue;
        }
        std::optional<ue3::Vector> const at = player::Location(o);
        if (!at || (at->x == 0.0f && at->y == 0.0f && at->z == 0.0f)) {
            continue;
        }
        ++seen;
        long long const cx = static_cast<long long>(std::floor(at->x / cell));
        long long const cy = static_cast<long long>(std::floor(at->y / cell));
        long long const key = cx * 1000003LL + cy;
        Cell& c = cells[key];
        c.key = key;
        c.cx = cx;
        c.cy = cy;
        c.z += at->z;
        ++c.count;
    }
    std::vector<Cell> sorted;
    for (auto const& [key, c] : cells) {
        sorted.push_back(c);
    }
    std::sort(sorted.begin(), sorted.end(), [](Cell const& a, Cell const& b) { return a.count > b.count; });
    std::optional<ue3::Vector> const here = player::Location(pawn);
    std::string out = std::to_string(seen) + " mesh actors in " + std::to_string(cells.size()) + " cells of " +
                      std::to_string(static_cast<int>(cell)) + " UU";
    if (here) {
        long long const key = static_cast<long long>(std::floor(here->x / cell)) * 1000003LL +
                              static_cast<long long>(std::floor(here->y / cell));
        auto const it = cells.find(key);
        out += "; the pawn's cell has " + std::to_string(it != cells.end() ? it->second.count : 0);
    }
    out += "\n";
    int shown = 0;
    for (Cell const& c : sorted) {
        if (shown++ >= 12) {
            break;
        }
        char line[128];
        std::snprintf(line, sizeof(line), "  %5d meshes at %.0f %.0f (mean z %.0f)\n", c.count, (c.cx + 0.5) * cell,
                      (c.cy + 0.5) * cell, c.z / c.count);
        out += line;
    }
    return out;
}

// "mevr crowd [cellUU]": where the characters are (the crowd survey, research/50). Every live Pawn in the loaded levels
// but the player's (not hidden, not being deleted), binned into cells of the given side (default 1500 UU = 15 m), the
// most crowded cells first, each with how many of its pawns rendered in the last second and the pawns' centroid (a
// place among them, usually open floor, for `tools/spot-survey.ps1`); and how many are near the player.
ue3::ClassRef gPawnClass{"Engine.Pawn"};
ue3::FieldRef gActorHidden{"Engine.Actor", "bHidden"};
ue3::FieldRef gActorDeleteMe{"Engine.Actor", "bDeleteMe"};
ue3::FieldRef gActorLastRender{"Engine.Actor", "LastRenderTime"};
ue3::FieldRef gActorWorldInfo{"Engine.Actor", "WorldInfo"};
ue3::FieldRef gWorldTimeSeconds{"Engine.WorldInfo", "TimeSeconds"};

std::string Crowd(ue3::Object* pawn, float cell) {
    ue3::Reflection& r = ue3::runtime::Get();
    ue3::Object* const world = gActorWorldInfo.Read<ue3::Object*>(pawn).value_or(nullptr);
    std::optional<float> const now = world != nullptr ? gWorldTimeSeconds.Read<float>(world) : std::nullopt;
    std::optional<ue3::Vector> const here = player::Location(pawn);
    struct Cell { long long cx; long long cy; int count; int rendered; double x; double y; double z; };
    std::unordered_map<long long, Cell> cells;
    int seen = 0;
    int rendered = 0;
    int near10 = 0;
    int near25 = 0;
    std::int32_t const n = r.ObjectCount();
    for (std::int32_t i = 0; i < n; ++i) {
        ue3::Object* const o = r.ObjectAt(i);
        if (o == nullptr || o == pawn || !r.IsAlive(o) || !ue3::IsA(o, gPawnClass)) {
            continue;
        }
        if (r.NameText(o).rfind("Default__", 0) == 0 || gActorHidden.ReadBool(o).value_or(false) || gActorDeleteMe.ReadBool(o).value_or(false)) {
            continue;
        }
        std::optional<ue3::Vector> const at = player::Location(o);
        if (!at || (at->x == 0.0f && at->y == 0.0f && at->z == 0.0f)) {
            continue;
        }
        ++seen;
        std::optional<float> const last = gActorLastRender.Read<float>(o);
        bool const shown = now && last && *now - *last < 1.0f;
        rendered += shown ? 1 : 0;
        if (here) {
            double const dx = at->x - here->x;
            double const dy = at->y - here->y;
            double const dz = at->z - here->z;
            double const d = std::sqrt(dx * dx + dy * dy + dz * dz);
            near10 += d < 1000.0 ? 1 : 0;
            near25 += d < 2500.0 ? 1 : 0;
        }
        long long const cx = static_cast<long long>(std::floor(at->x / cell));
        long long const cy = static_cast<long long>(std::floor(at->y / cell));
        Cell& c = cells[cx * 1000003LL + cy];
        c.cx = cx;
        c.cy = cy;
        ++c.count;
        c.rendered += shown ? 1 : 0;
        c.x += at->x;
        c.y += at->y;
        c.z += at->z;
    }
    std::vector<Cell> sorted;
    for (auto const& [key, c] : cells) {
        sorted.push_back(c);
    }
    std::sort(sorted.begin(), sorted.end(), [](Cell const& a, Cell const& b) { return a.count > b.count; });
    std::string out = std::format("{} pawns ({} rendered in the last second) in {} cells of {} UU", seen, rendered, cells.size(), static_cast<int>(cell));
    if (here) {
        out += std::format("; near the player: {} within 10 m, {} within 25 m", near10, near25);
    }
    out += "\n";
    int shown = 0;
    for (Cell const& c : sorted) {
        if (shown++ >= 12) {
            break;
        }
        out += std::format("  {:3} pawns ({:3} rendered) in the cell at {:.0f} {:.0f}; their centroid {:.0f} {:.0f} {:.0f}\n", c.count, c.rendered,
            (c.cx + 0.5) * cell, (c.cy + 0.5) * cell, c.x / c.count, c.y / c.count, c.z / c.count);
    }
    return out;
}

// "mevr stream list [filter]" / "mevr stream touch <index|name>": the level's streaming volumes (research/50). LE1 shows
// a hub's areas through BioTriggerStream volumes: touching one applies its streaming state (the chunks to show and to
// load). `list` prints each volume (its index, name, place and states; with a filter, only volumes whose name or chunk
// names contain it); `touch` calls the volume's own Touch event with the player's pawn, so the game streams that area
// in as when the player walks into it (then move the pawn there).
ue3::ClassRef gTriggerStream{"SFXGame.BioTriggerStream"};
ue3::FieldRef gTriggerStates{"SFXGame.BioTriggerStream", "StreamingStates"};
ue3::FieldRef gStateName{gTriggerStates, "StateName"};
ue3::FieldRef gStateInChunk{gTriggerStates, "InChunkName"};
ue3::FieldRef gStateVisible{gTriggerStates, "VisibleChunkNames"};
ue3::FieldRef gStateLoad{gTriggerStates, "LoadChunkNames"};
ue3::FunctionRef gTriggerTouch{"SFXGame.BioTriggerStream.Touch"};
// "mevr stream chunks" / "mevr stream states" / "mevr stream state <name> on|off" (research/59 "The launcher's gaps closed"):
// a plot-loaded chunk (the medical bay's NOR10_07wake) is listed by no volume's plain state (StateName None or Default,
// applied by a touch) but by a NAMED one, which applies only while the world's streaming state of that name is on
// (BioWorldInfo.m_WorldStreamingStates, set by the plot's Kismet through BioSeqAct_SetStreamingState). `chunks` prints every
// streaming level's load state, one per line, so a script waits for `loaded=1 visible=1` before teleporting (Virmire's
// teleport into a chunk whose floor wasn't loaded dropped Shepard to the kill plane); `states` the world's named states;
// `state` switches one the game's own way: a loaded BioSeqAct_SetStreamingState's Activated (its script), with our name and
// value put on the action for the call and its own put back after; with none loaded, the world's entry is written and
// every volume's Retouch (native) called [verify]. Never the engine console's `streamlevelin`: it froze the game.
ue3::FieldRef gActorWorld{"Engine.Actor", "WorldInfo"};
ue3::FieldRef gStreamingLevels{"Engine.WorldInfo", "StreamingLevels"};
ue3::FieldRef gLevelPackage{"Engine.LevelStreaming", "PackageName"};
ue3::FieldRef gLevelChunk{"Engine.LevelStreaming", "VirtualChunkName"};
ue3::FieldRef gLevelLoaded{"Engine.LevelStreaming", "LoadedLevel"};
ue3::FieldRef gLevelShouldLoad{"Engine.LevelStreaming", "bShouldBeLoaded"};
ue3::FieldRef gLevelShouldShow{"Engine.LevelStreaming", "bShouldBeVisible"};
ue3::FieldRef gLevelVisible{"Engine.LevelStreaming", "bIsVisible"};
ue3::FieldRef gWorldStates{"SFXGame.BioWorldInfo", "m_WorldStreamingStates"};
ue3::FieldRef gWorldStateName{gWorldStates, "Name"};
ue3::FieldRef gWorldStateEnabled{gWorldStates, "Enabled"};
ue3::ClassRef gSetStreamingState{"SFXGame.BioSeqAct_SetStreamingState"};
ue3::FieldRef gSetStateName{"SFXGame.BioSeqAct_SetStreamingState", "StateName"};
ue3::FieldRef gSetStateValue{"SFXGame.BioSeqAct_SetStreamingState", "NewValue"};
ue3::FunctionRef gSetStateActivated{"SFXGame.BioSeqAct_SetStreamingState.Activated"};
ue3::FunctionRef gTriggerRetouch{"SFXGame.BioTriggerStream.Retouch"};

std::vector<ue3::Object*> Instances(ue3::ClassRef& cls) {
    ue3::Reflection& r = ue3::runtime::Get();
    std::vector<ue3::Object*> found;
    std::int32_t const n = r.ObjectCount();
    for (std::int32_t i = 0; i < n; ++i) {
        ue3::Object* const o = r.ObjectAt(i);
        if (o != nullptr && r.IsAlive(o) && ue3::IsA(o, cls) && r.NameText(o).rfind("Default__", 0) != 0) {
            found.push_back(o);
        }
    }
    return found;
}

std::vector<ue3::Object*> TriggerStreams() {
    return Instances(gTriggerStream);
}

// The world (Engine.Actor.WorldInfo) of the pawn, else of the player controller.
ue3::Object* WorldOf(ue3::Object* pawn) {
    ue3::Object* world = pawn != nullptr ? gActorWorld.Read<ue3::Object*>(pawn).value_or(nullptr) : nullptr;
    if (world == nullptr) {
        if (ue3::Object* const pc = PlayerController()) {
            world = gActorWorld.Read<ue3::Object*>(pc).value_or(nullptr);
        }
    }
    return world;
}

// The world's streaming state of that name: its element, or nullptr.
void* WorldStateNamed(ue3::Object* world, ue3::Name name) {
    if (auto const states = gWorldStates.ElementsOf(world)) {
        for (std::int32_t i = 0; i < states->count; ++i) {
            void* const state = states->At(i);
            if (gWorldStateName.Read<ue3::Name>(state) == std::optional<ue3::Name>(name)) {
                return state;
            }
        }
    }
    return nullptr;
}

std::string Tri(std::optional<bool> value) {
    return value ? (*value ? "on" : "off") : "unknown";
}

// The engine's Name whose text is `text`, among the names the loaded streaming data holds (the actions' StateName, the
// volumes' states, the world's states): no name-table lookup, and a name nothing loaded knows can't switch anything.
std::optional<ue3::Name> StateNameFor(std::string const& text, std::vector<ue3::Object*> const& actions, std::vector<ue3::Object*> const& triggers, ue3::Object* world) {
    ue3::Reflection& r = ue3::runtime::Get();
    auto matches = [&](std::optional<ue3::Name> const& name) { return name && ue3::names::EqualsNoCase(r.ToString(*name), text); };
    for (ue3::Object* const action : actions) {
        if (auto const name = gSetStateName.Read<ue3::Name>(action); matches(name)) {
            return name;
        }
    }
    for (ue3::Object* const trigger : triggers) {
        if (auto const states = gTriggerStates.ElementsOf(trigger)) {
            for (std::int32_t s = 0; s < states->count; ++s) {
                if (auto const name = gStateName.Read<ue3::Name>(states->At(s)); matches(name)) {
                    return name;
                }
            }
        }
    }
    if (auto const states = gWorldStates.ElementsOf(world)) {
        for (std::int32_t s = 0; s < states->count; ++s) {
            if (auto const name = gWorldStateName.Read<ue3::Name>(states->At(s)); matches(name)) {
                return name;
            }
        }
    }
    return std::nullopt;
}

std::string StreamChunks(ue3::Object* pawn) {
    ue3::Object* const world = WorldOf(pawn);
    auto const levels = gStreamingLevels.ElementsOf(world);
    if (!levels) {
        return std::string("mevr stream chunks: no streaming levels (no world, or WorldInfo.StreamingLevels not read)");
    }
    std::string out = std::format("{} streaming levels (package loaded visible shouldLoad shouldShow chunk)\n", levels->count);
    for (std::int32_t i = 0; i < levels->count; ++i) {
        ue3::Object* const level = *static_cast<ue3::Object**>(levels->At(i));
        if (level == nullptr) {
            continue;
        }
        auto const package = gLevelPackage.Read<ue3::Name>(level);
        auto const chunk = gLevelChunk.Read<ue3::Name>(level);
        auto flag = [&](ue3::FieldRef& field) { return field.ReadBool(level).value_or(false) ? '1' : '0'; };
        out += std::format("{} loaded={} visible={} shouldLoad={} shouldShow={} chunk={}\n", package ? ue3::runtime::NameText(*package) : std::string("?"),
            gLevelLoaded.Read<ue3::Object*>(level).value_or(nullptr) != nullptr ? '1' : '0', flag(gLevelVisible), flag(gLevelShouldLoad), flag(gLevelShouldShow),
            chunk ? ue3::runtime::NameText(*chunk) : std::string("?"));
    }
    return out;
}

// `mevr stream show <package> [on|off]`: a streaming level's bShouldBeVisible written, the engine's level streaming adds it to the
// world (or takes it out) on its next update, as a streaming volume's state would, without the volume's events (research/69 item
// 36: the council's chamber shown during the walk with Anderson). Loaded levels only: a hidden level that isn't loaded is left.
std::string StreamShow(ue3::Object* pawn, std::string const& package, std::string const& value) {
    bool on = true;
    if (value == "off" || value == "0" || value == "false") {
        on = false;
    } else if (!(value.empty() || value == "on" || value == "1" || value == "true")) {
        return std::string("usage: mevr stream show <package> [on|off] (mevr stream chunks lists them)");
    }
    ue3::Object* const world = WorldOf(pawn);
    auto const levels = gStreamingLevels.ElementsOf(world);
    if (!levels || package.empty()) {
        return std::string("usage: mevr stream show <package> [on|off] (no streaming levels, or no package named)");
    }
    auto const lower = [](std::string text) {
        std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return text;
    };
    for (std::int32_t i = 0; i < levels->count; ++i) {
        ue3::Object* const level = *static_cast<ue3::Object**>(levels->At(i));
        auto const name = level != nullptr ? gLevelPackage.Read<ue3::Name>(level) : std::nullopt;
        if (!name || lower(ue3::runtime::NameText(*name)) != lower(package)) {
            continue;
        }
        bool const loaded = gLevelLoaded.Read<ue3::Object*>(level).value_or(nullptr) != nullptr;
        if (on && !loaded) {
            return std::format("{} is not loaded: left hidden", package);
        }
        bool const was = gLevelShouldShow.ReadBool(level).value_or(false);
        if (!gLevelShouldShow.WriteBool(level, on)) {
            return std::format("{}: bShouldBeVisible not written", package);
        }
        write_journal::Wrote("ConsoleRequest.streamShow", static_cast<std::uint8_t*>(static_cast<void*>(level)) + gLevelShouldShow.Get()->offset, 4);
        return std::format("{}: bShouldBeVisible {} -> {} (visible now {})", package, was ? 1 : 0, on ? 1 : 0,
            gLevelVisible.ReadBool(level).value_or(false) ? 1 : 0);
    }
    return std::format("no streaming level {} (mevr stream chunks lists them)", package);
}

// `mevr stream people <package>`: the level's pawns (SFXGame.BioPawn) with their tag, hidden flag and place: who a streaming level
// would show (research/69 item 36: the hearing's people are hidden until its black screen).
ue3::FieldRef gActorTag{"Engine.Actor", "Tag"};
std::string StreamPeople(ue3::Object* pawn, std::string const& package) {
    ue3::Reflection& r = ue3::runtime::Get();
    ue3::Class* const pawnClass = r.FindClass("SFXGame.BioPawn");
    if (pawnClass == nullptr || package.empty()) {
        return std::string("usage: mevr stream people <package> (SFXGame.BioPawn not found, or no package named)");
    }
    std::string const prefix = package + ".";
    ue3::Object* const world = WorldOf(pawn);
    float const now = world != nullptr ? gWorldTimeSeconds.Read<float>(world).value_or(-1.0f) : -1.0f;
    std::string out;
    int n = 0;
    for (std::int32_t i = 0, count = r.ObjectCount(); i < count; ++i) {
        ue3::Object* const o = r.ObjectAt(i);
        if (o == nullptr || !r.IsAlive(o) || !r.IsA(o, pawnClass)) {
            continue;
        }
        std::string const name = r.FullName(o);
        std::size_t const space = name.find(' ');
        std::string const path = space == std::string::npos ? name : name.substr(space + 1);
        if (path.rfind(prefix, 0) != 0 || name.find("Default__") != std::string::npos) {
            continue;
        }
        auto const tag = gActorTag.Read<ue3::Name>(o);
        auto const at = player::Location(o);
        float const drawn = gActorLastRender.Read<float>(o).value_or(-1.0f);
        out += std::format("\n{} tag {} hidden {} drawn {} at {:.0f} {:.0f} {:.0f}", r.NameText(o), tag ? ue3::runtime::NameText(*tag) : std::string("?"),
            gActorHidden.ReadBool(o).value_or(false) ? 1 : 0,
            now >= 0.0f && drawn > 0.0f ? std::format("{:.2f} s ago", now - drawn) : std::string("never"),
            at ? at->x : 0.0f, at ? at->y : 0.0f, at ? at->z : 0.0f);
        ++n;
    }
    return std::format("{} pawns in {}{}", n, package, out);
}

std::string StreamStates(ue3::Object* pawn) {
    ue3::Object* const world = WorldOf(pawn);
    auto const states = gWorldStates.ElementsOf(world);
    if (!states) {
        return std::string("the world has no named streaming states (BioWorldInfo.m_WorldStreamingStates is empty or wasn't read)");
    }
    std::string out = std::format("{} world streaming states\n", states->count);
    for (std::int32_t i = 0; i < states->count; ++i) {
        void const* const state = states->At(i);
        auto const name = gWorldStateName.Read<ue3::Name>(state);
        out += std::format("{} enabled={}\n", name ? ue3::runtime::NameText(*name) : std::string("?"), gWorldStateEnabled.ReadBool(state).value_or(false) ? 1 : 0);
    }
    return out;
}

std::string StreamState(ue3::Object* pawn, std::string const& name, std::string const& value, std::vector<ue3::Object*> const& triggers) {
    bool on = false;
    if (value == "on" || value == "1" || value == "true") {
        on = true;
    } else if (!(value == "off" || value == "0" || value == "false")) {
        return std::string("usage: mevr stream state <StateName> on|off (mevr stream states lists the world's)");
    }
    ue3::Reflection& r = ue3::runtime::Get();
    ue3::Object* const world = WorldOf(pawn);
    if (world == nullptr) {
        return std::string("mevr stream state: no world (Engine.Actor.WorldInfo not read)");
    }
    std::vector<ue3::Object*> const actions = Instances(gSetStreamingState);
    std::optional<ue3::Name> const state = StateNameFor(name, actions, triggers, world);
    if (!state) {
        return std::format("mevr stream state: no loaded action, volume or world state knows a state '{}' (mevr stream states, mevr stream list): nothing done", name);
    }
    void* const worldState = WorldStateNamed(world, *state);
    std::optional<bool> const before = worldState != nullptr ? gWorldStateEnabled.ReadBool(worldState) : std::nullopt;
    std::string route;
    bool called = false;
    if (!actions.empty()) {
        ue3::Function* const activated = gSetStateActivated.Get();
        if (activated == nullptr) {
            return std::string("mevr stream state: SFXGame.BioSeqAct_SetStreamingState.Activated not found: nothing done");
        }
        // An action already set to this name and value needs no write; else the first one carries ours for the call.
        ue3::Object* action = nullptr;
        for (ue3::Object* const candidate : actions) {
            if (gSetStateName.Read<ue3::Name>(candidate) == state && gSetStateValue.ReadBool(candidate) == std::optional<bool>(on)) {
                action = candidate;
                break;
            }
        }
        bool wrote = false;
        ue3::Name savedName{};
        bool savedValue = false;
        if (action == nullptr) {
            action = actions.front();
            ue3::Name* const slot = gSetStateName.In<ue3::Name>(action);
            std::optional<bool> const held = gSetStateValue.ReadBool(action);
            if (slot == nullptr || !held || gSetStateValue.Get() == nullptr) {
                return std::format("mevr stream state: {}'s StateName or NewValue isn't readable: nothing done", r.FullName(action));
            }
            savedName = *slot;
            savedValue = *held;
            *slot = *state;
            write_journal::Wrote("ConsoleRequest.streamState.name", slot);
            gSetStateValue.WriteBool(action, on);
            write_journal::Wrote("ConsoleRequest.streamState.value", static_cast<std::uint8_t*>(static_cast<void*>(action)) + gSetStateValue.Get()->offset, 4);
            wrote = true;
        }
        ue3::Params parms(r, activated);
        called = ue3::runtime::Call(action, activated, parms);
        if (wrote) {
            if (ue3::Name* const slot = gSetStateName.In<ue3::Name>(action)) {
                *slot = savedName;
                write_journal::Wrote("ConsoleRequest.streamState.name", slot);
            }
            gSetStateValue.WriteBool(action, savedValue);
            write_journal::Wrote("ConsoleRequest.streamState.value", static_cast<std::uint8_t*>(static_cast<void*>(action)) + gSetStateValue.Get()->offset, 4);
        }
        route = std::format("{}.Activated(){}", r.FullName(action), wrote ? " (our name and value on it for the call, its own put back)" : " (it already held them)");
    } else {
        if (worldState == nullptr) {
            return std::format("mevr stream state: no BioSeqAct_SetStreamingState is loaded and the world has no state '{}' to switch: nothing done", name);
        }
        ue3::Function* const retouch = gTriggerRetouch.Get();
        if (retouch == nullptr) {
            return std::string("mevr stream state: SFXGame.BioTriggerStream.Retouch not found: nothing done");
        }
        gWorldStateEnabled.WriteBool(worldState, on);
        write_journal::Wrote("ConsoleRequest.streamState.world", static_cast<std::uint8_t*>(worldState) + gWorldStateEnabled.Get()->offset, 4);
        int retouched = 0;
        for (ue3::Object* const trigger : triggers) {
            ue3::Params parms(r, retouch);
            retouched += ue3::runtime::Call(trigger, retouch, parms) ? 1 : 0;
        }
        called = retouched > 0;
        route = std::format("the world's entry written and {} of {} volumes' Retouch called [verify]", retouched, triggers.size());
    }
    // Looked up again: the call may have appended the world's entry (its array moved).
    void* const afterState = WorldStateNamed(world, *state);
    std::optional<bool> const after = afterState != nullptr ? gWorldStateEnabled.ReadBool(afterState) : std::nullopt;
    std::string const text = std::format("stream state: {} {} through {}: called {}; the world's state was {}, is {} (mevr stream chunks shows the levels)", name,
        on ? "on" : "off", route, called, Tri(before), Tri(after));
    log::Info("{}", text);
    return text;
}

std::string NameList(ue3::FieldRef& field, void const* state) {
    std::string out;
    if (auto const names = field.ElementsOf(state)) {
        for (std::int32_t j = 0; j < names->count; ++j) {
            if (auto const* name = static_cast<ue3::Name const*>(names->At(j))) {
                out += (out.empty() ? "" : ",") + ue3::runtime::NameText(*name);
            }
        }
    }
    return out;
}

std::string Streams(ue3::Object* pawn, std::istringstream& words) {
    std::string verb;
    words >> verb;
    std::vector<ue3::Object*> const triggers = TriggerStreams();
    ue3::Reflection& r = ue3::runtime::Get();
    if (verb == "list") {
        std::string filter;
        words >> filter;
        auto lower = [](std::string s) {
            std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            return s;
        };
        std::string const want = lower(filter);
        std::string out = std::format("{} BioTriggerStream volumes{}\n", triggers.size(), filter.empty() ? "" : std::format(" (showing those matching '{}')", filter));
        for (std::size_t i = 0; i < triggers.size(); ++i) {
            ue3::Object* const t = triggers[i];
            std::string text = std::format("[{}] {}", i, r.NameText(t));
            if (auto const at = player::Location(t)) {
                text += std::format(" at {:.0f} {:.0f} {:.0f}", at->x, at->y, at->z);
            }
            if (auto const states = gTriggerStates.ElementsOf(t)) {
                for (std::int32_t s = 0; s < states->count; ++s) {
                    void const* const state = states->At(s);
                    auto const name = gStateName.Read<ue3::Name>(state);
                    auto const in = gStateInChunk.Read<ue3::Name>(state);
                    text += std::format("\n    state {} (in {}): visible {}; load {}", name ? ue3::runtime::NameText(*name) : "?", in ? ue3::runtime::NameText(*in) : "?",
                        NameList(gStateVisible, state), NameList(gStateLoad, state));
                }
            }
            if (want.empty() || lower(text).find(want) != std::string::npos) {
                out += text + "\n";
            }
        }
        return out;
    }
    if (verb == "touch") {
        std::string which;
        words >> which;
        ue3::Object* trigger = nullptr;
        for (std::size_t i = 0; i < triggers.size() && trigger == nullptr; ++i) {
            if (which == std::to_string(i) || which == r.NameText(triggers[i])) {
                trigger = triggers[i];
            }
        }
        if (trigger == nullptr) {
            return std::format("mevr stream touch: no volume '{}' among {} (mevr stream list)", which, triggers.size());
        }
        ue3::Function* const touch = gTriggerTouch.Get();
        if (touch == nullptr) {
            return std::string("(SFXGame.BioTriggerStream.Touch not found)");
        }
        ue3::Params parms(r, touch);
        parms.Set("Other", pawn);
        parms.Set("HitLocation", player::Location(pawn).value_or(ue3::Vector{}));
        bool const called = ue3::runtime::Call(trigger, touch, parms);  // its script applies the streaming state
        std::optional<ue3::Vector> const at = player::Location(trigger);
        return std::format("{}.Touch(the player's pawn): called {}; the volume is at {:.0f} {:.0f} {:.0f} (`mevr vehicle levels` shows the streaming)", r.NameText(trigger),
            called, at ? at->x : 0.0f, at ? at->y : 0.0f, at ? at->z : 0.0f);
    }
    if (verb == "chunks") {
        return StreamChunks(pawn);
    }
    if (verb == "people") {
        std::string package;
        words >> package;
        return StreamPeople(pawn, package);
    }
    if (verb == "show") {
        std::string package, value;
        words >> package >> value;
        return StreamShow(pawn, package, value);
    }
    if (verb == "states") {
        return StreamStates(pawn);
    }
    if (verb == "state") {
        std::string name, value;
        words >> name >> value;
        return StreamState(pawn, name, value, triggers);
    }
    return std::string("usage: mevr stream list [filter] | mevr stream touch <index|name> | mevr stream chunks | mevr stream show <package> [on|off] | mevr stream people <package> | mevr stream states | mevr stream state <StateName> on|off");
}

std::vector<ue3::Object*> gFound;  // `mevr find`'s list, for `use` and `activate`

// An object's C++ vtable and the function at a byte offset in it, read under SEH (`mevr vslot`: a hand-typed offset).
bool ReadVtableSlot(void const* object, std::size_t offset, std::uintptr_t& vtable, std::uintptr_t& fn) {
    __try {
        void* const* const table = *static_cast<void* const* const*>(object);
        vtable = reinterpret_cast<std::uintptr_t>(table);
        fn = reinterpret_cast<std::uintptr_t>(table[offset / sizeof(void*)]);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
ue3::ClassRef gActorClassRef{"Engine.Actor"};
ue3::FieldRef gEventOriginator{"Engine.SequenceEvent", "Originator"};

std::string Captures(ue3::Object* pc, std::istringstream& words);  // "mevr captures", every game (below)

std::optional<std::string> RunOurs(ue3::Object* pc, std::string const& line) {
    if (line.rfind("mevr ", 0) != 0) {
        return std::nullopt;
    }
    std::istringstream words(line.substr(5));
    std::string verb;
    words >> verb;
    if (verb == "fpscap") {  // research/111: the game slower than the headset, so the runtime reprojects (every game)
        std::string w;
        words >> w;
        int const hz = w == "off" ? 0 : std::atoi(w.c_str());
        if (w != "off" && (hz < 10 || hz > 240)) return "usage: mevr fpscap <hz 10..240> | off";
        gFrameCapHz.store(hz, std::memory_order_relaxed);
        log::Info("fpscap: {}", hz > 0 ? std::format("the game thread waits for {} Hz", hz) : std::string("off"));
        return hz > 0 ? std::format("fpscap: {} Hz", hz) : std::string("fpscap: off");
    }
    ue3::Object* const pawn = player::Pawn(pc);
    if (pawn == nullptr) {
        return std::string("(no pawn)");
    }
    char text[160]{};
    if (verb == "loc") {
        std::optional<ue3::Vector> const at = player::Location(pawn);
        std::optional<ue3::Rotator> const rot = player::Rotation(pawn);
        if (!at || !rot) {
            return std::string("(the pawn's Location or Rotation can't be read)");
        }
        std::snprintf(text, sizeof(text), "loc %.1f %.1f %.1f rot %d %d %d", at->x, at->y, at->z, rot->pitch, rot->yaw, rot->roll);
        return std::string(text);
    }
    if (verb == "galaxy") {
        // `mevr galaxy dump [tag]`: the open galaxy map's model to %LOCALAPPDATA%\MEVR\galaxy (research/51 section 8).
        std::string sub;
        words >> sub;
        if (sub == "dump") {
            std::string tag;
            words >> tag;
            return galaxy_dump::Dump(tag);
        }
        if (sub == "click") {
            float u = -1.0f, v = -1.0f;
            words >> u >> v;
            return galaxy_dump::Click(u, v);
        }
        if (sub == "view") {
            // `mevr galaxy view <yawDeg> <pitchDeg> <distanceUnits>` | `mevr galaxy view off`
            std::string first;
            words >> first;
            if (first == "off" || first.empty()) {
                return galaxy_map::ViewOverride(false, 0.0f, 0.0f, 0.0f);
            }
            float pitch = -45.0f, distance = 8000.0f;
            words >> pitch >> distance;
            return galaxy_map::ViewOverride(true, static_cast<float>(ini::Number(first).value_or(0.0)), pitch, distance);
        }
        if (sub == "hold") {
            int on = 1;
            words >> on;
            return galaxy_map::HoldWrites(on != 0);
        }
        if (sub == "flash") {
            int visible = 1;
            words >> visible;
            return galaxy_map::ShowFlash(visible != 0);
        }
        if (sub == "press") {
            float u = -1.0f, v = -1.0f;
            int holdMs = 300, moves = 0, preMs = 0;
            words >> u >> v >> holdMs >> moves >> preMs;
            return galaxy_dump::Press(u, v, holdMs, moves != 0, preMs);
        }
        if (sub == "pick") {
            int index = -1;
            words >> index;
            return galaxy_dump::Pick(index, true);
        }
        if (sub == "where") {
            return galaxy_dump::Pick(-1, false);
        }
        if (sub == "use") {
            return galaxy_map::UseConsole();
        }
        if (sub == "aim") {
            int index = -1;
            words >> index;
            return galaxy_dump::Aim(index);
        }
        if (sub == "invoke" || sub == "var") {
            std::string arg;
            words >> arg;
            return sub == "invoke" ? galaxy_dump::Invoke(arg) : galaxy_dump::Variable(arg);
        }
        if (sub == "movie") {
            return galaxy_dump::Movie();
        }
        if (sub == "trace") {
            std::string state;
            words >> state;
            return galaxy_dump::Trace(state != "off");
        }
        if (sub == "input") {
            int event = -1;
            float value = 0.0f;
            words >> event >> value;
            return galaxy_dump::Input(event, value);
        }
        return std::string("usage: mevr galaxy dump [tag] | click <u> <v> | pick <i> | where | trace on|off | input <event> <value>");
    }
    if (verb == "findplayer") {
        // `mevr findplayer [pawn|behavior|controller]`: the player's own object as `mevr find`'s [0], at once (find names every
        // object in the game and took longer than the console's 10 s; research/38 "Linear walking": `mevr props 0`,
        // `mevr setprop 0 <field> <value>` on the pawn behaviour's walk values).
        std::string which;
        words >> which;
        ue3::Reflection& r = ue3::runtime::Get();
        ue3::Object* const playerController = player::Controller();
        ue3::Object* const playerPawn = playerController != nullptr ? player::BioPawn(playerController) : nullptr;
        ue3::Object* found = which == "controller" ? playerController : playerPawn;
        if (which == "behavior" && playerPawn != nullptr) {
            auto const info = r.PropertyOf(r.ClassOf(playerPawn), "m_oBehavior");
            found = nullptr;
            if (info) {
                std::memcpy(&found, reinterpret_cast<std::uint8_t const*>(playerPawn) + info->offset, sizeof found);
            }
        }
        gFound.clear();
        if (found == nullptr || !r.IsAlive(found)) {
            return std::string("mevr findplayer: no such object (usage: mevr findplayer [pawn|behavior|controller])");
        }
        gFound.push_back(found);
        return std::format("1 found\n[0] {}", r.FullName(found));
    }
    if (verb == "find") {
        // `mevr find <text>`: live objects whose full name holds the text (case-insensitive), numbered for `use` and `activate`
        // (finding the galaxy map's usable object on the Normandy, research/51).
        std::string pattern;
        words >> pattern;
        if (pattern.empty()) {
            return std::string("usage: mevr find <text>");
        }
        auto const lower = [](std::string v) {
            std::transform(v.begin(), v.end(), v.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            return v;
        };
        std::string const want = lower(pattern);
        ue3::Reflection& r = ue3::runtime::Get();
        gFound.clear();
        std::string out;
        for (std::int32_t i = 0, n = r.ObjectCount(); i < n && gFound.size() < 40; ++i) {
            ue3::Object* const o = r.ObjectAt(i);
            if (o == nullptr || !r.IsAlive(o)) {
                continue;
            }
            std::string const name = r.FullName(o);
            if (lower(name).find(want) == std::string::npos || name.find("Default__") != std::string::npos) {
                continue;
            }
            out += std::format("[{}] {}", gFound.size(), name);
            if (auto const at = player::Location(o); at && ue3::IsA(o, gActorClassRef)) {
                out += std::format(" at {:.0f} {:.0f} {:.0f}", at->x, at->y, at->z);
            }
            out += "\n";
            gFound.push_back(o);
        }
        return std::format("{} found{}\n{}", gFound.size(), gFound.size() == 40 ? " (the first 40)" : "", out);
    }
    if (verb == "loot") {
        std::size_t index = 0;
        words >> index;
        if (index >= gFound.size() || !ue3::runtime::IsAlive(gFound[index])) {
            return std::format("mevr loot: no object {} (mevr find first)", index);
        }
        return galaxy_dump::ShowLoot(pc, gFound[index]);
    }
    if (verb == "lootcorpse") {
        std::size_t index = 0;
        words >> index;
        if (index >= gFound.size() || !ue3::runtime::IsAlive(gFound[index])) {
            return std::format("mevr lootcorpse: no object {} (mevr find first)", index);
        }
        return galaxy_dump::LootCorpse(pc, gFound[index]);
    }
    if (verb == "skillgame") {
        // `mevr skillgame start [type 0|1] [difficulty 0..2] [n]` (n: the (n-1)-th `find` object as the dependent, the plain
        // InitializeSkillGame), `mevr skillgame state`, `mevr skillgame gel`, `mevr skillgame decrypt|electronics [value]` (Shepard's
        // skill shown, or raised in memory for a test).
        std::string sub;
        words >> sub;
        int a = 0, b = 0, c = 0;
        words >> a >> b >> c;
        ue3::Object* dependent = nullptr;
        if (sub == "start" && c > 0) {
            std::size_t const index = static_cast<std::size_t>(c - 1);
            if (index >= gFound.size() || !ue3::runtime::IsAlive(gFound[index])) {
                return std::format("mevr skillgame: no object {} (mevr find first; the dependent is given as n + 1)", index);
            }
            dependent = gFound[index];
        }
        return galaxy_dump::SkillGame(pc, pawn, sub.empty() ? "state" : sub, a, b, dependent);
    }
    if (verb == "gunner") {
        // `mevr gunner`: the Mako's gunner (research/47 "The gunner"): who aims, its target, the last scan's candidates.
        // `mevr gunner wake <n>` (tests): the n-th of `find` / `instances` (a dormant enemy) shown and given collision.
        std::string sub;
        words >> sub;
        if (sub == "wake") {
            std::size_t index = 0;
            words >> index;
            if (index >= gFound.size()) {
                return "usage: mevr gunner wake <n> (mevr instances BioPawn <name> first)";
            }
            return mako_gunner::Wake(gFound[index]);
        }
        return mako_gunner::StatusJson();
    }
    if (verb == "cover") {
        // `mevr cover [test]`: VR cover (research/23 section 6): its status, or every awake hostile judged now, as a hit from
        // it would be (the head hidden from it by cover within reach, and whether the game's own cone would cut it).
        std::string rest;
        std::getline(words, rest);
        return vr_cover::Console(rest);
    }
    if (verb == "sprint") {
        return sprint::StatusJson();  // the faster run's state (game/Sprint: one sprint for the trilogy)
    }
    if (verb == "powerwheel") {
        // `mevr powerwheel [open|hand x y|pick n|equip|close|roster]`: the power wheel at the left hand (research/55) without
        // tracked controllers: X held, the hand's offset from its centre (metres), a tile picked, X let go (equips), closed.
        std::string rest;
        std::getline(words, rest);
        return power_wheel::Console(rest);
    }
    if (verb == "bioticgod") {
        // `mevr bioticgod [status|on|off|set <key> <value>|clear|help]`: the "I am a biotic god" mode (game/BioticGod, research/120).
        std::string rest;
        std::getline(words, rest);
        return biotic_god::Console(rest);
    }
    if (verb == "melee") {
        // `mevr melee punch|strike`: the right hand's melee now, through the gesture's rules (research/20 "Gesture only"):
        // punch = a fist (with the weapon away, the pistol whip power), strike = an open hand. No tracked controllers needed.
        std::string rest;
        std::getline(words, rest);
        return melee::Console(rest);
    }
    if (verb == "say") {
        // `mevr say <words>`: the words as a recognizer would give them (research/54), through the rule parser, the squad
        // context and the dispatcher: the typed stand-in for speech. The outcome per clause.
        std::string rest;
        std::getline(words, rest);
        while (!rest.empty() && rest.front() == ' ') {
            rest.erase(rest.begin());
        }
        if (rest.empty()) {
            return std::string("usage: mevr say <words> (e.g. mevr say Garrus, take out those troops on the bridge)");
        }
        return squad_orders::Say(rest);
    }
    if (verb == "voice") {
        // `mevr voice wav <path> | listen <seconds> | keyterms <a,b> | stop | status | say <words>`: the host's recognizer
        // (research/54) fed a WAV as one listen (its lines come back through the same path as the microphone's), told to
        // listen from the microphone, given key terms, or asked how it is; `say` is a typed transcript on the whole path (the
        // rules, then the model when they're not sure; `mevr say` alone stops at the rules).
        std::string rest;
        std::getline(words, rest);
        return voice::Console(rest);
    }
    if (verb == "place") {
        // `mevr place aim <pitchDeg> [yawDeg] | release | status`: squad placement's right B held from the head (no tracked
        // controllers needed), the arc at that pitch and that yaw from the look; release lets go (the order is the log's line).
        std::string rest;
        std::getline(words, rest);
        return squad_place::Console(rest);
    }
    if (verb == "squadpowers") {
        // `mevr squadpowers [open|close|hand x y|pick n|stick x y|a|roster|status]`: the squad's power wheel at the right hand
        // (game/SquadPowerWheel) without tracked controllers.
        std::string rest;
        std::getline(words, rest);
        return squad_power_wheel::Console(rest);
    }
    if (verb == "order") {
        // `mevr order WHO|WEAPON|POWER|ORDER|TARGET`: an action line (research/54) validated against the squad context and
        // given through the same dispatcher as the gesture, e.g. `ALL|-|-|attack|E1`, `G|-|-|follow|-`, `W|-|-|move|E2`.
        std::string actionLine;
        words >> actionLine;
        auto const action = vr::squad_context::ParseLine(actionLine);
        if (!action) {
            return std::string("usage: mevr order WHO|WEAPON|POWER|ORDER|TARGET (ALL|-|-|attack|E1; G|-|-|follow|-; W|-|-|move|E2)");
        }
        return squad_orders::Give(*action);
    }
    if (verb == "context") {
        // `mevr context [word [secondsAgo]]`: the squad context's text block now (research/54), with PT1 "<word>" resolved
        // that many seconds ago (default 0.5) from the pose history; `mevr context prefix`: the cached prefix.
        std::string word;
        std::string agoText;
        words >> word >> agoText;
        if (word == "prefix") {
            return squad_context::Prefix();
        }
        return squad_context::Block("", word, ini::Number(agoText).value_or(0.5));
    }
    if (verb == "calltrace") {
        return CallTraceCommand(words);
    }
    if (verb == "omnitool") {
        // `mevr omnitool on [lifetime s] | off [fade s] | state`: the game's omni-tool on Shepard's arm (research/53 section 6).
        std::string rest;
        std::getline(words, rest);
        return omni_tool::Console(rest);
    }
    if (verb == "gui") {
        std::string which;
        words >> which;
        return galaxy_dump::ShowGui(pc, which);
    }
    if (verb == "omni") {
        // `mevr omni <equipment|squad|map|journal|codex|computer|close|holster>`: what the omni-tool rail's entries ask
        // (research/57), without a hand on the rail.
        std::string which;
        words >> which;
        return game_menu_request::Inject(which);
    }
    if (verb == "moment") {
        // `mevr moment`: what the level's script did to the player (a track's walk, a teleport, a black screen; research/69).
        std::string rest;
        std::getline(words, rest);
        return authored_moment::Command(rest);
    }
    if (verb == "thespian") {
        // `mevr thespian [cards | watch on|off | say <words> | pick <position>]`: the live dialogue wheel as script cards, and
        // a reply taken by what a player would say (research/70).
        std::string rest;
        std::getline(words, rest);
        return thespian::Command(rest);
    }
    if (verb == "convo") {
        // `mevr convo [dump | world on|off|screen|vr | pick | skip | end]`: the conversation now (research/59), or how the next one
        // is shown. A level's conversations start from its script: `mevr instances BioSeqAct_StartConversation`, `mevr activate n 0`.
        std::string rest;
        std::getline(words, rest);
        std::string const trimmed = rest.substr(rest.find_first_not_of(' ') == std::string::npos ? rest.size() : rest.find_first_not_of(' '));
#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
        if (trimmed.rfind("world", 0) == 0) {
            return sequel_conversation_world::Console(trimmed.substr(5));  // `mevr convo world [on|off|auto]`: the sequels' (T49)
        }
#endif
        if (trimmed.rfind("flow", 0) == 0) {
            return conversation_flow::Command(trimmed.size() > 4 ? trimmed.substr(4) : std::string());  // `mevr convo flow [list|rescan|restore]`
        }
        if (trimmed.rfind("exit", 0) == 0) {
            return conversation_exit::Command(trimmed.substr(4));  // `mevr convo exit [on|walk|hold|off|auto|status]`
        }
        return conversation_world::Command(rest);
    }
    if (verb == "voices") {
        // `mevr voices [status | census [seconds] | overheard on|off | gun on|off]`: where sounds come from on foot (research/69 A1,
        // A2); the census lists every sound source's owner, cue and whether the game placed it.
        std::string rest;
        std::getline(words, rest);
        return sound_place::Command(rest);
    }
    if (verb == "knockdown") { std::string rest; std::getline(words, rest); return knockdown::Console(rest); }  // research/76 9.2
    if (verb == "flinch") { std::string rest; std::getline(words, rest); return hit_reaction::Console(rest); }  // research/92
    if (verb == "pose") {
        // `mevr pose covers [lookat|steps] [on|off|auto]`: what the player's tree composes in first person, covered (research/76).
        std::string sub;
        words >> sub;
        std::string rest;
        std::getline(words, rest);
        if (!rest.empty() && rest[0] == ' ') rest.erase(0, 1);
        return sub == "covers" ? pose_covers::Command(rest) : sub == "paused" ? paused_body::Command(rest)
            : std::string("usage: mevr pose covers [lookat|steps] [on|off|auto] | paused [on|off|auto]");
    }
    if (verb == "collar") {
        // `mevr collar ...`: the cap over the hidden head's open collar (research/29 "The collar cap").
        std::string rest;
        std::getline(words, rest);
        if (!rest.empty() && rest[0] == ' ') rest.erase(0, 1);
        return collar_cap::Command(rest);
    }
    if (verb == "body") {
        // `mevr body`: Shepard's drawn dimensions against the player's (research/58, the body's scale).
        std::string rest;
        std::getline(words, rest);
        return body_probe::Command(rest);
    }
    if (verb == "guimouse") {
        // `mevr guimouse`: where the game's Flash cursor is (research/57 section 6).
        std::string rest;
        std::getline(words, rest);
        return gui_cursor::Command(rest);
    }
    if (verb == "uiworld") {
        // `mevr uiworld`: the game's UI world, its camera and our capture of it (research/57 section 7).
        std::string rest;
        std::getline(words, rest);
        return ui_world_figure::Command(rest);
    }
    if (verb == "guikey") {
        // `mevr guikey <event|w> ...` (research/57 section 6): GUI events through GuiKey, one per tick.
        std::string rest;
        std::getline(words, rest);
        return gui_cursor::KeyCommand(rest);
    }
    if (verb == "inv") {
        // `mevr inv [list] | slot <n> | slots | equip <i>` (research/57 section 6: the touch inventory's data path).
        std::string rest;
        std::getline(words, rest);
        return inventory_probe::Command(rest);
    }
    if (verb == "armfx") {
        // `mevr armfx emt|find|crust|tint` (research/106 section 7: the biotic arm spike, test only).
        std::string rest;
        std::getline(words, rest);
        return arm_fx_probe::Command(rest);
    }
    if (verb == "holo") {
        // `mevr holo spawn|effect|scale|move|info|clear` (research/57 section 4: the squad holograms' experiment).
        std::string rest;
        std::getline(words, rest);
        return holo_probe::Command(rest);
    }
    if (verb == "panel") {
        // `mevr panel list` | `mevr panel <tag> show|hide|var <path>|invoke <method>|movie` (research/53).
        std::string tag, sub, arg;
        words >> tag >> sub >> arg;
        return galaxy_dump::Panel(pc, tag, sub.empty() ? "list" : sub, arg);
    }
    if (verb == "instances") {
        // `mevr instances <Package.Class> [text]`: live objects of that class (or a subclass) whose full name holds the text, each
        // with the actor it belongs to and that actor's place; on `find`'s list (for `use`, `props`, `loot`...). Up to 60.
        std::string path, filter;
        words >> path >> filter;
        ue3::Reflection& r = ue3::runtime::Get();
        ue3::Class* const cls = path.empty() ? nullptr : r.FindClass(path);
        if (cls == nullptr) {
            return std::string("usage: mevr instances <Package.Class> [text] (no such class)");
        }
        ue3::Class* const actorClass = r.FindClass("Engine.Actor");
        gFound.clear();
        std::string out;
        int total = 0;
        for (std::int32_t i = 0, n = r.ObjectCount(); i < n; ++i) {
            ue3::Object* const o = r.ObjectAt(i);
            if (o == nullptr || !r.IsAlive(o) || !r.IsA(o, cls)) {
                continue;
            }
            std::string const name = r.FullName(o);
            if (name.find("Default__") != std::string::npos || (!filter.empty() && name.find(filter) == std::string::npos)) {
                continue;
            }
            ++total;
            if (gFound.size() >= 60) {
                continue;
            }
            ue3::Object* owner = o;
            for (int depth = 0; owner != nullptr && depth < 8 && !(actorClass != nullptr && r.IsA(owner, actorClass)); ++depth) {
                owner = r.OuterOf(owner);
            }
            out += std::format("\n[{}] {}", gFound.size(), name);
            if (owner != nullptr && owner != o) {
                out += " (of " + r.NameText(owner) + ")";
            }
            if (auto const at = owner != nullptr ? player::Location(owner) : std::nullopt) {
                out += std::format(" at {:.0f} {:.0f} {:.0f}", at->x, at->y, at->z);
            }
            gFound.push_back(o);
        }
        return std::format("{} instances{}", total, out);
    }
    if (verb == "vslot") {
        // `mevr vslot <n> <hex offset>`: for object n of `find`'s list (after `mevr instances`), the function its C++ vtable
        // holds at that byte offset, as exe+RVA (reading a native's virtual call: research/69 "Walking to marks").
        std::size_t index = 0;
        std::string offsetText;
        words >> index >> offsetText;
        if (index >= gFound.size() || offsetText.empty()) {
            return std::string("usage: mevr vslot <n of mevr instances> <hex byte offset>");
        }
        // A kept object may be gone (a level changed since `instances`), and the offset is typed by hand: alive, parsed without
        // throwing, aligned and within a vtable's reach, read under SEH (the Codex review, 2026-11-11).
        std::size_t offset = 0;
        std::string_view const hex = std::string_view(offsetText).substr(offsetText.starts_with("0x") || offsetText.starts_with("0X") ? 2 : 0);
        if (std::from_chars(hex.data(), hex.data() + hex.size(), offset, 16).ec != std::errc{} || offset % sizeof(void*) != 0 || offset >= 0x2000) {
            return std::string("mevr vslot: the offset is a hex byte offset, a multiple of 8, under 0x2000");
        }
        if (!ue3::runtime::IsAlive(gFound[index])) {
            return std::format("mevr vslot: object {} is gone (mevr instances again)", index);
        }
        auto const base = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
        std::uintptr_t vtable = 0, fn = 0;
        if (!ReadVtableSlot(gFound[index], offset, vtable, fn)) {
            return std::format("mevr vslot: object {}'s vtable slot +0x{:X} can't be read", index, offset);
        }
        return std::format("{}: vtable exe+0x{:X}, slot +0x{:X} = exe+0x{:X}", ue3::runtime::Get().FullName(gFound[index]),
            vtable - base, offset, fn - base);
    }
    if (verb == "classes") {
        // `mevr classes <text>`: the loaded script classes whose name holds the text (case-insensitive), each with its parent;
        // each class's default object goes on `find`'s list (for `props` and `funcs`). Auditing the game's UIs (research/53).
        std::string pattern;
        words >> pattern;
        if (pattern.empty()) {
            return std::string("usage: mevr classes <text>");
        }
        auto const lower = [](std::string v) {
            std::transform(v.begin(), v.end(), v.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            return v;
        };
        std::string const want = lower(pattern);
        ue3::Reflection& r = ue3::runtime::Get();
        ue3::Class* const classClass = r.ClassClass();
        std::vector<std::pair<std::string, ue3::Object*>> classes;
        std::map<std::string, ue3::Object*> defaults;
        for (std::int32_t i = 0, n = r.ObjectCount(); i < n; ++i) {
            ue3::Object* const o = r.ObjectAt(i);
            if (o == nullptr || !r.IsAlive(o)) {
                continue;
            }
            std::string const name = r.NameText(o);
            if (lower(name).find(want) == std::string::npos) {
                continue;
            }
            if (r.ClassOf(o) == classClass) {
                classes.emplace_back(name, o);
            } else if (name.starts_with("Default__")) {
                defaults[name.substr(9)] = o;
            }
        }
        std::sort(classes.begin(), classes.end());
        gFound.clear();
        std::string out = std::format("{} classes", classes.size());
        for (auto const& [name, cls] : classes) {
            if (gFound.size() >= 300) {
                out += "\n(the first 300)";
                break;
            }
            ue3::Struct* const super = r.SuperOf(reinterpret_cast<ue3::Struct const*>(cls));
            auto const d = defaults.find(name);
            out += std::format("\n[{}] {} : {}", gFound.size(), r.PathName(cls), super != nullptr ? r.NameText(super) : "-");
            gFound.push_back(d != defaults.end() ? d->second : cls);
        }
        return out;
    }
    if (verb == "reticles") {
        return screen_reticle::Command();
    }
    if (verb == "funcs") {
        // `mevr funcs <n> <text>`: the n-th of `find`'s functions (its class chain) whose name holds the text, with parameters.
        std::size_t index = 0;
        std::string pattern;
        words >> index >> pattern;
        ue3::Reflection& r = ue3::runtime::Get();
        if (index >= gFound.size() || !r.IsAlive(gFound[index])) {
            return std::format("mevr funcs: no object {} (mevr find first)", index);
        }
        auto const lower = [](std::string v) {
            std::transform(v.begin(), v.end(), v.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            return v;
        };
        std::string const want = lower(pattern);
        std::string out = r.FullName(gFound[index]) + ":";
        int shown = 0;
        for (ue3::Struct* c = r.ClassOf(gFound[index]); c != nullptr && shown < 50; c = r.SuperOf(c)) {
            for (ue3::Field* f = r.ChildrenOf(c); f != nullptr && shown < 50; f = r.NextOf(f)) {
                if (r.ClassOf(f) != r.FunctionClass() || lower(r.NameText(f)).find(want) == std::string::npos) {
                    continue;
                }
                std::string params;
                for (ue3::ParamSpec const& ps : r.Parameters(reinterpret_cast<ue3::Function*>(f))) {
                    params += (params.empty() ? "" : ", ") + ps.name;
                }
                out += std::format("\n  {}.{}({})", r.NameText(c), r.NameText(f), params);
                ++shown;
            }
        }
        return out;
    }
    if (verb == "origin") {
        // `mevr origin <n>`: the n-th of `find` (a Kismet event) gives its Originator (the actor it belongs to), appended to the list.
        std::size_t index = 0;
        words >> index;
        ue3::Reflection& r = ue3::runtime::Get();
        if (index >= gFound.size() || !r.IsAlive(gFound[index])) {
            return std::format("mevr origin: no object {} (mevr find first)", index);
        }
        ue3::Object* const origin = gEventOriginator.Read<ue3::Object*>(gFound[index]).value_or(nullptr);
        if (origin == nullptr) {
            return std::format("{} has no Originator", r.FullName(gFound[index]));
        }
        gFound.push_back(origin);
        auto const at = player::Location(origin);
        return std::format("[{}] {}{}", gFound.size() - 1, r.FullName(origin), at ? std::format(" at {:.0f} {:.0f} {:.0f}", at->x, at->y, at->z) : std::string());
    }
    if (verb == "used") {
        // `mevr used <n>`: an art placeable's behaviour (the n-th of `find`) told the player's pawn used it
        // (BioArtPlaceableBehavior.OnArtPlaceableUsed: the event its Kismet BioSeqEvt_ArtPlaceableUsed listens for).
        std::size_t index = 0;
        words >> index;
        ue3::Reflection& r = ue3::runtime::Get();
        if (index >= gFound.size() || !r.IsAlive(gFound[index])) {
            return std::format("mevr used: no object {} (mevr find first)", index);
        }
        ue3::Function* const f = r.FindFunction(r.ClassOf(gFound[index]), "OnArtPlaceableUsed");
        if (f == nullptr) {
            return std::format("{} has no OnArtPlaceableUsed", r.FullName(gFound[index]));
        }
        ue3::Params parms(r, f);
        parms.Set("User", pawn);
        bool const called = ue3::runtime::Call(gFound[index], f, parms);
        return std::format("{}.OnArtPlaceableUsed(the player's pawn) called {}", r.FullName(gFound[index]), called);
    }
    if (verb == "spawnpawn") {
        // `mevr spawnpawn <ActorType path> [count 1] [distanceM 8] [spreadM 2] [hostile|ring|hostile,ring]` (the powers QA arena, 2026-11-07): the game's own
        // BioSPGame.SpawnPawn(TheActorType, SpawnLocation, SpawnRotation, bIsPlayer=false) builds a whole NPC from its BioActorType
        // (e.g. BIOA_UNC_C.Mercenary.MIN_MercenaryHumanMaleRocketSoldier), in a row across the player's facing, `distanceM` ahead,
        // each facing the player. Says what each one is: its class, health, whether it's hostile to the player.
        std::string type;
        int count = 1;
        float distanceM = 8.0f, spreadM = 2.0f;
        std::string mode;
        words >> type >> count >> distanceM >> spreadM >> mode;
        ue3::Reflection& r = ue3::runtime::Get();
        auto const objectField = [&](ue3::Object* o, std::string_view field) -> ue3::Object* {
            if (o == nullptr) {
                return nullptr;
            }
            auto const info = r.PropertyOf(r.ClassOf(o), field);
            if (!info) {
                return nullptr;
            }
            ue3::Object* value = nullptr;
            std::memcpy(&value, reinterpret_cast<std::uint8_t const*>(o) + info->offset, sizeof value);
            return value;
        };
        ue3::Object* const game = objectField(objectField(pc, "WorldInfo"), "Game");
        if (type.empty() || game == nullptr) {
            return std::string(game == nullptr ? "mevr spawnpawn: no WorldInfo.Game" : "usage: mevr spawnpawn <ActorType path> [count] [distanceM] [spreadM]");
        }
        ue3::Function* const spawn = r.FindFunction(r.ClassOf(game), "SpawnPawn");
        if (spawn == nullptr) {
            return std::format("{} has no SpawnPawn", r.FullName(game));
        }
        std::optional<ue3::Vector> const at = player::Location(pawn);
        std::optional<ue3::Rotator> const facing = player::Rotation(pawn);
        if (!at || !facing) {
            return std::string("mevr spawnpawn: no player place");
        }
        constexpr double kUnitsPerRad = 32768.0 / 3.14159265358979;
        double const yaw = facing->yaw / kUnitsPerRad;
        double const fx = std::cos(yaw), fy = std::sin(yaw);
        count = std::clamp(count, 1, 40);
        ue3::memory::OwnedString const name(ue3::memory::Widen(type));
        ue3::Function* const hostile = r.FindFunction(r.ClassOf(pawn), "IsHostile");
        // "hostile": the level's first live combat squad (a BioSquadCombat, as UNC20's mercenaries are in).
        ue3::Object* combatSquad = nullptr;
        if (mode.find("hostile") != std::string::npos) {
            for (std::int32_t i = 0, n = r.ObjectCount(); i < n && combatSquad == nullptr; ++i) {
                ue3::Object* const o = r.ObjectAt(i);
                if (o != nullptr && r.IsAlive(o) && r.NameText(r.ClassOf(o)) == "BioSquadCombat" &&
                    r.FullName(o).find("Default__") == std::string::npos) {
                    combatSquad = o;
                }
            }
            if (combatSquad == nullptr) {
                return std::string("mevr spawnpawn: no BioSquadCombat in this level to join");
            }
        }
        std::string out = std::format("mevr spawnpawn {} x{} at {:.1f} m:", type, count, distanceM);
        int made = 0;
        bool const ring = mode.find("ring") != std::string::npos;  // "ring": all around the player, each facing them
        for (int i = 0; i < count; ++i) {
            double const side = (i - (count - 1) / 2.0) * spreadM * 100.0;
            ue3::Vector where{static_cast<float>(at->x + fx * distanceM * 100.0 - fy * side),
                static_cast<float>(at->y + fy * distanceM * 100.0 + fx * side), at->z};
            ue3::Rotator back{0, static_cast<std::int32_t>(facing->yaw + 32768), 0};
            if (ring) {
                double const a = yaw + 2.0 * 3.14159265358979 * (i + 0.5) / count;
                where = {static_cast<float>(at->x + std::cos(a) * distanceM * 100.0), static_cast<float>(at->y + std::sin(a) * distanceM * 100.0), at->z};
                back.yaw = static_cast<std::int32_t>(a * kUnitsPerRad + 32768.0);
            }
            ue3::Params parms(r, spawn);
            parms.Set("TheActorType", name.Get());
            parms.Set("SpawnLocation", where);
            parms.Set("SpawnRotation", back);
            parms.SetBool("bIsPlayer", false);
            bool const called = ue3::runtime::Call(game, spawn, parms);
            ue3::Object* const made1 = parms.Return<ue3::Object*>().value_or(nullptr);
            if (made1 != nullptr) {
                ++made;
                gFound.push_back(made1);
            }
            std::string squadText;
            if (made1 != nullptr && combatSquad != nullptr) {
                ue3::Object* const behavior = objectField(objectField(made1, "m_oBehavior"), "m_oSquadInterface");  // BioPawnSquadInterface
                ue3::Function* const change = behavior != nullptr ? r.FindFunction(r.ClassOf(behavior), "ChangeSquads") : nullptr;
                if (change != nullptr) {
                    ue3::Params c(r, change);
                    c.Set("NewSquad", combatSquad);
                    squadText = std::format(", ChangeSquads({}) {}", r.NameText(combatSquad), ue3::runtime::Call(behavior, change, c));
                } else {
                    squadText = ", no ChangeSquads";
                }
            }
            std::string hostileText = "?";
            if (made1 != nullptr && hostile != nullptr) {
                ue3::Params h(r, hostile);
                h.Set("Other", made1);
                if (ue3::runtime::Call(pawn, hostile, h)) {
                    hostileText = h.ReturnBool().value_or(false) ? "hostile" : "not hostile";
                }
            }
            out += std::format("\n  #{} called {}: {} ({}{})", i, called, made1 != nullptr ? r.FullName(made1) : std::string("nothing"), hostileText,
                squadText);
        }
        out += std::format("\n  {} made; they're appended to the found list (mevr props <n>, mevr call <n> <Function>)", made);
        return out;
    }
    if (verb == "call1") {
        // `mevr call1 <n> <Function> <m>`: the n-th found object's function called with the m-th found object as its first
        // parameter (the rest left zero), e.g. a behaviour's ChangeSquads(squad).
        std::size_t index = 0, arg = 0;
        std::string name;
        words >> index >> name >> arg;
        ue3::Reflection& r = ue3::runtime::Get();
        if (index >= gFound.size() || arg >= gFound.size() || !r.IsAlive(gFound[index]) || !r.IsAlive(gFound[arg]) || name.empty()) {
            return std::string("usage: mevr call1 <n> <Function> <m> (mevr find or instances first)");
        }
        ue3::Function* const f = r.FindFunction(r.ClassOf(gFound[index]), name);
        if (f == nullptr) {
            return std::format("{} has no {}", r.FullName(gFound[index]), name);
        }
        ue3::Params parms(r, f);
        ue3::ParamSpec const* first = nullptr;
        for (ue3::ParamSpec const& spec : parms.Specs()) {
            if (&spec != parms.ReturnSpec() && first == nullptr) {
                first = &spec;
            }
        }
        if (first == nullptr || !parms.Set(first->name, gFound[arg])) {
            return std::format("{}'s first parameter isn't an object", name);
        }
        bool const called = ue3::runtime::Call(gFound[index], f, parms);
        return std::format("{}.{}({}) called {}{}", r.FullName(gFound[index]), name, r.FullName(gFound[arg]), called,
            parms.ReturnBool() ? std::format(", returned {}", *parms.ReturnBool()) : std::string());
    }
    if (verb == "call") {
        // `mevr call <n> <Function>`: a function without parameters (a return value is fine) called on the n-th of `find` /
        // `instances` through ProcessEvent (research: e.g. SFXGameModeDefault.Used, what A does on the current selection).
        std::size_t index = 0;
        std::string name;
        words >> index >> name;
        ue3::Reflection& r = ue3::runtime::Get();
        if (index >= gFound.size() || !r.IsAlive(gFound[index]) || name.empty()) {
            return std::string("usage: mevr call <n> <Function> (mevr find or instances first)");
        }
        ue3::Function* const f = r.FindFunction(r.ClassOf(gFound[index]), name);
        if (f == nullptr) {
            return std::format("{} has no {}", r.FullName(gFound[index]), name);
        }
        ue3::Params parms(r, f);
        for (ue3::ParamSpec const& spec : parms.Specs()) {
            if (&spec != parms.ReturnSpec()) {
                return std::format("{} takes parameters: mevr call only calls functions without them", name);
            }
        }
        bool const called = ue3::runtime::Call(gFound[index], f, parms);
        return std::format("{}.{} called {}{}", r.FullName(gFound[index]), name, called,
            parms.ReturnBool() ? std::format(", returned {}", *parms.ReturnBool()) : std::string());
    }
    if (verb == "use" || verb == "activate") {
        // `mevr use <n>`: the n-th of `find` used by the player's pawn (Actor.UsedBy: what A on it does). `mevr activate <n> [input]`:
        // a Kismet op's input fired (SequenceOp.ForceActivateInput).
        std::size_t index = 0;
        int input = 0;
        words >> index >> input;
        ue3::Reflection& r = ue3::runtime::Get();
        if (index >= gFound.size() || !r.IsAlive(gFound[index])) {
            return std::format("mevr {}: no object {} (mevr find first)", verb, index);
        }
        ue3::Object* const target = gFound[index];
        ue3::Function* const f = r.FindFunction(r.ClassOf(target), verb == "use" ? "UsedBy" : "ForceActivateInput");
        if (f == nullptr) {
            return std::format("{} has no {}", r.FullName(target), verb == "use" ? "UsedBy" : "ForceActivateInput");
        }
        ue3::Params parms(r, f);
        if (verb == "use") {
            parms.Set("User", pawn);
        } else {
            parms.Set("InputIdx", static_cast<std::int32_t>(input));
        }
        bool const called = ue3::runtime::Call(target, f, parms);
        return std::format("{}.{} called {}{}", r.FullName(target), verb == "use" ? "UsedBy(the player's pawn)" : std::format("ForceActivateInput({})", input),
            called, verb == "use" ? std::format(", returned {}", parms.ReturnBool().value_or(false)) : std::string());
    }
    if (verb == "props" || verb == "setprop") {
        // `mevr props <n>`: the n-th of `find`'s properties; `mevr setprop <n> <field> <value>`: one written (research).
        std::size_t index = 0;
        std::string field, value;
        words >> index >> field >> value;
        if (index >= gFound.size() || !ue3::runtime::IsAlive(gFound[index])) {
            return std::format("mevr {}: no object {} (mevr find first)", verb, index);
        }
        return verb == "props" ? galaxy_dump::Props(gFound[index]) : galaxy_dump::SetProperty(gFound[index], field, value);
    }
    if (verb == "hide") {
        // `mevr hide <n> [0|1]`: Actor.SetHidden on the n-th of `find` (1, the default, hides; 0 shows).
        std::size_t index = 0;
        int hide = 1;
        words >> index >> hide;
        ue3::Reflection& r = ue3::runtime::Get();
        if (index >= gFound.size() || !r.IsAlive(gFound[index])) {
            return std::format("mevr hide: no object {} (mevr find first)", index);
        }
        ue3::Function* const f = r.FindFunction(r.ClassOf(gFound[index]), "SetHidden");
        if (f == nullptr) {
            return r.FullName(gFound[index]) + " has no SetHidden";
        }
        ue3::Params parms(r, f);
        parms.SetBool("bNewHidden", hide != 0);
        bool const called = ue3::runtime::Call(gFound[index], f, parms);
        return std::format("{}.SetHidden({}) called {}", r.FullName(gFound[index]), hide != 0, called);
    }
    if (verb == "near") {
        // `mevr near <x> <y> <z> <radius> [text]`: live actors within the radius (units) of a point, nearest first, with their
        // places (finding where things stand, e.g. the CIC's galaxy map platform). Up to 60.
        double x = 0.0, y = 0.0, z = 0.0, radius = 500.0;
        std::string filter;
        words >> x >> y >> z >> radius >> filter;
        ue3::Reflection& r = ue3::runtime::Get();
        std::vector<std::pair<double, std::string>> found;
        for (std::int32_t i = 0, n = r.ObjectCount(); i < n; ++i) {
            ue3::Object* const o = r.ObjectAt(i);
            if (o == nullptr || !ue3::IsA(o, gActorClassRef) || !r.IsAlive(o)) {
                continue;
            }
            auto const at = player::Location(o);
            if (!at) {
                continue;
            }
            double const d = std::sqrt((at->x - x) * (at->x - x) + (at->y - y) * (at->y - y) + (at->z - z) * (at->z - z));
            std::string const name = r.FullName(o);
            if (d > radius || name.find("Default__") != std::string::npos || (!filter.empty() && name.find(filter) == std::string::npos)) {
                continue;
            }
            found.emplace_back(d, std::format("{:6.0f}  ({:.0f}, {:.0f}, {:.0f})  {}", d, at->x, at->y, at->z, name));
        }
        std::sort(found.begin(), found.end());
        std::string out = std::format("{} actors within {:.0f} of ({:.0f}, {:.0f}, {:.0f})", found.size(), radius, x, y, z);
        for (std::size_t i = 0; i < std::min<std::size_t>(found.size(), 60); ++i) {
            out += "\n" + found[i].second;
        }
        return out;
    }
    if (verb == "setloc") {
        // "mevr setloc X Y Z" moves the player; "mevr setloc <n> X Y Z" the n-th object `find`/`instances`/`spawnpawn` listed
        // (tools/power-arc-cover.ps1: a spawned enemy put on its spot behind cover).
        std::vector<float> numbers;
        for (float v = 0.0f; words >> v;) {
            numbers.push_back(v);
        }
        if (numbers.size() != 3 && numbers.size() != 4) {
            return std::string("usage: mevr setloc [n] X Y Z");
        }
        ue3::Object* actor = pawn;
        if (numbers.size() == 4) {
            std::size_t const index = static_cast<std::size_t>(std::max(0.0f, numbers[0]));
            if (index >= gFound.size() || !ue3::runtime::Get().IsAlive(gFound[index])) {
                return std::format("mevr setloc: no object {} (mevr instances first)", index);
            }
            actor = gFound[index];
            numbers.erase(numbers.begin());
        }
        ue3::Vector const to{numbers[0], numbers[1], numbers[2]};
        ue3::Function* const setLocation = gSetLocationRef.Get();
        if (setLocation == nullptr) {
            return std::string("(Engine.Actor.SetLocation not found)");
        }
        ue3::Params parms(ue3::runtime::Get(), setLocation);
        parms.Set("NewLocation", to);
        ue3::runtime::Call(actor, setLocation, parms);  // the native through ProcessEvent (game thread: this tick)
        write_journal::Wrote("ConsoleRequest.SetLocation", actor, 0);
        std::optional<ue3::Vector> const at = player::Location(actor);
        std::optional<bool> const ok = parms.Return<bool>();
        std::snprintf(text, sizeof(text), "%s returned %s: now %.1f %.1f %.1f", ue3::runtime::Get().FullName(actor).c_str(),
                      ok ? (*ok ? "true" : "false") : "?", at ? at->x : 0.0f, at ? at->y : 0.0f, at ? at->z : 0.0f);
        return std::string(text);
    }
    if (verb == "density") {
        float cell = 2000.0f;
        words >> cell;
        return Density(pawn, cell > 1.0f ? cell : 2000.0f);
    }
    if (verb == "crowd") {
        float cell = 1500.0f;
        words >> cell;
        return Crowd(pawn, cell > 1.0f ? cell : 1500.0f);
    }
    if (verb == "stream") {
        return Streams(pawn, words);
    }
    if (verb == "lens") {
        std::string sub;
        words >> sub;
        return lens_effects::Console(sub);  // game/LensEffects: depth of field and bloom (off, game, status)
    }
    if (verb == "captures") {
        return Captures(pc, words);  // the level's scene captures and their switches; `hold`: game/CaptureHold (research/128)
    }
    if (verb == "weapon") {
        std::string which;
        words >> which;
#if defined(MEVR_GAME_LE1)
        return holsters::DrawByName(which);  // the holsters' draw (SwitchToWeapon), for the measuring loop's scoped runs
#else
        (void)which;
        return std::string("mevr weapon: LE1 only (the body holsters)");
#endif
    }
    if (verb == "kick") {
        std::string rest;
        std::getline(words, rest);
        return gun_kick::Command(rest);  // synthetic shots for the gun kick (research/24 section 8)
    }
    if (verb == "cockpit") {
        std::string rest;
        std::getline(words, rest);
        return cockpit_probe::Command(rest);  // the in-game cockpit's experiment (research/47)
    }
    if (verb == "camera") {
        std::string rest;
        std::getline(words, rest);
        return camera_probe::Command(rest);  // `mevr camera trace <seconds>`: the view against the pawn, tick by tick
    }
    if (verb == "animtree") {  // the player's AnimTree node by node (game/CombatStance; ME1's shot kick, 2026-12-11)
        std::string rest;
        std::getline(words, rest);
        return combat_stance::DumpAnimTree(rest.empty() ? rest : rest.substr(1));
    }
    if (verb == "contact") {
        std::string rest;
        std::getline(words, rest);
        return hand_contact::Command(rest);  // `mevr contact [on|off|auto|people]` (research/73, hand contact)
    }
    if (verb == "gunhand") {
        std::string rest;
        std::getline(words, rest);
        return gun_hand::Command(rest);  // `mevr gunhand [status|left|right|auto]` (research/89, the gun in either hand)
    }
    if (verb == "anim") {
        std::string rest;
        std::getline(words, rest);
        return anim_driver::Command(rest);  // `mevr anim list|play|at|pause|resume|stop|status` (game/AnimDriver)
    }
    if (verb == "gaze") {
        std::string rest;
        std::getline(words, rest);
        return squad_gaze::Command(rest);  // `mevr gaze [status|on|off|auto]` (game/SquadGaze: the squad's idle looks)
    }
    if (verb == "dance") {
        std::string rest;
        std::getline(words, rest);
        return dance_stage::Command(rest);  // `mevr dance load|list|add|next|stop|status` (game/DanceStage, tools/dance-stage)
    }
    if (verb == "hair") {
        std::string rest;
        std::getline(words, rest);
        return hair::Command(rest);  // `mevr hair [on|off|auto | people | trace <s> | mesh <n> <path> | standins on|off]`
    }
    if (verb == "armik") {
        std::string rest;
        std::getline(words, rest);
        return arm_ik::Command(rest);  // `mevr armik step [off|camera] [units]` (research/le2-vrik.md, root-motion steps)
    }
    if (verb == "vfx") {
        std::string rest;
        std::getline(words, rest);
        return power_vfx::Command(rest);  // the power VFX: a test dash without the power, its state (research/86 section 9.7)
    }
    if (verb == "qa") {
        std::string rest;
        std::getline(words, rest);
        return qa_combo::Command(rest);  // the QA combinations' runtime adapter (research/88, tools/qa-combos)
    }
    if (verb == "shake") {
        std::string rest;
        std::getline(words, rest);
        return camera_shake::Command(rest);  // the game's camera shakes in VR (research/71)
    }
    if (verb == "vent") {
        std::string rest;
        std::getline(words, rest);
        return vent::Command(rest);  // the vent's tests without the controllers: heat, the visible rack (research/45)
    }
    if (verb == "reload") {
        std::string rest;
        std::getline(words, rest);
        return reload::Command(rest);  // the sequels' reload by hand: the ammo, the game's own reload (`try`)
    }
    if (verb == "spectator") {
        std::string rest;
        std::getline(words, rest);
        return spectator::Command(rest);  // the spectator camera (research/49)
    }
    if (verb == "vehicle") {
        std::string rest;
        std::getline(words, rest);
        return cockpit_probe::VehicleCommand(rest);  // what a console `open <map>` produced; `enter` gets in
    }
    return std::string("unknown: mevr loc | mevr setloc X Y Z | mevr density [cellUU] | mevr crowd [cellUU] | mevr stream list|touch|chunks|states|state | mevr weapon <pistol|shotgun|assault|sniper> | mevr vent heat|rack|part | mevr kick [recoilDeg] [shots] [ms] | mevr shake [screen <0..1> | view on|off] | mevr cockpit ... | mevr vehicle [enter] | mevr spectator ... | mevr omni <screen> | mevr holo ... | mevr inv ... | mevr guimouse | mevr guikey ... | mevr uiworld");
}

#endif

#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)

// "mevr instances <Package.Class> [text]" and "mevr activate <n> [input]" on ME2 and ME3 (LE1's lines, the same output; ME3's since lane
// FPC3, for its conversations' fixtures): the live
// objects of a class whose full name holds the text (up to 60 kept for `activate`), and a Kismet op's input fired
// (Engine.SequenceOp.ForceActivateInput), as LE1's tools/conversation-launch.ps1 starts a scene: a level's conversations start
// from its script (`mevr instances SFXGame.BioSeqAct_StartConversation`, `mevr activate n 0`; research/le2-cinema.md).
std::vector<ue3::Object*> gFoundLe2;

std::string InstancesLe2(std::istringstream& words) {
    std::string path, filter;
    words >> path >> filter;
    ue3::Reflection& r = ue3::runtime::Get();
    ue3::Class* const cls = path.empty() ? nullptr : r.FindClass(path);
    if (cls == nullptr) {
        return std::string("usage: mevr instances <Package.Class> [text] (no such class)");
    }
    ue3::Class* const actorClass = r.FindClass("Engine.Actor");
    gFoundLe2.clear();
    std::string out;
    int total = 0;
    for (std::int32_t i = 0, n = r.ObjectCount(); i < n; ++i) {
        ue3::Object* const o = r.ObjectAt(i);
        if (o == nullptr || !r.IsAlive(o) || !r.IsA(o, cls)) {
            continue;
        }
        std::string const name = r.FullName(o);
        if (name.find("Default__") != std::string::npos || (!filter.empty() && name.find(filter) == std::string::npos)) {
            continue;
        }
        ++total;
        if (gFoundLe2.size() >= 60) {
            continue;
        }
        ue3::Object* owner = o;
        for (int depth = 0; owner != nullptr && depth < 8 && !(actorClass != nullptr && r.IsA(owner, actorClass)); ++depth) {
            owner = r.OuterOf(owner);
        }
        out += std::format("\n[{}] {}", gFoundLe2.size(), name);
        if (owner != nullptr && owner != o) {
            out += " (of " + r.NameText(owner) + ")";
        }
        if (auto const at = owner != nullptr ? player::Location(owner) : std::nullopt) {
            out += std::format(" at {:.0f} {:.0f} {:.0f}", at->x, at->y, at->z);
        }
        gFoundLe2.push_back(o);
    }
    return std::format("{} instances{}", total, out);
}

// "mevr setloc <n> X Y Z" on ME2: the n-th object `mevr instances` found moved there with its own Actor.SetLocation (one actor;
// the console's `set` moves every instance of a class). The powers' check moves one drone the level's own factory made in front
// of Shepard with it (tools/le2-halcyon-run/powers.ps1 -Drone).
ue3::FunctionRef gLe2SetLocation{"Engine.Actor.SetLocation", ue3::kEveryGame};

std::string SetLocationLe2(std::istringstream& words) {
    std::size_t index = 0;
    ue3::Vector to{};
    if (!(words >> index >> to.x >> to.y >> to.z)) {
        return "usage: mevr setloc <n> X Y Z (n from mevr instances)";
    }
    ue3::Reflection& r = ue3::runtime::Get();
    ue3::Function* const fn = gLe2SetLocation.Get();
    if (index >= gFoundLe2.size() || !r.IsAlive(gFoundLe2[index])) {
        return std::format("mevr setloc: no object {} (mevr instances first)", index);
    }
    if (fn == nullptr) {
        return "mevr setloc: Engine.Actor.SetLocation not found";
    }
    ue3::Object* const actor = gFoundLe2[index];
    ue3::Params parms(r, fn);
    parms.Set("NewLocation", to);
    bool const called = ue3::runtime::Call(actor, fn, parms);
    write_journal::Wrote("ConsoleRequest.SetLocation", actor, 0);
    std::optional<ue3::Vector> const at = player::Location(actor);
    return std::format("{}.SetLocation called {}, returned {}: now {:.0f} {:.0f} {:.0f}", r.FullName(actor), called,
        parms.ReturnBool().value_or(false), at ? at->x : 0.0f, at ? at->y : 0.0f, at ? at->z : 0.0f);
}

// "mevr spawnarch <n> X Y Z [yawDeg]" on the sequels (tests: tools/power-arc-cover.ps1): an actor spawned from the n-th object
// `mevr instances` found as its template (Engine.Actor.Spawn's ActorTemplate: a pawn archetype in memory, e.g. ME3's
// Char_Enemies.Archetypes.Cerberus.AssaultTrooper, which a loaded save carries without its encounter), and a pawn given its
// default controller (Engine.Pawn.SpawnDefaultController: the archetype's AI). Says what it made and whether it's hostile.
ue3::FunctionRef gLe2Spawn{"Engine.Actor.Spawn", ue3::kEveryGame};
ue3::FunctionRef gLe2SpawnController{"Engine.Pawn.SpawnDefaultController", ue3::kEveryGame};

std::string SpawnArchetypeLe2(ue3::Object* pc, std::istringstream& words) {
    std::size_t index = 0;
    ue3::Vector to{};
    float yawDeg = 0.0f;
    if (!(words >> index >> to.x >> to.y >> to.z)) {
        return "usage: mevr spawnarch <n> X Y Z [yawDeg] [noai] (n from mevr instances: the template)";
    }
    words >> yawDeg;
    std::string mode;
    words >> mode;
    bool const noAi = mode == "noai";  // stays where it's put (a fixture's enemy behind cover; its squad still makes it hostile)
    ue3::Reflection& r = ue3::runtime::Get();
    ue3::Function* const spawn = gLe2Spawn.Get();
    if (index >= gFoundLe2.size() || !r.IsAlive(gFoundLe2[index])) {
        return std::format("mevr spawnarch: no object {} (mevr instances first)", index);
    }
    if (spawn == nullptr || pc == nullptr) {
        return "mevr spawnarch: Engine.Actor.Spawn or the player controller not found";
    }
    ue3::Object* const source = gFoundLe2[index];
    ue3::Rotator const face{0, static_cast<std::int32_t>(std::lround(yawDeg * 65536.0 / 360.0)) & 0xFFFF, 0};
    ue3::Params p(r, spawn);
    bool const set = p.Set("SpawnClass", r.ClassOf(source)) && p.Set("SpawnLocation", to) && p.Set("SpawnRotation", face) &&
                     p.Set("ActorTemplate", source) && p.SetBool("bNoCollisionFail", true);
    if (!set) {
        return "mevr spawnarch: Spawn's parameters couldn't be set";
    }
    ue3::runtime::Call(pc, spawn, p);
    ue3::Object* const made = p.Return<ue3::Object*>().value_or(nullptr);
    write_journal::Wrote("ConsoleRequest.SpawnArchetype", made, 0);
    if (made == nullptr) {
        return std::format("mevr spawnarch: Spawn({}) gave no actor", r.FullName(source));
    }
    std::string out = std::format("mevr spawnarch: {} from {}", r.FullName(made), r.FullName(source));
    if (ue3::Function* const ai = gLe2SpawnController.Get(); ai != nullptr && player::IsBioPawn(made) && !noAi) {
        ue3::Params c(r, ai);
        out += std::format("; SpawnDefaultController called {}", ue3::runtime::Call(made, ai, c));
    } else if (noAi) {
        out += "; no controller (noai)";
    }
    // Its side is its squad (a pawn without one is nobody's enemy): the level's first combat squad, else any squad not the
    // player's, through the squad's own AddMember (as the level's AI factories do).
    if (player::IsBioPawn(made)) {
        ue3::Class* const squadClass = r.FindClass("SFXGame.BioBaseSquad");
        ue3::Object* const me = player::Pawn(pc);
        ue3::Object* playerSquad = nullptr;
        if (me != nullptr) {
            if (auto const info = r.PropertyOf(r.ClassOf(me), "Squad")) {
                std::memcpy(&playerSquad, reinterpret_cast<std::uint8_t const*>(me) + info->offset, sizeof playerSquad);
            }
        }
        ue3::Object* combat = nullptr;
        ue3::Object* other = nullptr;
        for (std::int32_t i = 0, n = r.ObjectCount(); squadClass != nullptr && i < n && combat == nullptr; ++i) {
            ue3::Object* const o = r.ObjectAt(i);
            if (o == nullptr || !r.IsAlive(o) || o == playerSquad || !r.IsA(o, squadClass) || r.FullName(o).find("Default__") != std::string::npos ||
                r.FullName(o).find(".TheWorld.") == std::string::npos) {
                continue;
            }
            if (r.NameText(r.ClassOf(o)).find("Combat") != std::string::npos) {
                combat = o;
            } else if (other == nullptr) {
                other = o;
            }
        }
        ue3::Object* const squad = combat != nullptr ? combat : other;
        ue3::Function* const add = squad != nullptr ? r.FindFunction(r.ClassOf(squad), "AddMember") : nullptr;
        if (add != nullptr) {
            ue3::Params a(r, add);
            a.Set("Pawn", made);
            a.SetBool("bCheckPlaypens", false);
            out += std::format("; {}.AddMember called {}", r.NameText(squad), ue3::runtime::Call(squad, add, a));
        } else {
            out += "; no squad to join";
        }
    }
    if (ue3::Function* const hostile = r.FindFunction(r.ClassOf(made), "IsHostile")) {
        ue3::Object* const me = player::Pawn(pc);
        if (me != nullptr) {
            ue3::Params h(r, hostile);
            h.Set("Other", me);
            ue3::runtime::Call(made, hostile, h);
            out += std::format("; hostile to the player: {}", h.ReturnBool().value_or(false));
        }
    }
    if (auto const at = player::Location(made)) {
        out += std::format("; at {:.0f} {:.0f} {:.0f}", at->x, at->y, at->z);
    }
    log::Info("console: {}", out);
    return out;
}

std::string ActivateLe2(std::istringstream& words) {
    std::size_t index = 0;
    int input = 0;
    words >> index >> input;
    ue3::Reflection& r = ue3::runtime::Get();
    if (index >= gFoundLe2.size() || !r.IsAlive(gFoundLe2[index])) {
        return std::format("mevr activate: no object {} (mevr instances first)", index);
    }
    ue3::Object* const target = gFoundLe2[index];
    ue3::Function* const f = r.FindFunction(r.ClassOf(target), "ForceActivateInput");
    if (f == nullptr) {
        return std::format("{} has no ForceActivateInput", r.FullName(target));
    }
    ue3::Params parms(r, f);
    parms.Set("InputIdx", static_cast<std::int32_t>(input));
    bool const called = ue3::runtime::Call(target, f, parms);
    return std::format("{}.ForceActivateInput({}) called {}", r.FullName(target), input, called);
}

// "mevr stream chunks [text]" / "mevr stream touch <n>" on the sequels (lane BETA5, ME2's Lazarus by script): ME1's verbs
// (research/50, research/59) for a sequel's level. `chunks` prints every streaming level's load state (loaded, visible, and
// what the game wants), so a script waits for a room's floor before it puts Shepard there (a teleport into a room whose art
// level wasn't visible dropped him through the world). `touch` calls the n-th object `mevr instances` found's own Touch event
// with the player's pawn (a BioTriggerStream: its script applies its streaming state, as the player walking into it does).
// Never the engine console's `streamlevelin`.
ue3::FieldRef gSqActorWorld{"Engine.Actor", "WorldInfo", ue3::kEveryGame};
ue3::FieldRef gSqStreamingLevels{"Engine.WorldInfo", "StreamingLevels", ue3::kEveryGame};
ue3::FieldRef gSqLevelPackage{"Engine.LevelStreaming", "PackageName", ue3::kEveryGame};
ue3::FieldRef gSqLevelLoaded{"Engine.LevelStreaming", "LoadedLevel", ue3::kEveryGame};
ue3::FieldRef gSqLevelShouldLoad{"Engine.LevelStreaming", "bShouldBeLoaded", ue3::kEveryGame};
ue3::FieldRef gSqLevelShouldShow{"Engine.LevelStreaming", "bShouldBeVisible", ue3::kEveryGame};
ue3::FieldRef gSqLevelVisible{"Engine.LevelStreaming", "bIsVisible", ue3::kEveryGame};

std::string StreamSequel(ue3::Object* pc, std::istringstream& words) {
    std::string sub, arg;
    words >> sub >> arg;
    ue3::Reflection& r = ue3::runtime::Get();
    ue3::Object* const pawn = pc != nullptr ? player::Pawn(pc) : nullptr;
    if (sub == "chunks") {
        ue3::Object* const world = pawn != nullptr ? gSqActorWorld.Read<ue3::Object*>(pawn).value_or(nullptr) : nullptr;
        auto const levels = gSqStreamingLevels.ElementsOf(world);
        if (!levels) {
            return "mevr stream chunks: no streaming levels (no pawn or world, or WorldInfo.StreamingLevels not read)";
        }
        auto lower = [](std::string text) {
            std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            return text;
        };
        std::string out = std::format("{} streaming levels (package loaded visible shouldLoad shouldShow)", levels->count);
        for (std::int32_t i = 0; i < levels->count; ++i) {
            ue3::Object* const level = *static_cast<ue3::Object**>(levels->At(i));
            if (level == nullptr || !r.IsAlive(level)) {
                continue;
            }
            auto const package = gSqLevelPackage.Read<ue3::Name>(level);
            std::string const name = package ? ue3::runtime::NameText(*package) : std::string("?");
            if (!arg.empty() && lower(name).find(lower(arg)) == std::string::npos) {
                continue;
            }
            auto flag = [&](ue3::FieldRef& field) { return field.ReadBool(level).value_or(false) ? '1' : '0'; };
            out += std::format("\n{} loaded={} visible={} shouldLoad={} shouldShow={}", name,
                gSqLevelLoaded.Read<ue3::Object*>(level).value_or(nullptr) != nullptr ? '1' : '0', flag(gSqLevelVisible),
                flag(gSqLevelShouldLoad), flag(gSqLevelShouldShow));
        }
        return out;
    }
    if (sub == "touch") {
        std::size_t index = 0;
        std::from_chars(arg.data(), arg.data() + arg.size(), index);
        if (arg.empty() || index >= gFoundLe2.size() || !r.IsAlive(gFoundLe2[index]) || pawn == nullptr) {
            return std::format("mevr stream touch: no object {} (mevr instances first) or no player pawn", arg);
        }
        ue3::Object* const target = gFoundLe2[index];
        ue3::Function* const touch = r.FindFunction(r.ClassOf(target), "Touch");
        if (touch == nullptr) {
            return std::format("{} has no Touch", r.FullName(target));
        }
        ue3::Params parms(r, touch);
        parms.Set("Other", pawn);
        parms.Set("HitLocation", player::Location(pawn).value_or(ue3::Vector{}));
        bool const called = ue3::runtime::Call(target, touch, parms);  // its script applies the streaming state
        log::Info("console: mevr stream touch: {}.Touch(the player's pawn) called {}", r.FullName(target), called);
        return std::format("{}.Touch(the player's pawn) called {} (`mevr stream chunks` shows the streaming)", r.FullName(target), called);
    }
    if (sub == "show") {
        // `mevr stream show <package> [on|off]` (ME1's, research/69 item 36; on the sequels since lane BETA8, research/81 section
        // 9.9: Mars' gondolas stream by the cable car's script, which no BioTriggerStream's Touch reaches): the streaming level's
        // bShouldBeLoaded and bShouldBeVisible written, the engine's level streaming loads and adds it on its next updates (off:
        // only hidden). A test aid, never a player's path.
        std::string value;
        words >> value;
        bool const on = !(value == "off" || value == "0" || value == "false");
        ue3::Object* const world = pawn != nullptr ? gSqActorWorld.Read<ue3::Object*>(pawn).value_or(nullptr) : nullptr;
        auto const levels = gSqStreamingLevels.ElementsOf(world);
        if (!levels || arg.empty()) return "usage: mevr stream show <package> [on|off] (mevr stream chunks lists them)";
        for (std::int32_t i = 0; i < levels->count; ++i) {
            ue3::Object* const level = *static_cast<ue3::Object**>(levels->At(i));
            auto const name = level != nullptr && r.IsAlive(level) ? gSqLevelPackage.Read<ue3::Name>(level) : std::nullopt;
            if (!name || _stricmp(ue3::runtime::NameText(*name).c_str(), arg.c_str()) != 0) continue;
            bool const wasLoad = gSqLevelShouldLoad.ReadBool(level).value_or(false), wasShow = gSqLevelShouldShow.ReadBool(level).value_or(false);
            if ((on && !gSqLevelShouldLoad.WriteBool(level, true)) || !gSqLevelShouldShow.WriteBool(level, on)) {
                return std::format("{}: bShouldBeLoaded/bShouldBeVisible not written", arg);
            }
            write_journal::Wrote("ConsoleRequest.streamShow (sequel)", level, 0);
            log::Info("console: mevr stream show {} {}: bShouldBeLoaded {} -> {}, bShouldBeVisible {} -> {}", arg, on ? "on" : "off", wasLoad ? 1 : 0,
                on ? 1 : (wasLoad ? 1 : 0), wasShow ? 1 : 0, on ? 1 : 0);
            return std::format("{}: bShouldBeLoaded {} -> {}, bShouldBeVisible {} -> {} (`mevr stream chunks` shows the streaming)", arg,
                wasLoad ? 1 : 0, on ? 1 : (wasLoad ? 1 : 0), wasShow ? 1 : 0, on ? 1 : 0);
        }
        return std::format("no streaming level {} (mevr stream chunks lists them)", arg);
    }
    if (sub == "hold" || sub == "drop") {
        // ME2 streams a room by where the player stands (BioTierInfo.FindTriggerForPosition picks the BioTriggerStream): a pawn
        // put in a room whose floor isn't visible yet falls through the world before it streams in. `hold` takes the pawn's
        // physics away (PHYS_None: it stays where it was put), `drop` gives it the fall back (PHYS_Falling: it lands on the floor).
        ue3::Function* const set = pawn != nullptr ? r.FindFunction(r.ClassOf(pawn), "SetPhysics") : nullptr;
        if (set == nullptr) {
            return "mevr stream hold|drop: no player pawn or no Actor.SetPhysics";
        }
        ue3::Params parms(r, set);
        parms.Set("NewPhysics", static_cast<std::uint8_t>(sub == "hold" ? 0 : 2));
        bool const called = ue3::runtime::Call(pawn, set, parms);
        write_journal::Wrote("ConsoleRequest.SetPhysics", pawn, 0);
        return std::format("mevr stream {}: SetPhysics({}) on the player's pawn called {}", sub, sub == "hold" ? "PHYS_None" : "PHYS_Falling", called);
    }
    return "usage: mevr stream chunks [text] | touch <n of mevr instances> | show <package> [on|off] | hold | drop";
}

// "mevr vslot <n> <hex offset | rva:<hex>>" on the sequels (LE1's line; lane EXIT3, ME2's ModifyPropertyPawn): object n's C++
// vtable and the function at a byte offset in it as exe+RVA, or every slot (under 0x1000) holding that RVA.
bool ReadSlotLe2(void const* object, std::size_t offset, std::uintptr_t& vtable, std::uintptr_t& fn) {
    __try {
        void* const* const table = *static_cast<void* const* const*>(object);
        vtable = reinterpret_cast<std::uintptr_t>(table);
        fn = reinterpret_cast<std::uintptr_t>(table[offset / sizeof(void*)]);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

std::string VslotLe2(std::istringstream& words) {
    std::size_t index = 0;
    std::string what;
    words >> index >> what;
    ue3::Reflection& r = ue3::runtime::Get();
    if (index >= gFoundLe2.size() || !r.IsAlive(gFoundLe2[index]) || what.empty()) {
        return "usage: mevr vslot <n of mevr instances> <hex byte offset | rva:<hex>>";
    }
    bool const find = what.starts_with("rva:");
    std::string_view hex = std::string_view(what).substr(find ? 4 : 0);
    if (hex.starts_with("0x") || hex.starts_with("0X")) hex.remove_prefix(2);
    std::size_t value = 0;
    if (std::from_chars(hex.data(), hex.data() + hex.size(), value, 16).ec != std::errc{}) {
        return "mevr vslot: not a hex number";
    }
    auto const base = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    std::uintptr_t vtable = 0, fn = 0;
    if (!find) {
        if (value % sizeof(void*) != 0 || value >= 0x2000 || !ReadSlotLe2(gFoundLe2[index], value, vtable, fn)) {
            return std::format("mevr vslot: slot +0x{:X} can't be read (a multiple of 8 under 0x2000)", value);
        }
        return std::format("{}: vtable exe+0x{:X}, slot +0x{:X} = exe+0x{:X}", r.FullName(gFoundLe2[index]), vtable - base, value, fn - base);
    }
    std::string slots;
    for (std::size_t offset = 0; offset < 0x1000 && ReadSlotLe2(gFoundLe2[index], offset, vtable, fn); offset += sizeof(void*)) {
        if (fn - base == value) slots += std::format(" +0x{:X}", offset);
    }
    return std::format("{}: vtable exe+0x{:X}; slots holding exe+0x{:X}:{}", r.FullName(gFoundLe2[index]), vtable - base, value,
        slots.empty() ? std::string(" none") : slots);
}

#endif

// "mevr captures" on every game (research/128 step 2): every live scene capture component in the loaded levels (each renders
// the world again into its texture, nested in an eye's render), with its rate, its switches and its owner's distance from the
// player; and the switches that test what a capture costs the frame: `on|off <n|all>` (SetEnabled), `rate <n|all> <fps>`
// (SetFrameRate), `maxdist <n|all> <uu>` and `skip <n|all> owner|users 0|1` (the engine's own rules: no update past that
// distance from the view, or while the owner or the texture's users were not rendered), each written then re-attached by
// SetFrameRate at the capture's own rate. One call each, on the game thread: a re-attach makes a new probe that renders at
// once (research/47 "Why FrameRate didn't throttle"), so never per tick.
ue3::ClassRef gCapClass{"Engine.SceneCaptureComponent", ue3::kEveryGame};
ue3::FieldRef gCapEnabled{"Engine.SceneCaptureComponent", "bEnabled", ue3::kEveryGame};
ue3::FieldRef gCapRate{"Engine.SceneCaptureComponent", "FrameRate", ue3::kEveryGame};
ue3::FieldRef gCapMaxDist{"Engine.SceneCaptureComponent", "MaxUpdateDist", ue3::kEveryGame};
ue3::FieldRef gCapSkipOwner{"Engine.SceneCaptureComponent", "bSkipUpdateIfOwnerOccluded", ue3::kEveryGame};
ue3::FieldRef gCapSkipUsers{"Engine.SceneCaptureComponent", "bSkipUpdateIfTextureUsersOccluded", ue3::kEveryGame};
ue3::FieldRef gCapOwner{"Engine.ActorComponent", "Owner", ue3::kEveryGame};
ue3::FunctionRef gCapSetEnabled{"Engine.SceneCaptureComponent.SetEnabled", ue3::kEveryGame};
ue3::FunctionRef gCapSetFrameRate{"Engine.SceneCaptureComponent.SetFrameRate", ue3::kEveryGame};

std::vector<ue3::Object*> LiveCaptures() {
    ue3::Reflection& r = ue3::runtime::Get();
    constexpr std::uint64_t kTemplateFlags = 0x200 | 0x400;  // ClassDefaultObject | ArchetypeObject
    std::vector<ue3::Object*> found;
    for (std::int32_t i = 0, n = r.ObjectCount(); i < n; ++i) {
        ue3::Object* const o = r.ObjectAt(i);
        // A class default actor's own subobject (Engine.Default__SceneCaptureReflectActor.SceneCaptureReflectComponent0) is
        // a template too, without the flags: its path says so.
        if (o == nullptr || !r.IsAlive(o) || !ue3::IsA(o, gCapClass) || (r.FlagsOf(o) & kTemplateFlags) != 0 ||
            r.PathName(o).find("Default__") != std::string::npos) {
            continue;
        }
        found.push_back(o);
    }
    return found;
}

bool CaptureSetRate(ue3::Object* capture, float rate) {
    ue3::Function* const fn = gCapSetFrameRate.Get();
    if (fn == nullptr) {
        return false;
    }
    ue3::Params p(ue3::runtime::Get(), fn);
    return p.Set("NewFrameRate", rate) && ue3::runtime::Call(capture, fn, p);
}

std::string Captures(ue3::Object* pc, std::istringstream& words) {
    std::string sub, which, arg1, arg2;
    words >> sub >> which >> arg1 >> arg2;
    ue3::Reflection& r = ue3::runtime::Get();
    std::vector<ue3::Object*> const all = LiveCaptures();
    auto number = [](std::string const& text) {
        char* end = nullptr;
        float const value = std::strtof(text.c_str(), &end);
        return !text.empty() && end != nullptr && *end == '\0' ? value : -1.0f;
    };
    ue3::Object* const pawn = pc != nullptr ? player::Pawn(pc) : nullptr;
    std::optional<ue3::Vector> const here = pawn != nullptr ? player::Location(pawn) : std::nullopt;
    if (sub == "hold") {
        return capture_hold::Status();  // game/CaptureHold: [Performance] captureHoldM and each reflection capture's state
    }
    if (sub.empty() || sub == "list") {
        std::string out = std::format("{} scene captures", all.size());
        for (std::size_t i = 0; i < all.size(); ++i) {
            ue3::Object* const c = all[i];
            ue3::Object* const owner = gCapOwner.Read<ue3::Object*>(c).value_or(nullptr);
            std::optional<ue3::Vector> const at = owner != nullptr ? player::Location(owner) : std::nullopt;
            std::string distance = "?";
            if (at && here) {
                float const dx = at->x - here->x, dy = at->y - here->y, dz = at->z - here->z;
                distance = std::format("{:.0f} m", std::sqrt(dx * dx + dy * dy + dz * dz) / 100.0f);
            }
            if (at) {
                distance += std::format(" (at {:.0f} {:.0f} {:.0f})", at->x, at->y, at->z);  // a run stands the player there
            }
            out += std::format("\n  {} {}: enabled {}, rate {:.1f}, maxdist {:.0f}, skip owner {} users {}, owner {} away",
                i, r.FullName(c), gCapEnabled.ReadBool(c).value_or(false) ? 1 : 0, gCapRate.Read<float>(c).value_or(-1.0f),
                gCapMaxDist.Read<float>(c).value_or(-1.0f), gCapSkipOwner.ReadBool(c).value_or(false) ? 1 : 0,
                gCapSkipUsers.ReadBool(c).value_or(false) ? 1 : 0, distance);
        }
        return out;
    }
    std::vector<ue3::Object*> chosen;
    if (which == "all") {
        chosen = all;
    } else {
        char* end = nullptr;
        unsigned long const index = std::strtoul(which.c_str(), &end, 10);
        if (which.empty() || end == nullptr || *end != '\0' || index >= all.size()) {
            return std::format("mevr captures {}: no capture '{}' ({} live; `mevr captures` lists them)", sub, which, all.size());
        }
        chosen.push_back(all[index]);
    }
    int done = 0;
    for (ue3::Object* const c : chosen) {
        bool ok = false;
        if (sub == "on" || sub == "off") {
            ue3::Function* const fn = gCapSetEnabled.Get();
            if (fn != nullptr) {
                ue3::Params p(r, fn);
                ok = p.SetBool("bEnable", sub == "on") && ue3::runtime::Call(c, fn, p);
            }
        } else if (sub == "rate") {
            float const rate = number(arg1);
            ok = rate >= 0.0f && CaptureSetRate(c, rate);
        } else if (sub == "maxdist") {
            float const distance = number(arg1);
            float* const field = gCapMaxDist.In<float>(c);
            if (field != nullptr && distance >= 0.0f) {
                *field = distance;
                write_journal::Wrote("ConsoleRequest.captureMaxDist", field, sizeof(float));
                ok = CaptureSetRate(c, gCapRate.Read<float>(c).value_or(0.0f));
            }
        } else if (sub == "skip") {
            ue3::FieldRef* const field = arg1 == "owner" ? &gCapSkipOwner : arg1 == "users" ? &gCapSkipUsers : nullptr;
            if (field != nullptr && (arg2 == "0" || arg2 == "1") && field->WriteBool(c, arg2 == "1")) {
                write_journal::Wrote("ConsoleRequest.captureSkip", c, 0);
                ok = CaptureSetRate(c, gCapRate.Read<float>(c).value_or(0.0f));
            }
        } else {
            return "mevr captures [list | on|off <n|all> | rate <n|all> <fps> | maxdist <n|all> <uu> | skip <n|all> owner|users 0|1]";
        }
        done += ok ? 1 : 0;
    }
    return std::format("mevr captures {} {}: {} of {} done", sub, which, done, chosen.size());
}

#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)

// The sequels' saves by script (M1.6 of docs/le2-continuation-plan.md; research/le2-engine-access-discovery.md "A save loaded
// by script"): SFXEngine.QueueSaveGameCommand(SaveGame_Load = 1, the save's descriptor, no callback), the call the Load
// screen's Callback_ConfirmLoadGame and the console's QuickLoad (BioPlayerController.ResumeGame, SFXEngine.ResumeGame)
// make. It reads a save; it never writes one. Game thread (the console request's tick).
ue3::FunctionRef gQueueSaveCommand{"SFXGame.SFXEngine.QueueSaveGameCommand", ue3::kEveryGame};
ue3::FieldRef gQueueDescriptor{gQueueSaveCommand, "SaveDescriptor"};
ue3::FieldRef gQueueCareer{gQueueDescriptor, "Career"};
ue3::FieldRef gQueueSaveName{gQueueDescriptor, "SaveName"};
ue3::FieldRef gQueueIndex{gQueueDescriptor, "Index"};
ue3::FieldRef gQueueType{gQueueDescriptor, "Type"};
ue3::FunctionRef gCurrentSave{"SFXGame.SFXEngine.GetCurrentSaveDescriptor", ue3::kEveryGame};
ue3::FieldRef gCurrentReturn{gCurrentSave, "ReturnValue"};
ue3::FieldRef gCurrentCareer{gCurrentReturn, "Career"};
ue3::FieldRef gCurrentSaveName{gCurrentReturn, "SaveName"};
ue3::FieldRef gCurrentIndex{gCurrentReturn, "Index"};
ue3::FieldRef gCurrentType{gCurrentReturn, "Type"};
constexpr std::uint8_t kSaveGameLoad = 1;  // SFXEngine.ESFXSaveGameAction.SaveGame_Load

std::string Describe(ue3::FString const* career, ue3::FString const* name, std::int32_t const* index, std::uint8_t const* type) {
    if (career == nullptr || name == nullptr || index == nullptr || type == nullptr) {
        return "(the descriptor's members aren't as expected: see the 'reflect:' lines)";
    }
    return std::format("career '{}' save '{}' index {} type {}", ue3::memory::Narrow(*career), ue3::memory::Narrow(*name), *index,
        static_cast<int>(*type));
}

// "mevr savedesc": the save the game would resume (GetCurrentSaveDescriptor: the console's QuickLoad loads it).
std::string CurrentSave(ue3::Object* engine) {
    ue3::Function* const function = gCurrentSave.Get();
    if (engine == nullptr || function == nullptr || !ue3::memory::Ready()) {
        return "mevr savedesc: SFXEngine.GetCurrentSaveDescriptor isn't there (see the 'reflect:' lines)";
    }
    ue3::Params parms(ue3::runtime::Get(), function);
    if (!ue3::runtime::Call(engine, function, parms)) {
        return "mevr savedesc: native descriptor call failed";
    }
    void* const descriptor = gCurrentReturn.Address(parms.Data());
    ue3::FString* const career = gCurrentCareer.In<ue3::FString>(descriptor);
    ue3::FString* const name = gCurrentSaveName.In<ue3::FString>(descriptor);
    std::string const text = Describe(career, name, gCurrentIndex.In<std::int32_t>(descriptor), gCurrentType.In<std::uint8_t>(descriptor));
    if (career != nullptr) {
        ue3::memory::FreeString(*career);  // the engine's copies: the block is ours
    }
    if (name != nullptr) {
        ue3::memory::FreeString(*name);
    }
    return "mevr savedesc: " + text;
}

// "mevr load <career> <save name> <index> <type>": the Load screen's own load of that save (types: 0 manual, 1 quick,
// 2 auto, 3 chapter; a manual save's index is its number, the others' -1).
std::string LoadSave(ue3::Object* engine, std::istringstream& words) {
    std::string career;
    std::string name;
    int index = 0;
    int type = 0;
    if (!(words >> career >> name >> index >> type)) {
        return "mevr load <career> <save name> <index> <type 0 manual | 1 quick | 2 auto | 3 chapter>";
    }
    bool supported = type >= 0 && type <= 3;
#if defined(MEVR_GAME_LE3)
    // Installed SFXEngine.ESFXSaveGameType: Legend is 5, not Export (4).
    // Preserve the special descriptor; never relabel it as an ordinary quicksave.
    supported = supported || (type == 5 && name == "LegendSave" && index == -1);
#endif
    if (!supported) {
        return "mevr load: unsupported descriptor; types 0..3, or LE3 LegendSave -1 5; exports/NG+ refused";
    }
    ue3::Function* const function = gQueueSaveCommand.Get();
    if (engine == nullptr || function == nullptr || !ue3::memory::Ready()) {
        return "mevr load: SFXEngine.QueueSaveGameCommand isn't there (see the 'reflect:' lines)";
    }
    ue3::Params parms(ue3::runtime::Get(), function);
    void* const descriptor = gQueueDescriptor.Address(parms.Data());
    ue3::FString* const careerField = gQueueCareer.In<ue3::FString>(descriptor);
    ue3::FString* const nameField = gQueueSaveName.In<ue3::FString>(descriptor);
    std::int32_t* const indexField = gQueueIndex.In<std::int32_t>(descriptor);
    std::uint8_t* const typeField = gQueueType.In<std::uint8_t>(descriptor);
    ue3::memory::OwnedString careerText(ue3::memory::Widen(career));
    ue3::memory::OwnedString nameText(ue3::memory::Widen(name));
    if (careerField == nullptr || nameField == nullptr || indexField == nullptr || typeField == nullptr || !careerText.Valid() ||
        !nameText.Valid() || !parms.Set("Action", kSaveGameLoad)) {
        return "mevr load: QueueSaveGameCommand's parameters aren't (Action, SaveDescriptor{Career, SaveName, Index, Type}, Callback)";
    }
    // The strings stay ours (the block is shallow; the queued command copies the descriptor): freed when this returns.
    *careerField = careerText.Get();
    *nameField = nameText.Get();
    *indexField = index;
    *typeField = static_cast<std::uint8_t>(type);
    if (!ue3::runtime::Call(engine, function, parms)) {  // the callback stays None
        return "mevr load: native queue call failed";
    }
    return "mevr load: queued " + Describe(careerField, nameField, indexField, typeField);
}

#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
// "mevr save <index>" (lane BETA9, research/le2-tutorial-gates.md "Lane BETA9"; ME3 since lane STEREO2, 2026-11-29: the
// runner's Citadel gameplay fixture): a fixture the game writes itself, at a place
// a script reached (the plot, the squad and the streaming exactly as play left them): BioPlayerController.SaveGame(SaveIndex),
// the manual save the Save screen ends in (SaveGameEx with the descriptor's Index), after the controller's own
// CanSave(Reason) (combat, a vehicle, a script's no-save and the game mode refuse). Only Save_0990..Save_0999 of the current
// career, and never over a file that is there: never a player's save (tools/le2-halcyon-run/restore.ps1 moves the run's saves
// aside). A development aid like every console request. Game thread (the console request's tick).
ue3::FunctionRef gCanSave{"SFXGame.BioPlayerController.CanSave", ue3::kEveryGame};
ue3::FieldRef gCanSaveReason{gCanSave, "Reason"};
ue3::FunctionRef gSaveGameIndex{"SFXGame.BioPlayerController.SaveGame", ue3::kEveryGame};
constexpr int kFirstRunnerSave = 990;
constexpr int kLastRunnerSave = 999;

std::optional<std::filesystem::path> CareerSaveFile(std::string const& career, int index) {
    PWSTR documents = nullptr;
    HRESULT const found = SHGetKnownFolderPath(FOLDERID_Documents, 0, nullptr, &documents);
    std::optional<std::filesystem::path> result;
    if (SUCCEEDED(found) && documents != nullptr && !career.empty()) {
#if defined(MEVR_GAME_LE3)
        wchar_t const* const gameFolder = L"ME3";
#else
        wchar_t const* const gameFolder = L"ME2";
#endif
        result = std::filesystem::path(documents) / L"BioWare" / L"Mass Effect Legendary Edition" / L"Save" / gameFolder /
                 ue3::memory::Widen(career) / std::format(L"Save_{:04}.pcsav", index);
    }
    CoTaskMemFree(documents);
    return result;
}

std::string WriteSave(ue3::Object* pc, ue3::Object* engine, std::istringstream& words) {
    int index = 0;
    if (!(words >> index) || index < kFirstRunnerSave || index > kLastRunnerSave) {
        return std::format("mevr save <index {}..{}>: a manual save of the current career, never over a file that is there",
            kFirstRunnerSave, kLastRunnerSave);
    }
    ue3::Function* const current = gCurrentSave.Get();
    ue3::Function* const canSave = gCanSave.Get();
    ue3::Function* const save = gSaveGameIndex.Get();
    if (pc == nullptr || engine == nullptr || current == nullptr || canSave == nullptr || save == nullptr ||
        !ue3::memory::Ready()) {
        return "mevr save: GetCurrentSaveDescriptor, BioPlayerController.CanSave or SaveGame isn't there (see the 'reflect:' lines)";
    }
    std::string career;
    {
        ue3::Params parms(ue3::runtime::Get(), current);
        if (!ue3::runtime::Call(engine, current, parms)) {
            return "mevr save: the current save's descriptor call failed";
        }
        void* const descriptor = gCurrentReturn.Address(parms.Data());
        if (ue3::FString* const name = gCurrentCareer.In<ue3::FString>(descriptor)) {
            career = ue3::memory::Narrow(*name);
            ue3::memory::FreeString(*name);
        }
        if (ue3::FString* const name = gCurrentSaveName.In<ue3::FString>(descriptor)) {
            ue3::memory::FreeString(*name);
        }
    }
    std::optional<std::filesystem::path> const file = CareerSaveFile(career, index);
    if (!file) {
        return "mevr save: no career folder (the current save names no career)";
    }
    std::error_code error;
    if (std::filesystem::exists(*file, error) || error) {
        return "mevr save: refused, " + ini::Utf8(*file) + " is there (or can't be checked): never over a save";
    }
    {
        ue3::Params parms(ue3::runtime::Get(), canSave);
        bool const called = ue3::runtime::Call(pc, canSave, parms);
        ue3::FString* const reason = gCanSaveReason.In<ue3::FString>(parms.Data());
        std::string const why = reason != nullptr ? ue3::memory::Narrow(*reason) : std::string();
        if (reason != nullptr) {
            ue3::memory::FreeString(*reason);
        }
        std::optional<bool> const yes = parms.ReturnBool();
        if (!called || !yes) {
            return "mevr save: BioPlayerController.CanSave's call failed";
        }
        if (!*yes) {
            return "mevr save: the game says it can't save now: " + (why.empty() ? std::string("(no reason)") : why);
        }
    }
    ue3::Params parms(ue3::runtime::Get(), save);
    if (!parms.Set("SaveIndex", static_cast<std::int32_t>(index)) || !ue3::runtime::Call(pc, save, parms)) {
        return "mevr save: BioPlayerController.SaveGame's call failed";
    }
    return std::format("mevr save: queued the game's manual save {} of career '{}' ({})", index, career, ini::Utf8(*file));
}
#endif
#if defined(MEVR_GAME_LE2)

// "mevr plot int|bool <index>" (lane BETA9): one plot value as the game reads it (BioWorldInfo.GetGlobalVariables, then the
// table's GetInt or GetBool): a script's check of a level's state (Lazarus's ProCer_LevelState is int 477, the in-squad bools
// 21, 22, 1665). Only a development DLL also accepts an explicit compare-and-set.
ue3::FunctionRef gGlobalVariables{"SFXGame.BioWorldInfo.GetGlobalVariables", ue3::kEveryGame};
ue3::FunctionRef gPlotInt{"SFXGame.BioGlobalVariableTable.GetInt", ue3::kEveryGame};
ue3::FunctionRef gPlotBool{"SFXGame.BioGlobalVariableTable.GetBool", ue3::kEveryGame};
ue3::FieldRef gActorWorldInfo{"Engine.Actor", "WorldInfo", ue3::kEveryGame};

// "mevr god on|off" (lane BETA9): the shipped game has no cheat manager, so the console's `god` does nothing on ME2 (a hitbox
// A/B's Shepard died under drone fire with it "on"); this sets the engine's own Controller.bGodMode on the player's controller,
// which UE3's damage path asks (journalled by FieldRef). A development aid for fights in scripted runs.
ue3::FieldRef gGodMode{"Engine.Controller", "bGodMode", ue3::kEveryGame};

std::string GodMode(ue3::Object* pc, std::istringstream& words) {
    std::string on;
    words >> on;
    if (pc == nullptr || gGodMode.Get() == nullptr) {
        return "mevr god: Engine.Controller.bGodMode isn't there (see the 'reflect:' lines)";
    }
    if (on == "on" || on == "off") {
        if (!gGodMode.WriteBool(pc, on == "on")) {
            return "mevr god: the write was refused";
        }
    } else if (!on.empty()) {
        return "mevr god [on|off]";
    }
    return std::format("mevr god: Controller.bGodMode = {}", gGodMode.ReadBool(pc).value_or(false) ? "true" : "false");
}

#if defined(MEVR_MOD_DLL)
std::string EditPlotInt(ue3::Object* variables, std::istringstream& words) {
    static ue3::FunctionRef setter{"SFXGame.BioGlobalVariableTable.SetInt", ue3::kEveryGame};
    static ue3::FieldRef ints{"SFXGame.BioGlobalVariableTable", "IntVariables", ue3::kEveryGame};
    auto const edit = plot_edit::Parse(words);
    if (!edit) return "mevr plot set-int <index> <expected> <new>";
    auto const entries = ints.ElementsOf(variables, 65536);
    if (!entries || entries->stride != 4)
        return "mevr plot: no such loaded int slot";
    auto* const set = setter.Get();
    auto* const get = gPlotInt.Get();
    if (!set || !get) return "mevr plot: SetInt/GetInt unavailable";
    auto const read = [&]() -> std::optional<std::int32_t> {
        ue3::Params p(ue3::runtime::Get(), get);
        if (!p.Valid() || !p.Set("nIndex", edit->index) || !ue3::runtime::Call(variables, get, p)) return {};
        return p.Return<std::int32_t>();
    };
    return plot_edit::Apply(*edit, entries->count, read, [&]() {
        ue3::Params p(ue3::runtime::Get(), set);
        if (!p.Valid() || !p.Set("nIndex", edit->index) || !p.Set("nValue", edit->desired)) return false;
        bool const called = ue3::runtime::Call(variables, set, p);
        write_journal::Wrote("ConsoleRequest.plotSetInt", variables, 0);
        return called;
    });
}
#endif

std::string PlotCommand(ue3::Object* pc, std::istringstream& words) {
    std::string kind;
    int index = -1;
    words >> kind;
#if defined(MEVR_MOD_DLL)
    bool const editing = kind == "set-int";
#else
    constexpr bool editing = false;
#endif
    if (!editing && (!(words >> index) || index < 0 || (kind != "int" && kind != "bool"))) {
        return "mevr plot int|bool <index>";
    }
    ue3::Function* const table = gGlobalVariables.Get();
    ue3::Function* const get = kind == "bool" ? gPlotBool.Get() : gPlotInt.Get();
    ue3::Object* const world = pc != nullptr ? gActorWorldInfo.Read<ue3::Object*>(pc).value_or(nullptr) : nullptr;
    if (table == nullptr || get == nullptr || world == nullptr) {
        return "mevr plot: BioWorldInfo.GetGlobalVariables or the table's GetInt/GetBool isn't there (see the 'reflect:' lines)";
    }
    ue3::Params tableParms(ue3::runtime::Get(), table);
    ue3::Object* const variables =
        ue3::runtime::Call(world, table, tableParms) ? tableParms.Return<ue3::Object*>().value_or(nullptr) : nullptr;
    if (variables == nullptr) {
        return "mevr plot: no plot table";
    }
#if defined(MEVR_MOD_DLL)
    if (editing) return EditPlotInt(variables, words);
#endif
    ue3::Params parms(ue3::runtime::Get(), get);
    if (!parms.Set("nIndex", static_cast<std::int32_t>(index)) || !ue3::runtime::Call(variables, get, parms)) {
        return "mevr plot: the table's call failed";
    }
    if (kind == "int") {
        std::optional<std::int32_t> const value = parms.Return<std::int32_t>();
        return value ? std::format("mevr plot: int {} = {}", index, *value) : std::string("mevr plot: no int returned");
    }
    std::optional<bool> const value = parms.ReturnBool();
    return value ? std::format("mevr plot: bool {} = {}", index, *value ? "true" : "false") : std::string("mevr plot: no bool returned");
}
#endif

// "mevr state": where the player is, for scripts waiting on a load (tools/le2-halcyon-run/load.ps1).
std::string State(ue3::Object* pc) {
    ue3::Object* const pawn = player::Pawn(pc);
    std::optional<ue3::Vector> const at = pawn != nullptr ? player::Location(pawn) : std::nullopt;
    std::optional<std::uint8_t> const mode = player::GameMode(pc);
    void const* const world = engine::World();
    std::string text = std::format("mevr state: world {}; pawn {}{}; game mode {}",
        world != nullptr ? ue3::runtime::FullName(static_cast<ue3::Object const*>(world)) : std::string("None"),
        ue3::runtime::FullName(pawn), at ? std::format(" at ({:.0f}, {:.0f}, {:.0f})", at->x, at->y, at->z) : std::string(),
        mode ? std::to_string(*mode) : std::string("none"));
#if defined(MEVR_GAME_LE3)
    text += std::format("; worldId 0x{:X}; pawnId 0x{:X}", reinterpret_cast<std::uintptr_t>(world), reinterpret_cast<std::uintptr_t>(pawn));
#endif
    return text;
}

// "mevr give <Package.Class>": an inventory item of a loaded class into the player's pawn (Engine.Pawn.CreateInventory, the
// pawn's own event; the game's GiveWeapon cheat does nothing in the shipped game): a test fixture's weapon, e.g. ME3's
// combat fixture's sniper rifle for the scope capture (`mevr give SFXGameContent.SFXWeapon_SniperRifle_Mantis`, then
// `mevr weapon sniper`). Rows: engine/ReflectCheck's CheckSequelWalk (Engine.Pawn.CreateInventory).
ue3::FunctionRef gCreateInventory{"Engine.Pawn.CreateInventory", ue3::kEveryGame};
// ME3 loads each weapon's package (SFXWeapon_X.pcc, class SFXGameContent.X) for the loadout only, and Core.Object.DynamicLoadObject
// by either path did not load the Mantis in the combat fixture (lane AU3, 2026-11-18): a class not in memory is loaded there by
// the game's own seek-free loader, SFXEngine.GetSeekFreeObject (its cheat manager's FindWeaponClass; heavy loot's check,
// 2026-12-03). The other games: only a class already loaded.
#if defined(MEVR_GAME_LE3)
ue3::FunctionRef gGetSeekFreeObject{"SFXGame.SFXEngine.GetSeekFreeObject", ue3::kEveryGame};
ue3::ClassRef gClassClass{"Core.Class", ue3::kEveryGame};
#endif
std::string Give(ue3::Object* pc, std::istringstream& words) {
    std::string path;
    words >> path;
    ue3::Reflection& r = ue3::runtime::Get();
    ue3::Class* cls = path.empty() ? nullptr : r.FindClass(path.c_str());
#if defined(MEVR_GAME_LE3)
    if (cls == nullptr && !path.empty() && gGetSeekFreeObject.Get() != nullptr && gClassClass.Get() != nullptr) {
        if (ue3::Object* const engine = ue3::runtime::GameEngine()) {
            ue3::Params load(r, gGetSeekFreeObject.Get());
            ue3::memory::OwnedString const text(ue3::memory::Widen(path));
            load.Set("ObjectName", text.Get());
            load.Set("ObjectClass", reinterpret_cast<ue3::Object*>(gClassClass.Get()));
            ue3::runtime::Call(engine, gGetSeekFreeObject.Get(), load);
            r.ForgetClassIndex();  // the new package's classes
            cls = reinterpret_cast<ue3::Class*>(load.Return<ue3::Object*>().value_or(nullptr));
            log::Info("mevr give: SFXEngine.GetSeekFreeObject({}) -> {}", path, ue3::runtime::FullName(reinterpret_cast<ue3::Object*>(cls)));
        }
    }
#endif
    ue3::Object* const pawn = player::Pawn(pc);
    ue3::Function* const fn = gCreateInventory.Get();
    if (cls == nullptr || pawn == nullptr || fn == nullptr) {
        return std::format("mevr give: {}", path.empty() ? "usage: mevr give <Package.Class>"
                                            : cls == nullptr ? "no loaded class " + path
                                            : pawn == nullptr ? std::string("no player pawn")
                                                              : std::string("Engine.Pawn.CreateInventory not found"));
    }
    ue3::Params parms(r, fn);
    parms.Set("NewInvClass", cls);
    parms.SetBool("bDoNotActivate", true);
    bool const called = ue3::runtime::Call(pawn, fn, parms);
    write_journal::Wrote("ConsoleRequest.Give", pawn, 0);
    return std::format("mevr give: CreateInventory({}) called {}: {}", path, called,
        ue3::runtime::FullName(parms.Return<ue3::Object*>().value_or(nullptr)));
}

#if defined(MEVR_GAME_LE3)
// L3-1 scalar cross-check on the actual loaded weapon. No pose/weapon modules or writes.
std::string WeaponProbeLe3(ue3::Object* pc) {
    return "mevr weaponprobe: " + json::Write(le3_weapon_ammo::Observe(pc), 0);
}

// "mevr loco [set <field> <value>]" on ME3: the player's start and stop steps (the audits' MOV-14, MOV-16). ME3's player pawn
// has no SFXModule_Locomotion (its Modules list none; only the archetypes carry one): the steps are BioPawn's own, the root
// motion of its start and stop animations (m_bEnableStartRootMotion, m_bEnableStopRootMotion), bCanPlayMoveStopAnims and the
// state bytes. Read; `set` writes one of them on the player's pawn for a test (a measurement of what the lever would change,
// lane AU5; nothing ships it: the owner decides). Rows: engine/ReflectCheck's LE3 CheckSequelWalk.
constexpr char const* kPawnStepBools[] = {"m_bEnableStartRootMotion", "m_bEnableStopRootMotion", "bCanPlayMoveStopAnims"};
ue3::FieldRef gPawnStepBools[] = {{"SFXGame.BioPawn", kPawnStepBools[0], ue3::kEveryGame},
    {"SFXGame.BioPawn", kPawnStepBools[1], ue3::kEveryGame}, {"SFXGame.BioPawn", kPawnStepBools[2], ue3::kEveryGame}};
constexpr char const* kPawnStepFloats[] = {"m_fAnimStartTime", "m_fMoveStartElapsedTime", "m_fMoveStopElapsedTime",
    "m_fAnimMoveSpeedSnapshot", "m_fAnimMoveStartSpeedSnapshot", "m_fWalkStopDistance", "m_fRunStopDistance", "m_fDesiredMaxSpeed",
    "fMoveMag"};
ue3::FieldRef gPawnStepFloats[] = {{"SFXGame.BioPawn", kPawnStepFloats[0], ue3::kEveryGame},
    {"SFXGame.BioPawn", kPawnStepFloats[1], ue3::kEveryGame}, {"SFXGame.BioPawn", kPawnStepFloats[2], ue3::kEveryGame},
    {"SFXGame.BioPawn", kPawnStepFloats[3], ue3::kEveryGame}, {"SFXGame.BioPawn", kPawnStepFloats[4], ue3::kEveryGame},
    {"SFXGame.BioPawn", kPawnStepFloats[5], ue3::kEveryGame}, {"SFXGame.BioPawn", kPawnStepFloats[6], ue3::kEveryGame},
    {"SFXGame.BioPawn", kPawnStepFloats[7], ue3::kEveryGame}, {"SFXGame.BioPawn", kPawnStepFloats[8], ue3::kEveryGame}};
constexpr char const* kPawnStepStates[] = {"m_eAnimStartState", "m_eAnimStopState", "m_eAnimSkidState"};
ue3::FieldRef gPawnStepStates[] = {{"SFXGame.BioPawn", kPawnStepStates[0], ue3::kEveryGame},
    {"SFXGame.BioPawn", kPawnStepStates[1], ue3::kEveryGame}, {"SFXGame.BioPawn", kPawnStepStates[2], ue3::kEveryGame}};

std::string LocomotionLe3(ue3::Object* pc, std::istringstream& words) {
    ue3::Reflection& r = ue3::runtime::Get();
    ue3::Object* const pawn = player::Pawn(pc);
    if (pawn == nullptr) {
        return "mevr loco: no player pawn";
    }
    std::string sub, field;
    double value = 0.0;
    words >> sub >> field >> value;
    if (sub == "start") {  // ME3's start step's levers (game/CombatStance, research/38 "ME3's exploring start")
        return combat_stance::StartLevers(field);
    }
    std::string out;
    if (sub == "set") {
        bool found = false;
        for (std::size_t i = 0; i < std::size(kPawnStepBools) && !found; ++i) {
            if (field == kPawnStepBools[i] && gPawnStepBools[i].WriteBool(pawn, value != 0.0)) {
                write_journal::Wrote("ConsoleRequest.PawnSteps", pawn, 4);
                found = true;
            }
        }
        for (std::size_t i = 0; i < std::size(kPawnStepFloats) && !found; ++i) {
            if (float* const p = field == kPawnStepFloats[i] ? gPawnStepFloats[i].In<float>(pawn) : nullptr) {
                *p = static_cast<float>(value);
                write_journal::Wrote("ConsoleRequest.PawnSteps", p, sizeof(float));
                found = true;
            }
        }
        if (!found) {
            return "mevr loco set: no such field " + field;
        }
        out = std::format("set {} = {:.3f}; ", field, value);
    }
    out += r.FullName(pawn) + ":";
    for (std::size_t i = 0; i < std::size(kPawnStepBools); ++i) {
        auto const v = gPawnStepBools[i].ReadBool(pawn);
        out += std::format(" {} {}", kPawnStepBools[i], v ? (*v ? "1" : "0") : "?");
    }
    for (std::size_t i = 0; i < std::size(kPawnStepStates); ++i) {
        auto const v = gPawnStepStates[i].Read<std::uint8_t>(pawn);
        out += std::format(" {} {}", kPawnStepStates[i], v ? std::to_string(*v) : std::string("?"));
    }
    for (std::size_t i = 0; i < std::size(kPawnStepFloats); ++i) {
        auto const v = gPawnStepFloats[i].Read<float>(pawn);
        out += std::format(" {} {}", kPawnStepFloats[i], v ? std::format("{:.3f}", *v) : std::string("?"));
    }
    return "mevr loco: " + out;
}

// "mevr loadout <type 0..5> [steps] [all]" on ME3: the open Weapon Loadout screen picks a category's next weapon with its own
// script, what its Flash asks for (SFXGUI_WeaponSelection.SwitchToWeaponSelection(type), SelectNextWeapon() `steps` times,
// SwitchToWeaponLoadout()), so a test fixture carries a gun the map's loadout doesn't: ME3's combat fixture's sniper rifle
// (type 2, ELoadoutWeapons' SniperRifles) for the scope capture (lane AU5). The screen's B (`mevr omni close`) then applies it
// through the screen's own Exit (ApplyWeaponLoadout). `all`: the screen's ShowAllWeapons, every weapon of the type and not only
// the career's. Rows: engine/ReflectCheck's LE3 CheckSequelWalk.
ue3::ClassRef gWeaponSelection{"SFXGame.SFXGUI_WeaponSelection", ue3::kEveryGame};
ue3::FunctionRef gToWeaponSelection{"SFXGame.SFXGUI_WeaponSelection.SwitchToWeaponSelection", ue3::kEveryGame};
ue3::FunctionRef gNextWeapon{"SFXGame.SFXGUI_WeaponSelection.SelectNextWeapon", ue3::kEveryGame};
ue3::FunctionRef gToWeaponLoadout{"SFXGame.SFXGUI_WeaponSelection.SwitchToWeaponLoadout", ue3::kEveryGame};
ue3::FieldRef gShowAllWeapons{"SFXGame.SFXGUI_WeaponSelection", "ShowAllWeapons", ue3::kEveryGame};
ue3::FieldRef gLoadoutWeapons{"SFXGame.SFXGUI_WeaponSelection", "CurrentLoadoutWeapons", ue3::kEveryGame};
ue3::FieldRef gInventoryWeapons{"SFXGame.SFXGUI_WeaponSelection", "CurrentInventoryWeapons", ue3::kEveryGame};

std::string LoadoutLe3(std::istringstream& words) {
    int type = -1, steps = 1;
    bool all = false;
    if (!(words >> type) || type < 0 || type > 5) {
        return "usage: mevr loadout <type 0..5> [steps] [all] (0 assault rifles, 1 shotguns, 2 sniper rifles, 3 SMGs, 4 pistols)";
    }
    for (std::string word; words >> word;) {
        if (word == "all") {
            all = true;
        } else if (auto const n = ini::Number(word)) {
            steps = static_cast<int>(*n);
        }
    }
    ue3::Reflection& r = ue3::runtime::Get();
    ue3::Class* const cls = gWeaponSelection.Get();
    ue3::Object* screen = nullptr;
    for (std::int32_t i = 0, n = r.ObjectCount(); cls != nullptr && i < n && screen == nullptr; ++i) {
        ue3::Object* const o = r.ObjectAt(i);
        if (o != nullptr && r.IsAlive(o) && r.IsA(o, cls) && r.FullName(o).find("Default__") == std::string::npos) {
            screen = o;
        }
    }
    ue3::Function* const toSelection = gToWeaponSelection.Get();
    ue3::Function* const next = gNextWeapon.Get();
    ue3::Function* const toLoadout = gToWeaponLoadout.Get();
    if (screen == nullptr || toSelection == nullptr || next == nullptr || toLoadout == nullptr) {
        return screen == nullptr ? "mevr loadout: no Weapon Loadout screen open" : "mevr loadout: the screen's functions weren't found";
    }
    if (all && gShowAllWeapons.WriteBool(screen, true)) {
        write_journal::Wrote("ConsoleRequest.ShowAllWeapons", screen, 4);
    }
    ue3::Params select(r, toSelection);
    select.Set("nWeaponType", static_cast<std::int32_t>(type));
    bool called = ue3::runtime::Call(screen, toSelection, select);
    auto const listed = gInventoryWeapons.ElementsOf(screen);
    for (int i = 0; called && i < steps; ++i) {
        ue3::Params none(r, next);
        called = ue3::runtime::Call(screen, next, none);
    }
    ue3::Params back(r, toLoadout);
    called = called && ue3::runtime::Call(screen, toLoadout, back);
    std::string slots;
    for (std::int32_t i = 0; i < 6; ++i) {
        std::int32_t const* const slot = gLoadoutWeapons.At<std::int32_t>(screen, i);
        slots += std::format("{}{}", i == 0 ? "" : " ", slot != nullptr ? std::to_string(*slot) : std::string("?"));
    }
    return std::format("mevr loadout: {} type {}: {} weapons listed, {} step(s), calls {}; the loadout's weapon indices now [{}] (-1 none); "
                       "`mevr omni close` applies it", r.FullName(screen), type, listed ? listed->count : -1, steps, called ? "made" : "failed", slots);
}

std::optional<std::string> RunOursLe3(ue3::Object* pc, std::string const& line) {
    std::istringstream words(line);
    std::string head, verb;
    words >> head >> verb;
    if (head != "mevr" || !ue3::runtime::Up()) return std::nullopt;
    if (verb == "calltrace") {
        return CallTraceCommand(words);
    }
    if (verb == "thespian") {
        std::string rest;
        std::getline(words, rest);
        return thespian::Command(rest);
    }
    if (verb == "contact") {
        std::string rest;
        std::getline(words, rest);
        return hand_contact::Command(rest);  // `mevr contact [on|off|auto|people]` (research/73, hand contact)
    }
    if (verb == "gunhand") {
        std::string rest;
        std::getline(words, rest);
        return gun_hand::Command(rest);  // `mevr gunhand [status|left|right|auto]` (research/89, the gun in either hand)
    }
    if (verb == "anim") {
        std::string rest;
        std::getline(words, rest);
        return anim_driver::Command(rest);  // `mevr anim list|play|at|pause|resume|stop|status` (game/AnimDriver)
    }
    if (verb == "gaze") {
        std::string rest;
        std::getline(words, rest);
        return squad_gaze::Command(rest);  // `mevr gaze [status|on|off|auto]` (game/SquadGaze: the squad's idle looks)
    }
    if (verb == "dance") {
        std::string rest;
        std::getline(words, rest);
        return dance_stage::Command(rest);  // `mevr dance load|list|add|next|stop|status` (game/DanceStage, tools/dance-stage)
    }
    if (verb == "hair") {
        std::string rest;
        std::getline(words, rest);
        return hair::Command(rest);  // `mevr hair [on|off|auto | people | trace <s> | mesh <n> <path> | standins on|off]`
    }
#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
    if (verb == "convo") {
        std::string rest;
        std::getline(words, rest);
        rest.erase(0, rest.find_first_not_of(' '));
        if (rest.rfind("exit", 0) == 0) return conversation_exit::Command(rest.substr(4));  // `mevr convo exit ...` (every game)
        if (rest.rfind("world", 0) == 0) rest = rest.substr(5);
        return sequel_conversation_world::Console(rest);  // `mevr convo [world] [on|off|auto]`: the sequels' module (T49)
    }
    if (verb == "action") {
        std::string rest;
        std::getline(words, rest);
        return scene_action::Console(rest);  // `mevr action ...`: scene actions (research/75-scene-actions.md)
    }
    if (verb == "focus") {
        std::string rest;
        std::getline(words, rest);
        return focus_pause::Command(rest);  // `mevr focus [away <s> | back | pause keep|undo|auto]` (game/FocusPause, research/95)
    }
#endif
    if (verb == "load") return LoadSave(ue3::runtime::GameEngine(), words);
    if (verb == "savedesc") return CurrentSave(ue3::runtime::GameEngine());
    if (verb == "save") return WriteSave(pc, ue3::runtime::GameEngine(), words);  // a fixture the game writes (Save_0990..0999)
    if (verb == "state") return State(pc);
    if (verb == "instances") return InstancesLe2(words);  // a scene's Kismet start (ME2's lines; the conversations' fixtures, lane FPC3)
    if (verb == "activate") return ActivateLe2(words);
    if (verb == "stream") return StreamSequel(pc, words);  // the streaming levels and a volume's own Touch (lane BETA5)
    if (verb == "captures") return Captures(pc, words);  // the level's scene captures and their switches (research/128)
    if (verb == "lens") {
        std::string sub;
        words >> sub;
        return lens_effects::Console(sub);  // game/LensEffects: depth of field and bloom (off, game, status)
    }
    if (verb == "setloc") return SetLocationLe2(words);
    if (verb == "spawnarch") return SpawnArchetypeLe2(pc, words);  // a fixture's enemy from a pawn archetype (tools/power-arc-cover.ps1)
    if (verb == "vslot") return VslotLe2(words);  // a live object's C++ vtable slot
    if (verb == "sprint") return sprint::StatusJson();  // game/Sprint: one sprint for the trilogy
    if (verb == "weaponprobe") return WeaponProbeLe3(pc);
    if (verb == "galaxy") {
        std::string action, extra;
        words >> action;
        if (action == "state" && !(words >> extra))
            return "mevr galaxy: " + json::Write(le3_galaxy::Observe(pc), 0);
        if (action == "projector" && !(words >> extra))
            return "mevr galaxy projector: " + json::Write(le3_galaxy::ObserveProjector(pc), 0);
        if (action == "ray") {
            std::string rest;
            std::getline(words, rest);
            return le3_galaxy_capture::RayCommand(pc, rest);
        }
        if (action == "retain" || action == "capture") {
            std::string option, trailing;
            words >> option;
            if (!(words >> trailing)) return action == "capture" ? le3_galaxy_capture::Command(pc, option) : le3_galaxy_retention::Command(pc, option);
        }
        return "mevr galaxy: state | projector (read-only) | (retain|capture) on|off|state (bounded CIC diagnostics)";
    }
    if (verb == "melee" || verb == "traversal") {
        std::string rest; std::getline(words, rest);
        return verb == "melee" ? mod::gameplay_actions::MeleeCommand(rest) : mod::gameplay_actions::TraversalCommand(rest);
    }
    if (verb == "powerwheel") { std::string rest; std::getline(words, rest); return power_wheel::Console(rest); }
    // The shouldered gun's zoomed calculations (game/ZoomedShots): `mevr zoomshots [on|off|auto]`.
    if (verb == "zoomshots") { std::string rest; std::getline(words, rest); return zoomed_shots::Console(rest); }
    // Individual power cooldowns (game/SequelCooldowns, research/107): `mevr cooldowns [status|on|off|auto]`.
    if (verb == "cooldowns") { std::string rest; std::getline(words, rest); return sequel_cooldowns::Console(rest); }
    if (verb == "bioticgod") { std::string rest; std::getline(words, rest); return biotic_god::Console(rest); }  // research/120
    // The squad's lines as on ME2 (the same modules: research/le3-squad.md's checks, tools/le2-halcyon-run/place.ps1).
    if (verb == "place") { std::string rest; std::getline(words, rest); return squad_place::Console(rest); }
    if (verb == "squadpowers") { std::string rest; std::getline(words, rest); return squad_power_wheel::Console(rest); }
    if (verb == "squad") return squad_weapons::StatusJson();
    if (verb == "say") { std::string rest; std::getline(words, rest); return squad_orders::Say(rest); }
    if (verb == "order") {
        std::string actionLine;
        words >> actionLine;
        auto const action = vr::squad_context::ParseLine(actionLine);
        if (!action) return std::string("usage: mevr order WHO|WEAPON|POWER|ORDER|TARGET");
        return squad_orders::Give(*action);
    }
    if (verb == "context") {
        std::string word, ago;
        words >> word >> ago;
        if (word == "prefix") return squad_context::Prefix();
        return squad_context::Block("", word, ini::Number(ago).value_or(0.5));
    }
    // VR cover and the cover snapping's refusal (`mevr cover [snap on|off|auto | where | acquire [wide] | links [n]]`), and the
    // game camera against the pawn tick by tick (`mevr camera trace <seconds> [label]`): ME2's lines (lane FP3, 2026-11-17).
    if (verb == "cover") { std::string rest; std::getline(words, rest); return vr_cover::Console(rest); }
    if (verb == "camera") { std::string rest; std::getline(words, rest); return camera_probe::Command(rest); }
    if (verb == "body") { std::string sub, rest; words >> sub; std::getline(words, rest); if (sub == "base") return body_base::Command(rest); }  // research/76 Phase 2
    // `mevr armik step | next [on|off] | trace <s> [label]` (research/84: the hands' goals in the drawn frame, the hands trace), as ME1's and ME2's.
    if (verb == "armik") { std::string rest; std::getline(words, rest); return arm_ik::Command(rest); }
    if (verb == "weapon") {  // a carried weapon by family; `away`; `follow on|off` (the draw-follow, T25)
        std::string which, state;
        words >> which;
        if (which == "follow" && words >> state) which += " " + state;
        return holsters::DrawByName(which);
    }
    if (verb == "animtree") { std::string rest; std::getline(words, rest); return combat_stance::DumpAnimTree(rest.empty() ? rest : rest.substr(1)); }
    if (verb == "give") return Give(pc, words);  // a test fixture's weapon (Engine.Pawn.CreateInventory)
    if (verb == "loadout") return LoadoutLe3(words);  // the Weapon Loadout screen's own pick (a fixture's sniper rifle)
    if (verb == "knockdown") { std::string rest; std::getline(words, rest); return knockdown::Console(rest); }  // research/76 9.2
    if (verb == "flinch") { std::string rest; std::getline(words, rest); return hit_reaction::Console(rest); }  // research/92
    if (verb == "pose") {  // `mevr pose covers [lookat|steps] [on|off|auto]` (game/PoseCovers, research/76 Phase 1)
        std::string sub;
        words >> sub;
        std::string rest;
        std::getline(words, rest);
        if (!rest.empty() && rest[0] == ' ') rest.erase(0, 1);
        return sub == "covers" ? pose_covers::Command(rest) : sub == "paused" ? paused_body::Command(rest)
            : std::string("usage: mevr pose covers [lookat|steps] [on|off|auto] | paused [on|off|auto]");
    }
    if (verb == "loco") return LocomotionLe3(pc, words);  // ME3's start and stop steps' timers (read; `set` for a test)
    if (verb == "reload") { std::string rest; std::getline(words, rest); return reload::Command(rest); }
    if (verb == "omni") {  // `mevr omni party [list | <id1> <id2>]` takes the rest of the line (ME3's squad pick)
        std::string which, rest;
        words >> which;
        std::getline(words, rest);
        return game_menu_request::Inject(which == "party" ? which + rest : which);
    }
    if (verb == "reticles") return screen_reticle::Command();  // the crosshair's movie, what it shows, whether it is hidden
    if (verb == "mountgun") { std::string rest; std::getline(words, rest); return mounted_gun::Command(rest); }  // research/le3-mounted-guns.md
    if (verb == "spectator") { std::string rest; std::getline(words, rest); return spectator::Command(rest); }  // the streamer view (research/49)
    if (verb == "vfx") { std::string rest; std::getline(words, rest); return power_vfx::Command(rest); }  // research/86 section 9.7
    if (verb == "qa") { std::string rest; std::getline(words, rest); return qa_combo::Command(rest); }  // research/88, tools/qa-combos
    if (verb == "omnitool") { std::string rest; std::getline(words, rest); return omni_tool::Console(rest); }  // on | off | display | state
    if (verb == "worldui") { std::string rest; std::getline(words, rest); return world_ui::Console(rest); }  // firstheld [on|off]
    if (verb == "guimouse" || verb == "guikey") {
        std::string rest; std::getline(words, rest);
        return verb == "guimouse" ? gui_cursor::Command(rest) : gui_cursor::KeyCommand(rest);
    }
    return std::string("unknown on ME3: mevr load <career> <save name> <index> <type> | mevr savedesc | mevr state | mevr instances <Package.Class> [text] | mevr activate <n> [input] | mevr setloc <n> X Y Z | mevr weaponprobe | mevr galaxy state | mevr melee | mevr traversal | mevr powerwheel | mevr place ... | mevr squad | mevr say ... | mevr order ... | mevr context | mevr weapon <family> | mevr give <class> | mevr loadout <type> [steps] [all] | mevr loco [set <field> <value>] | mevr reload | mevr omni | mevr omnitool | mevr worldui | mevr guimouse | mevr guikey | mevr thespian | mevr cover | mevr camera trace | mevr armik | mevr reticles | mevr mountgun ... | mevr spectator ... | mevr vfx ... | mevr qa status|power|rank");
}
#endif
#endif // shared sequel save/state requests

#if defined(MEVR_GAME_LE2)

// Read-only Firewalker validation. Resolve the streamed mission class afresh:
// a same-map load can replace every instance and its class.
std::string HammerheadCrewReport(ue3::Object* pc) {
    auto& r = ue3::runtime::Get();
    constexpr char seatPath[] = "BioD_N7DriveBy.HH50CrewSeat";
    auto* seatClass = r.FindClass(seatPath);
    auto ref = [](char const* path, char const* field, ue3::Object* object) {
        ue3::FieldRef f{path, field, ue3::kEveryGame};
        return f.Read<ue3::Object*>(object).value_or(nullptr);
    };
    auto flag = [](char const* path, char const* field, ue3::Object* object) {
        ue3::FieldRef f{path, field, ue3::kEveryGame};
        return f.ReadBool(object).value_or(false);
    };
    auto full = [&](ue3::Object* object) { return object && r.IsAlive(object) ? r.FullName(object) : std::string("None"); };
    auto* world = ref("Engine.Actor", "WorldInfo", pc);
    auto* squad = ref("SFXGame.BioWorldInfo", "m_playerSquad", world);
    ue3::FieldRef members{"SFXGame.BioBaseSquad", "Members", ue3::kEveryGame};
    auto party = squad ? members.ElementsOf(squad) : std::nullopt;
    std::string text = std::format("hhcrew: class {}; controller pawn {}; squad {}; roster size {}",
        seatClass ? "loaded" : "missing", full(player::Pawn(pc)), full(squad), party ? party->count : 0);
    auto* henchClass = r.FindClass("SFXGame.SFXPawn_Henchman");
    auto* selectClass = r.FindClass("SFXGame.BioSFHandler_PartySelection");
    auto* loadoutClass = r.FindClass("SFXGame.SFXSeqAct_ChooseLoadoutBase");
    ue3::Object* plot = nullptr;
    if (auto* get = r.FindFunction("SFXGame.BioWorldInfo.GetGlobalVariables")) {
        ue3::Params read(r,get);
        if (ue3::runtime::Call(world,get,read)) plot=read.Return<ue3::Object*>().value_or(nullptr);
    }
    for (int i = 0, n = r.ObjectCount(); i < n; ++i) {
        auto* o = r.ObjectAt(i);
        if (!o || !r.IsAlive(o)) continue;
        bool seat = seatClass && r.IsA(o, seatClass);
        bool hench = henchClass && r.IsA(o, henchClass);
        if (loadoutClass && r.IsA(o,loadoutClass) && r.PathName(o).starts_with("BioP_N7DriveBy.TheWorld.PersistentLevel.")) {
            ue3::FieldRef participants{"SFXGame.SFXSeqAct_ChooseLoadoutBase","AvailableHenchmen",ue3::kEveryGame};
            auto rows=participants.ElementsOf(o,32);
            text += "\nloadout "+r.PathName(o)+" selected=";
            if (rows && rows->stride==sizeof(ue3::Name)) for(int k=0;k<rows->count;++k)
                text += ue3::runtime::NameText(*static_cast<ue3::Name*>(rows->At(k)))+",";
        }
        if (selectClass && r.IsA(o,selectClass)) {
            ue3::FieldRef table{"SFXGame.BioSFHandler_PartySelection","lstMemberInfo",ue3::kEveryGame};
            ue3::FieldRef tag{table,"Tag"}, inParty{table,"InPartyLabel"};
            ue3::FieldRef slotA{"SFXGame.BioSFHandler_PartySelection","m_nPartyMember1",ue3::kEveryGame};
            ue3::FieldRef slotB{"SFXGame.BioSFHandler_PartySelection","m_nPartyMember2",ue3::kEveryGame};
            auto rows = table.ElementsOf(o,32);
            text += std::format("\nselector {} members={} indices={}/{} selected-by-plot=",r.PathName(o),rows?rows->count:0,slotA.Read<int>(o).value_or(-99),slotB.Read<int>(o).value_or(-99));
            auto* test=r.FindFunction("SFXGame.BioGlobalVariableTable.GetBoolByName");
            if (plot && test && rows) for (int j=0;j<rows->count;++j) {
                auto label = inParty.Read<ue3::Name>(rows->At(j));
                ue3::Params parms(r,test);
                if (label && parms.Set("nmLabel",*label) && ue3::runtime::Call(plot,test,parms) && parms.ReturnBool().value_or(false))
                    text += ue3::runtime::NameText(tag.Read<ue3::Name>(rows->At(j)).value_or(ue3::Name{}))+",";
            }
        }
        if (!seat && !hench) continue;
        auto path = r.FullName(o);
        if (path.find("PersistentLevel.") == std::string::npos) continue;
        if (hench) {
            text += "\nhench " + path;
            continue;
        }
        auto* cabin = ref(seatPath,"Cabin",o);
        auto* body = ref(seatPath,"BodyView",o);
        auto* menu = ref(seatPath,"Terminal",o);
        text+="\nmenu asset="+full(ref("Engine.StaticMeshComponent","StaticMesh",menu));
        ue3::FieldRef materials{"Engine.MeshComponent","Materials",ue3::kEveryGame};
        if(auto list=materials.ElementsOf(menu,16);list && list->stride==sizeof(void*))for(int sub=0;sub<list->count;++sub)text+=" material="+full(*static_cast<ue3::Object**>(list->At(sub)));
        auto* set=ref(seatPath,"ComputerAnimations",o);
        auto* clip=ref(seatPath,"ComputerClip",o);
        auto* node=ref("Engine.SkeletalMeshComponent","Animations",body);
        ue3::FieldRef stage{seatPath,"AnimationStage",ue3::kEveryGame};
        text+=std::format("\nanimation stage={} set={} clip={} node={} nodeMesh={} nodeClip={}",stage.Read<int>(o).value_or(-1),full(set),full(clip),full(node),full(ref("Engine.AnimObject","SkelComponent",node)),full(ref("Engine.AnimNodeSequence","AnimSeq",node)));
        auto described=[&](char const* path,char const* field,ue3::Object* owner){
            ue3::FieldRef f{path,field,ue3::kEveryGame}; auto rows=f.ElementsOf(owner,512);
            struct Header{void* data;int size;int capacity;};auto header=f.Read<Header>(owner);
            text+=std::format(" {}=({}/{}, {} data)",field,header?header->size:-1,header?header->capacity:-1,header&&header->data?"has":"no");
            if(rows && rows->stride==sizeof(void*))for(int j=0;j<rows->count && j<8;++j)text+=" ["+full(*static_cast<ue3::Object**>(rows->At(j)))+"]";
        };
        described("Engine.SkeletalMeshComponent","AnimSets",body);described("Engine.AnimSet","Sequences",set);
        ue3::FieldRef phase{seatPath,"AnimationTime",ue3::kEveryGame};
        ue3::FieldRef samples{seatPath,"AnimationSamples",ue3::kEveryGame};
        ue3::FieldRef selected{seatPath,"SelectedTag",ue3::kEveryGame};
        ue3::FieldRef outfit{seatPath,"SelectedOutfit",ue3::kEveryGame};
        ue3::FieldRef looks{seatPath,"Looks",ue3::kEveryGame};
        auto catalog = looks.ElementsOf(o);
        ue3::FieldRef timers{"Engine.Actor","Timers",ue3::kEveryGame};
        auto timerRows=timers.ElementsOf(o,16);
        text += std::format("\nseat timers={}",timerRows?timerRows->count:0);
        if (timerRows) for (int k=0;k<timerRows->count;++k) {
            ue3::FieldRef fn{timers,"FuncName"}, rate{timers,"Rate"}, count{timers,"Count"};
            text += std::format(" {}={:.3f}/{:.3f}",ue3::runtime::NameText(fn.Read<ue3::Name>(timerRows->At(k)).value_or(ue3::Name{})),count.Read<float>(timerRows->At(k)).value_or(-1.f),rate.Read<float>(timerRows->At(k)).value_or(-1.f));
        }
        text += std::format("\n{} hammer={} cabin={} cabinHidden={} occupant={} mounted={} showing={} body={} skel={} hidden={} menu={} menuHidden={} phase={:.3f} samples={}",
            path,full(ref(seatPath,"Hammerhead",o)),full(cabin),flag("Engine.PrimitiveComponent","HiddenGame",cabin),
            full(ref(seatPath,"Occupant",o)), flag(seatPath,"Mounted",o),flag(seatPath,"Showing",o),
            full(body),full(ref("Engine.SkeletalMeshComponent","SkeletalMesh",body)),flag("Engine.PrimitiveComponent","HiddenGame",body),
            full(menu),flag("Engine.PrimitiveComponent","HiddenGame",menu),phase.Read<float>(o).value_or(-1.f),samples.Read<int>(o).value_or(-1));
        text += std::format(" selected={} outfit={} appearances={} source={}",
            ue3::runtime::NameText(selected.Read<ue3::Name>(o).value_or(ue3::Name{})),outfit.Read<int>(o).value_or(-1),
            catalog ? catalog->count : 0,full(ref(seatPath,"TemplatePawn",o)));
        for (char const* field : {"LeftBootWorld","RightBootWorld","LeftToeWorld","RightToeWorld"}) {
            ue3::FieldRef joint{seatPath,field,ue3::kEveryGame};
            if (auto at=joint.Read<ue3::Vector>(o))
                text += std::format(" {}=({:.1f},{:.1f},{:.1f})",field,at->x,at->y,at->z);
        }
        if (flag(seatPath,"Showing",o) && body) {
            auto actorSpace=cabin?ik::InverseAffine(engine::skeleton::LocalToWorld(cabin)):std::nullopt;
            auto rig=engine::skeleton::ReadRefSkeleton(body);
            if(actorSpace){auto model=engine::skeleton::LocalToWorld(body);auto point=ik::TransformPoint(*actorSpace,ik::TransformPoint(model,{}));
                text+=std::format(" bodyRootCabin=({:.2f},{:.2f},{:.2f})",point.x,point.y,point.z);
                for(auto axis:{ik::Vec3{1,0,0},ik::Vec3{0,1,0},ik::Vec3{0,0,1}}){auto v=ik::TransformDirection(*actorSpace,ik::TransformDirection(model,axis));text+=std::format(" axis=({:.2f},{:.2f},{:.2f})",v.x,v.y,v.z);}
            }
            if (actorSpace && rig) for (std::string const key : {"Pelvis","LeftAnkle","RightAnkle","LeftToe","RightToe","RightWrist","RightFinger21"}) {
                auto index=std::find(rig->names.begin(),rig->names.end(),key);
                if (index==rig->names.end()) continue;
                auto w=engine::skeleton::BoneLocation(body,static_cast<int>(index-rig->names.begin()),engine::skeleton::Space::World);
                if (w) {
                    auto local=ik::TransformPoint(*actorSpace,{w->x,w->y,w->z});
                    text += std::format(" {}Cabin=({:.2f},{:.2f},{:.2f})",key,local.x,local.y,local.z);
                }
            }
        }
    }
    return text;
}

std::string SetHammerheadCrewMenu(bool enabled){
    constexpr char path[]="BioD_N7DriveBy.HH50CrewSeat";auto& r=ue3::runtime::Get();auto* seatClass=r.FindClass(path);
    auto* meshClass=r.FindClass("Engine.StaticMesh");auto* matClass=r.FindClass("Engine.MaterialInterface");
    ue3::FieldRef toggle{path,"EnableTerminal",ue3::kEveryGame},menu{path,"Terminal",ue3::kEveryGame},show{path,"Showing",ue3::kEveryGame};
    ue3::FieldRef asset{"Engine.StaticMeshComponent","StaticMesh",ue3::kEveryGame}, mats{"Engine.MeshComponent","Materials",ue3::kEveryGame};
    std::vector<ue3::Object*> seats;
    for(int i=0;seatClass && i<r.ObjectCount();++i){auto* seat=r.ObjectAt(i);if(!seat || !r.IsAlive(seat) || !r.IsA(seat,seatClass) || !show.ReadBool(seat).value_or(false))continue;
        auto* panel=menu.Read<ue3::Object*>(seat).value_or(nullptr);auto* a=asset.Read<ue3::Object*>(panel).value_or(nullptr);auto list=mats.ElementsOf(panel,16);
        if(enabled){if(!a || !r.IsAlive(a) || !meshClass || !r.IsA(a,meshClass) || !list || list->stride!=sizeof(void*) || list->count!=1)return "Terminal held: registered mesh or material slots are invalid";
            auto* mat=*static_cast<ue3::Object**>(list->At(0));if(!mat || !r.IsAlive(mat) || !matClass || !r.IsA(mat,matClass))return "Terminal held: slot does not resolve to a game material";}
        seats.push_back(seat);
    }
    int changed=0;for(auto* seat:seats)if(toggle.WriteBool(seat,enabled))++changed;
    return std::format("Set visible-seat terminal switch {} on {} seats",enabled,changed);
}

// Our own lines on ME2 (LE1's are RunOurs'): "mevr load", "mevr savedesc", "mevr state". Nullopt for anything else.
std::optional<std::string> RunOursLe2(ue3::Object* pc, std::string const& line) {
    std::istringstream words(line);
    std::string head;
    std::string verb;
    words >> head >> verb;
    if (head != "mevr" || !ue3::runtime::Up()) {
        return std::nullopt;
    }
    if (verb == "calltrace") {
        return CallTraceCommand(words);
    }
    if (verb == "hhcrew") return HammerheadCrewReport(pc);
    if (verb == "hhcrewterminal") { int on=-1; words>>on; if(on<0 || on>1)return "Usage: mevr hhcrewterminal 0|1";return SetHammerheadCrewMenu(on!=0); }
    if (verb == "thespian") {
        std::string rest;
        std::getline(words, rest);
        return thespian::Command(rest);
    }
    if (verb == "galaxy") {
        // The galaxy map over the CIC's projector (game/Le2GalaxyCapture): state, the projector and streaming, the flow's captures.
        std::string rest;
        std::getline(words, rest);
        return le2_galaxy_capture::Command(pc, rest);
    }
    if (verb == "load") {
        return LoadSave(ue3::runtime::GameEngine(), words);
    }
    if (verb == "savedesc") {
        return CurrentSave(ue3::runtime::GameEngine());
    }
    if (verb == "save") {
        return WriteSave(pc, ue3::runtime::GameEngine(), words);  // a fixture the game writes (Save_0990..0999)
    }
    if (verb == "plot") {
        return PlotCommand(pc, words);
    }
    if (verb == "god") {
        return GodMode(pc, words);  // Controller.bGodMode (the console's `god` needs a cheat manager the game hasn't)
    }
    if (verb == "give") return Give(pc, words);  // a test fixture's weapon (Engine.Pawn.CreateInventory)
    if (verb == "state") {
        return State(pc);
    }
    if (verb == "sprint") {
        return sprint::StatusJson();  // game/Sprint: one sprint for the trilogy
    }
    if (verb == "camera") {
        std::string rest;
        std::getline(words, rest);
        return camera_probe::Command(rest);  // `mevr camera trace <seconds> [label]` (M3: the skeleton audit on ME2)
    }
    if (verb == "focus") {
        std::string rest;
        std::getline(words, rest);
        return focus_pause::Command(rest);  // `mevr focus [lose <s> | away <s> | back | pause keep|undo|auto]` (research/95)
    }
    if (verb == "body") { std::string sub, rest; words >> sub; std::getline(words, rest); if (sub == "base") return body_base::Command(rest); }  // research/76 Phase 2
    if (verb == "contact") {
        std::string rest;
        std::getline(words, rest);
        return hand_contact::Command(rest);  // `mevr contact [on|off|auto|people]` (research/73, hand contact)
    }
    if (verb == "gunhand") {
        std::string rest;
        std::getline(words, rest);
        return gun_hand::Command(rest);  // `mevr gunhand [status|left|right|auto]` (research/89, the gun in either hand)
    }
    if (verb == "anim") {
        std::string rest;
        std::getline(words, rest);
        return anim_driver::Command(rest);  // `mevr anim list|play|at|pause|resume|stop|status` (game/AnimDriver)
    }
    if (verb == "gaze") {
        std::string rest;
        std::getline(words, rest);
        return squad_gaze::Command(rest);  // `mevr gaze [status|on|off|auto]` (game/SquadGaze: the squad's idle looks)
    }
    if (verb == "dance") {
        std::string rest;
        std::getline(words, rest);
        return dance_stage::Command(rest);  // `mevr dance load|list|add|next|stop|status` (game/DanceStage, tools/dance-stage)
    }
    if (verb == "hair") {
        std::string rest;
        std::getline(words, rest);
        return hair::Command(rest);  // `mevr hair [on|off|auto | people | trace <s> | mesh <n> <path> | standins on|off]`
    }
    if (verb == "armik") {
        std::string rest;
        std::getline(words, rest);
        return arm_ik::Command(rest);  // `mevr armik step [off|camera] [units]` (research/le2-vrik.md, root-motion steps)
    }
    if (verb == "weapon") {
        std::string which, state;
        words >> which;
        if (which == "follow" && words >> state) {
            which += " " + state;  // `mevr weapon follow on|off`: the draw-follow (T25)
        }
        return holsters::DrawByName(which);  // a carried weapon by family (BioPlayerController.SwitchWeapon), for the sights' checks
    }
    if (verb == "animtree") {  // the player's AnimTree node by node (game/CombatStance; the draw's nodes, research/38 D)
        std::string rest;
        std::getline(words, rest);
        return combat_stance::DumpAnimTree(rest.empty() ? rest : rest.substr(1));
    }
    if (verb == "knockdown") { std::string rest; std::getline(words, rest); return knockdown::Console(rest); }  // research/76 9.2
    if (verb == "flinch") { std::string rest; std::getline(words, rest); return hit_reaction::Console(rest); }  // research/92
    if (verb == "pose") {  // `mevr pose covers [lookat|steps] [on|off|auto]` (game/PoseCovers, research/76 Phase 1)
        std::string sub;
        words >> sub;
        std::string rest;
        std::getline(words, rest);
        if (!rest.empty() && rest[0] == ' ') rest.erase(0, 1);
        return sub == "covers" ? pose_covers::Command(rest) : sub == "paused" ? paused_body::Command(rest)
            : std::string("usage: mevr pose covers [lookat|steps] [on|off|auto] | paused [on|off|auto]");
    }
    if (verb == "loco") {  // `mevr loco start [game|on]`: the start and stop nodes' root motion (research/38 "ME2's late start")
        std::string sub, which;
        words >> sub >> which;
        return sub == "start" ? combat_stance::StartLevers(which) : std::string("usage: mevr loco start [game|on]");
    }
    if (verb == "cover") {
        std::string rest;
        std::getline(words, rest);
        return vr_cover::Console(rest);  // VR cover and the cover snapping's refusal on ME2 (research/23 section 7)
    }
    if (verb == "omni") {
        // `mevr omni <squad|map|journal|codex|computer|close|holster>`: what the omni-tool rail's entries ask (M4.3,
        // research/le2-menus.md), without a hand on the rail.
        std::string which;
        words >> which;
        return game_menu_request::Inject(which);
    }
    if (verb == "guimouse" || verb == "guikey") {
        // `mevr guimouse` (where the game's Flash cursor is) and `mevr guikey <event|w> ...` (GUI events through GuiKey, one
        // per tick): the game pointer's path into ME2's screens (research/57 section 6, research/le2-menus.md M4.3).
        std::string rest;
        std::getline(words, rest);
        return verb == "guimouse" ? gui_cursor::Command(rest) : gui_cursor::KeyCommand(rest);
    }
    if (verb == "traversal") {
        std::string rest;
        std::getline(words, rest);
        return traversal::Command(rest);  // the vault's fixture and tests (research/le2-traversal.md)
    }
    if (verb == "powerwheel") {
        std::string rest;
        std::getline(words, rest);
        return power_wheel::Console(rest);
    }
    if (verb == "voice") {
        std::string rest;
        std::getline(words, rest);
        return voice::Console(rest);
    }
    if (verb == "place") {
        std::string rest;
        std::getline(words, rest);
        return squad_place::Console(rest);
    }
    if (verb == "squadpowers") {
        std::string rest;
        std::getline(words, rest);
        return squad_power_wheel::Console(rest);
    }
    if (verb == "zoomshots") {
        std::string rest;
        std::getline(words, rest);
        return zoomed_shots::Console(rest);  // the shouldered gun's zoomed calculations (game/ZoomedShots)
    }
    if (verb == "cooldowns") {
        std::string rest;
        std::getline(words, rest);
        return sequel_cooldowns::Console(rest);  // individual power cooldowns (game/SequelCooldowns, research/107)
    }
    if (verb == "bioticgod") {
        std::string rest;
        std::getline(words, rest);
        return biotic_god::Console(rest);  // "I am a biotic god" mode (game/BioticGod, research/120)
    }
    if (verb == "melee") {
        // `mevr melee punch|strike`: ME1's melee by gesture on ME2 (game/Melee), the right hand's strike now through its rules.
        std::string rest;
        std::getline(words, rest);
        return melee::Console(rest);
    }
    if (verb == "convo") {
        std::string rest;
        std::getline(words, rest);
        rest.erase(0, rest.find_first_not_of(' '));
        if (rest.rfind("exit", 0) == 0) return conversation_exit::Command(rest.substr(4));  // `mevr convo exit ...` (every game)
        if (rest.rfind("world", 0) == 0) rest = rest.substr(5);
        return sequel_conversation_world::Console(rest);  // `mevr convo [world] [on|off|auto]`: the sequels' module (T49)
    }
    if (verb == "action") {
        std::string rest;
        std::getline(words, rest);
        return scene_action::Console(rest);  // `mevr action ...`: scene actions (research/75-scene-actions.md)
    }
    if (verb == "skycarshell") {
        std::string rest;
        std::getline(words, rest);
        return skycar_shell::Command(rest);  // the player's own cutscene car on the taxi (research/130)
    }
    if (verb == "hhscope") {
        std::string rest;
        std::getline(words, rest);
        return hammerhead_scope::Command(rest);  // the Hammerhead's gun-camera zoom (game/HammerheadScope)
    }
    if (verb == "skycarliara") {
        std::string mode;
        words >> mode;
        return skycar_seat::PassengerCommand(mode);
    }
    if (verb == "instances") {
        return InstancesLe2(words);  // a scene's Kismet start, for the cinema screen's checks (research/le2-cinema.md)
    }
    if (verb == "props" || verb == "head-material") {
        std::size_t index = 0;
        if (!(words >> index) || index >= gFoundLe2.size() || !ue3::runtime::IsAlive(gFoundLe2[index])) {
            return std::format("usage: mevr {} <index> (mevr instances first)", verb);
        }
        ue3::Object* const object = gFoundLe2[index];
        if (verb == "props") return galaxy_dump::Props(object);

        static ue3::ClassRef pawnClass{"SFXGame.BioPawn", ue3::kEveryGame};
        static ue3::FieldRef headMesh{"SFXGame.BioPawn", "HeadMesh", ue3::kEveryGame};
        if (!pawnClass.Get() || !ue3::runtime::Get().IsA(object, pawnClass.Get())) {
            return "head-material: the selected object is not a BioPawn";
        }
        ue3::Object* const headComponent = headMesh.Read<ue3::Object*>(object).value_or(nullptr);
        if (!headComponent || !ue3::runtime::IsAlive(headComponent)) return "head-material: pawn has no live head mesh";
        if (std::string extra; words >> extra) return "usage: mevr head-material <index>";
        return hair_look::Describe(headComponent);
    }
    if (verb == "squad") return squad_weapons::StatusJson();
    if (verb == "reload") {
        std::string rest;
        std::getline(words, rest);
        return reload::Command(rest);  // the reload by hand: the ammo, the game's own reload (`try`)
    }
    if (verb == "say") {
        std::string rest;
        std::getline(words, rest);
        return squad_orders::Say(rest);
    }
    if (verb == "order") {
        std::string actionLine;
        words >> actionLine;
        auto const action = vr::squad_context::ParseLine(actionLine);
        if (!action) return std::string("usage: mevr order WHO|WEAPON|POWER|ORDER|TARGET");
        return squad_orders::Give(*action);
    }
    if (verb == "context") {
        std::string word, ago;
        words >> word >> ago;
        if (word == "prefix") return squad_context::Prefix();
        return squad_context::Block("", word, ini::Number(ago).value_or(0.5));
    }
    if (verb == "activate") {
        return ActivateLe2(words);
    }
    if (verb == "stream") {
        return StreamSequel(pc, words);  // the streaming levels and a volume's own Touch (lane BETA5)
    }
    if (verb == "captures") {
        return Captures(pc, words);  // the level's scene captures and their switches (research/128)
    }
    if (verb == "lens") {
        std::string sub;
        words >> sub;
        return lens_effects::Console(sub);  // game/LensEffects: depth of field and bloom (off, game, status)
    }
    if (verb == "setloc") {
        return SetLocationLe2(words);
    }
    if (verb == "spawnarch") {
        return SpawnArchetypeLe2(pc, words);  // a fixture's enemy from a pawn archetype (tools/power-arc-cover.ps1)
    }
    if (verb == "vslot") {
        return VslotLe2(words);  // a live object's C++ vtable slot (ME2's ModifyPropertyPawn Activated, lane EXIT3)
    }
    if (verb == "reticles") {
        return screen_reticle::Command();  // the crosshair's panels, what they show, whether they are hidden (as ME1's)
    }
    if (verb == "spectator") {
        std::string rest;
        std::getline(words, rest);
        return spectator::Command(rest);  // the streamer view (research/49), as ME1's
    }
    if (verb == "vfx") {
        std::string rest;
        std::getline(words, rest);
        return power_vfx::Command(rest);  // the power VFX: a test dash without the power, its state (research/86 section 9.7)
    }
    if (verb == "qa") {
        std::string rest;
        std::getline(words, rest);
        return qa_combo::Command(rest);  // the QA combinations' runtime adapter (research/88, tools/qa-combos)
    }
    if (verb == "armfx") {
        std::string rest;
        std::getline(words, rest);
        return arm_fx_probe::Command(rest);  // the biotic arm spike, test only (research/106 section 7), as ME1's
    }
    if (verb == "omnitool") {
        std::string rest;
        std::getline(words, rest);
        return omni_tool::Console(rest);  // on | off | params | wake: the gauntlet by hand, as ME1's (research/106 section 8)
    }
    return std::string("unknown on ME2:mevr load <career> <save name> <index> <type> | mevr savedesc | mevr save <990..999> | mevr plot int|bool <n> | mevr state | mevr galaxy state|projector|capture ... | "
                       "mevr camera trace <seconds> [label] | mevr armik step ... | mevr omni <screen> | mevr guimouse | mevr guikey ... | mevr cover ... | "
                       "mevr traversal ... | mevr squad | mevr context | mevr order ... | mevr say ... | mevr voice ... | mevr thespian ... | "
                       "mevr instances <Package.Class> [text] | mevr activate <n> [input] | mevr setloc <n> X Y Z | mevr reload [status | try] | "
                       "mevr reticles | mevr melee punch|strike | mevr vfx ... | mevr qa status|power|rank | mevr omnitool on|off|params | mevr armfx ...");
}

#endif

// Once, with a player there (so, on LE1, our reflection layer is up).
bool LookUp() {
    if (!gLookedUp) {
        gLookedUp = true;
        gConsoleCommand = FindConsoleCommand();
        if (gConsoleCommand == nullptr) {
            log::Warn("console: Engine.PlayerController.ConsoleCommand not found: console commands are ignored");
        }
    }
    return gConsoleCommand != nullptr;
}

} // namespace

bool RunCommand(std::string const& command, std::string* output) {
    ue3::Object* const pc = PlayerController();
    if (pc == nullptr || !LookUp()) {
        return false;
    }
    std::optional<std::string> const printed = Run(pc, gConsoleCommand, command);
    if (!printed) {
        return false;
    }
    if (output != nullptr) {
        *output = *printed;
    }
    return true;
}

// `mevr fpscap <hz> | off` (research/111): the game thread waits each tick until 1/hz since the last, so the game renders
// slower than the headset refreshes and the runtime reprojects (the fake headset at 45 against 90). A test fixture only:
// it lives behind the development requests and never persists.
static void FrameCap() {
    int const hz = gFrameCapHz.load(std::memory_order_relaxed);
    static LARGE_INTEGER last{};
    static LARGE_INTEGER freq{};
    if (freq.QuadPart == 0) QueryPerformanceFrequency(&freq);
    LARGE_INTEGER now{};
    QueryPerformanceCounter(&now);
    if (hz > 0 && last.QuadPart != 0) {
        LONGLONG const due = last.QuadPart + freq.QuadPart / hz;
        while (now.QuadPart < due) {
            LONGLONG const leftMs = (due - now.QuadPart) * 1000 / freq.QuadPart;
            Sleep(leftMs > 2 ? static_cast<DWORD>(leftMs - 2) : 0);
            QueryPerformanceCounter(&now);
        }
    }
    last = now;
}

void Tick(float deltaSeconds) {
    FrameCap();
    gSincePoll += deltaSeconds;
    if (gSincePoll < kPollSeconds) {
        return;
    }
    gSincePoll = 0.0f;
    std::filesystem::path const directory = Directory();
    std::error_code ec;
    if (directory.empty() || !std::filesystem::exists(directory / L"console.request", ec)) {
        return;
    }
    ue3::Object* const pc = PlayerController();
    if (pc == nullptr) {
        return;  // kept until there is a player
    }
    LookUp();
    std::stringstream text;
    {
        std::ifstream in(directory / L"console.request", std::ios::binary);
        text << in.rdbuf();
    }
    std::filesystem::remove(directory / L"console.request", ec);
    std::string result;
    std::string line;
    while (std::getline(text, line)) {
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ' || line.back() == '\t')) {
            line.pop_back();
        }
        size_t const start = line.find_first_not_of(" \t\xEF\xBB\xBF");  // a BOM from PowerShell
        if (start == std::string::npos) {
            continue;
        }
        line.erase(0, start);
        std::string output;
#if defined(MEVR_GAME_LE1)
        if (std::optional<std::string> ours = RunOurs(pc, line)) {
            output = *ours;
        } else
#elif defined(MEVR_GAME_LE3)
        if (std::optional<std::string> ours = RunOursLe3(pc, line)) {
            output = *ours;
        } else
#elif defined(MEVR_GAME_LE2)
        if (std::optional<std::string> ours = RunOursLe2(pc, line)) {
            output = *ours;
        } else
#endif
        {
            output = gConsoleCommand != nullptr
                ? Run(pc, gConsoleCommand, line).value_or("(ConsoleCommand can't be run: see the log)")
                : std::string("(ConsoleCommand not found)");
        }
        log::Info("console: {} -> {}", line, output.empty() ? std::string("(no output)") : output);
        result += "> " + line + "\n" + output + (output.empty() || output.back() == '\n' ? "" : "\n");
    }
    // Written whole, then renamed, so a reader never sees half of it.
    {
        std::ofstream out(directory / L"console.result.tmp", std::ios::binary | std::ios::trunc);
        out << result;
    }
    std::filesystem::rename(directory / L"console.result.tmp", directory / L"console.result", ec);
}

} // namespace mevr::game::console_request
