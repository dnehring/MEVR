// SPDX-License-Identifier: MIT
#pragma once

#include "core/ik/Rigid.hpp"
#include "core/vr/CockpitPanel.hpp"
#include "core/vr/HudPieces.hpp"
#include "core/vr/MakoControls.hpp"
#include "game/VehicleSeat.hpp"

#include <cstdint>
#include <optional>
#include <string>

namespace mevr::ue3 {
struct Object;
}

// Production in-world Mako cockpit runtime (auto-ride, [Cockpit] script loader, optics capture + R3
// zoom via InputArbiter, hazard lights, HUD/panel/switch/seat seams). Pure dev inspection commands
// (`mevr vehicle ...`, diagnostic `mevr cockpit ...`, `ReticleReport`) live behind game/CockpitProbe
// and MEVR_DEV_TOOLS. Game thread.
namespace mevr::game::cockpit_runtime {

using Seat = vehicle_seat::Seat;
inline constexpr double kAnkleAboveHeelM = vehicle_seat::kAnkleAboveHeelM;

bool TryStartup();
bool Riding();
bool OpticsScopeVisible();
bool OpticsAiming();
bool OpticsR3Available();
bool FixedSeatPoseActive();
void FillHud(vr::hud_pieces::Pieces& pieces);
void Tick(std::optional<std::uint32_t> recenters);
std::optional<Seat> CurrentSeat();
std::optional<vr::mako_controls::Seat> ControlSeat();
std::optional<vr::cockpit_panel::Layout> PanelLayout();
std::optional<float> HullHealth();
bool ShowPanelLamps(vr::cockpit_panel::Colour const* colours, int count);
std::optional<vr::cockpit_panel::SwitchLayout> SwitchLayout();
bool ShowSwitchLamp(bool on);
void NoteSeatHips(ue3::Object const* mesh, ik::Vec3 const& hips, std::optional<ik::Vec3> const& head = std::nullopt);
std::string StatusJson();
void LogStats();
void Shutdown(bool exiting);

#if defined(MEVR_DEV_TOOLS)
std::string DevCommand(std::string const& line);
std::string DevVehicleCommand(std::string const& line);
std::string DevReticleReport();
#endif

} // namespace mevr::game::cockpit_runtime
