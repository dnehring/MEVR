// SPDX-License-Identifier: MIT
#include "game/InputArbiter.hpp"

#include "core/vr/Controllers.hpp"
#include "game/Holsters.hpp"
#include "game/PowerWheel.hpp"
#include "game/SupportGrip.hpp"
#include "game/Throwables.hpp"
#include "game/Vent.hpp"
#include "game/Voice.hpp"

namespace mevr::game::input_arbiter {
namespace {

vr::input_arbiter::Grant gGrant{};
bool gWasR3Down = false;
bool gTickR3Pressed = false;

vr::input_arbiter::Sense BuildSense(TickInputs const& in, bool r3Pressed) {
    vr::controllers::State const c = vr::controllers::Latest();
    vr::input_arbiter::Sense s{};
    s.controllersActive = c.active;
    s.menuOpen = in.menuOpen;
    s.calibrating = in.calibrating;
    s.onFoot = in.onFoot;
    s.inVehicle = in.inVehicle;
    s.leftClickDown = c.active && c.left.stickClick;
    s.rightClickDown = c.active && c.right.stickClick;
    s.r3Pressed = r3Pressed;
    s.leftSqueezeThrowables = throwables::ClaimedLeft();
    s.leftSqueezeVent = vent::ClaimedLeft();
    s.leftSqueezeVoice = voice::ClaimedLeft();
    s.leftSqueezePowerWheel = power_wheel::OwnsLeftHand();
    s.leftSqueezeSupportGrip = support_grip::Held();
    s.rightGripThrowables = throwables::ClaimedRight() || throwables::RightHandBusy();
    s.rightGripVehicle = in.inVehicle;
    s.rightGripHolsters = holsters::RightHandInSlot();
    s.vehicleOpticsAvailable = in.vehicleOpticsAvailable;
    s.powerHoldEnabled = in.powerHoldEnabled;
    s.meleeKeepsB = in.meleeKeepsB;
    s.squadPlaceHolding = in.squadPlaceHolding;
    s.squadPowerWheelOpen = in.squadPowerWheelOpen;
    s.powerWheelOpen = in.powerWheelOpen;
    return s;
}

} // namespace

void BeginTick(TickInputs const& inputs) {
    vr::controllers::State const c = vr::controllers::Latest();
    bool const r3Down = c.active && c.right.stickClick;
    gTickR3Pressed = r3Down && !gWasR3Down;
    gWasR3Down = r3Down;
    gGrant = vr::input_arbiter::Resolve(BuildSense(inputs, gTickR3Pressed));
}

void Refresh(TickInputs const& inputs) {
    gGrant = vr::input_arbiter::Resolve(BuildSense(inputs, gTickR3Pressed));
}

vr::input_arbiter::Grant const& Current() {
    return gGrant;
}

void AdjustPad(gamepad::Options& options) {
    if (gGrant.vehicleOpticsClaimsR3) {
        options.vehicleOpticsR3 = true;
    }
}

void Shutdown() {
    gGrant = {};
    gWasR3Down = false;
    gTickR3Pressed = false;
}

} // namespace mevr::game::input_arbiter
