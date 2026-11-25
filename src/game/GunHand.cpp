// SPDX-License-Identifier: MIT
#include "game/GunHand.hpp"

#include "core/Ini.hpp"
#include "core/Log.hpp"
#include "core/vr/Controllers.hpp"
#include "core/vr/GunHand.hpp"
#include "engine/SettingsFile.hpp"
#include "game/ArmIk.hpp"
#include "game/HeadTracking.hpp"
#include "game/Holsters.hpp"
#include "game/PowerWheel.hpp"
#include "game/Reload.hpp"
#include "game/SupportGrip.hpp"
#include "game/Throwables.hpp"
#include "game/Vent.hpp"
#include "game/Voice.hpp"

#include <Windows.h>

#include <format>
#include <optional>
#include <sstream>
#include <string>

namespace mevr::game::gun_hand {
namespace {

namespace gh = vr::gun_hand;

constexpr float kGripOn = 0.6f;
constexpr float kGripOff = 0.4f;

gh::Machine gMachine;
gh::Settings gSettings;
std::uint64_t gSettingsAtMs = 0;
std::optional<bool> gOverride;  // `mevr gunhand left|right`: the gun held in that hand until auto
bool gToldNoHost = false;
bool gToldCantChange = false;
bool gFreeDown = false;  // the free hand's grip, latched (role order, as published)
bool gGunDown = false;
bool gWish = false;      // what the host was last told
bool gPublished = false;
bool gEligible = false;
bool gWeaponOut = false;
std::string gStatus = "not run yet";
std::string gLastEvent = "none";
struct Counts {
    int draws = 0;
    int passes = 0;
    int backs = 0;
    int drawsNothing = 0;
};
Counts gPeriod;
Counts gTotal;

void RefreshSettings() {
    std::uint64_t const now = GetTickCount64();
    if (gSettingsAtMs != 0 && now - gSettingsAtMs < 1000) {
        return;
    }
    gSettingsAtMs = now;
    ini::Loaded const loaded = vr::settings_file::Load(engine::SettingsFile());
    bool on = true;
    if (auto const v = ini::GetNumber(loaded.file, "Controls", "eitherHand")) {
        on = *v != 0.0;
    }
    if (on != gSettings.on || gStatus == "not run yet") {
        log::Info("gun hand: {}", on ? "either hand can hold the gun ([Controls] eitherHand = 1): draw with the left hand at a holster, "
                                       "or hold the gun with both hands and let go with the gun hand to pass it"
                                     : "the gun stays in the right hand ([Controls] eitherHand = 0)");
    }
    gSettings.on = on;
}

bool Latch(bool down, float value) {
    return down ? value > kGripOff : value >= kGripOn;
}

char const* Hand(bool left) {
    return left ? "left" : "right";
}

void Count(gh::Event event) {
    switch (event) {
    case gh::Event::Draw: ++gPeriod.draws; ++gTotal.draws; break;
    case gh::Event::Pass: ++gPeriod.passes; ++gTotal.passes; break;
    case gh::Event::Back: ++gPeriod.backs; ++gTotal.backs; break;
    case gh::Event::DrawNothing: ++gPeriod.drawsNothing; ++gTotal.drawsNothing; break;
    case gh::Event::None: break;
    }
}

} // namespace

void Tick(double deltaSeconds, Link const& link) {
    RefreshSettings();
    vr::controllers::State const controllers = vr::controllers::Latest();
    gPublished = controllers.gunInLeft;
    if (link.setGunHand == nullptr) {
        if (!gToldNoHost) {
            gToldNoHost = true;
            log::Info("gun hand: the host can't swap the hands (services before v49): the gun stays in the right hand; redeploy the host");
        }
        gStatus = "the host is older than v49: the gun stays in the right hand";
        return;
    }
    if (gOverride) {
        gWish = *gOverride;
        link.setGunHand(gWish ? 1 : 0);
        gStatus = std::format("held in the {} hand (mevr gunhand {}; auto gives it back to the rules)", Hand(gWish), Hand(gWish));
        return;
    }
    std::optional<unsigned char> const mode = head_tracking::GameMode();
    bool const live = holsters::SlotsLive();
    gEligible = live && controllers.active && arm_ik::FirstPerson();
    // The weapon: as the holsters saw it this tick; with their slots down on foot (a menu, a pause) as it was; anywhere else away.
    if (live) {
        gWeaponOut = holsters::WeaponInHand();
    } else if (!mode || *mode != 0) {
        gWeaponOut = false;
    }
    gFreeDown = controllers.active && Latch(gFreeDown, controllers.left.squeeze);
    gGunDown = controllers.active && Latch(gGunDown, controllers.right.squeeze);
    gh::Input in;
    in.eligible = gEligible;
    in.published = gPublished;
    in.weaponOut = gWeaponOut;
    in.freeGripDown = gFreeDown;
    if (controllers.active && controllers.left.gripValid) {
        XrVector3f const& g = controllers.left.grip.position;
        in.freeSlot = holsters::FreeHandSlot({g.x, g.y, g.z});
    }
    in.freeClaimed = throwables::ClaimedLeft() || vent::ClaimedLeft() || voice::ClaimedLeft() || reload::ClaimedLeft() ||
                     power_wheel::OwnsLeftHand() || support_grip::Held();
    in.gunGripDown = gGunDown;
    in.supportHeld = support_grip::Held();
    in.deltaSeconds = deltaSeconds;
    gh::Step step = gMachine.Update(in, gSettings);
    // The left hand holds the gun only where the writer can mirror its hold (both hands' frames, the gun's bones).
    if (step.gunInLeft && !arm_ik::GunCanChangeHands()) {
        if (!gToldCantChange) {
            gToldCantChange = true;
            log::Warn("gun hand: the gun can't change hands on this skeleton (no Prop01 under the right wrist, or a hand's frame not "
                      "measured yet): it stays in the right hand");
        }
        gMachine.Reset();
        step = {};
    }
    Count(step.event);
    switch (step.event) {
    case gh::Event::Draw:
        gLastEvent = std::format("the {} hand drew at {}", Hand(step.gunInLeft), holsters::SlotName(step.slot));
        log::Info("gun hand: the {} hand draws at {}: it is the gun hand now (its trigger fires; the other hand has the squad's trigger, "
                  "the power wheel, the biotics and the support grip)", Hand(step.gunInLeft), holsters::SlotName(step.slot));
        break;
    case gh::Event::Pass:
        gLastEvent = std::format("passed to the {} hand", Hand(step.gunInLeft));
        log::Info("gun hand: the gun passes to the {} hand (both hands held it, the {} let go)", Hand(step.gunInLeft), Hand(!step.gunInLeft));
        break;
    case gh::Event::Back:
        gLastEvent = "the gun away: the right hand again";
        log::Info("gun hand: the gun is away: the right hand is the gun hand again, every control where it always is");
        break;
    case gh::Event::DrawNothing:
        gLastEvent = "a draw by the left hand brought no weapon";
        log::Info("gun hand: the draw brought no weapon (refused, or let go first): the right hand is the gun hand again");
        break;
    case gh::Event::None:
        break;
    }
    gWish = step.gunInLeft;
    link.setGunHand(gWish ? 1 : 0);
    gStatus = !gSettings.on ? "off ([Controls] eitherHand = 0)"
        : !gEligible       ? std::format("standing by (the gun in the {} hand): not on foot first person with tracked controllers", Hand(gWish))
        : gWish != gPublished ? std::format("the {} hand takes the gun (the host's next sample)", Hand(gWish))
                              : std::format("the gun hand is the {}", Hand(gWish));
}

bool GunInLeft() {
    return gWish;
}

bool EitherHand() {
    return gSettings.on && !gToldNoHost && !gOverride && arm_ik::GunCanChangeHands();
}

void CaughtBy(bool left) {
    if (gOverride || (left && !EitherHand())) {
        return;
    }
    if (left != gMachine.GunInLeft()) {
        gLastEvent = std::format("caught by the {} hand", Hand(left));
        log::Info("gun hand: the {} hand caught the tossed gun: it is the gun hand now", Hand(left));
    }
    gMachine.Take(left);
}

std::string Command(std::string const& args) {
    std::istringstream words(args);
    std::string verb;
    words >> verb;
    if (verb == "left" || verb == "right") {
        gOverride = verb == "left";
        return std::format("gun hand: the gun held in the {} hand (until mevr gunhand auto)", verb);
    }
    if (verb == "auto") {
        gOverride.reset();
        gMachine.Reset();
        return "gun hand: back to the rules (the right hand until a draw or a pass)";
    }
    if (verb.empty() || verb == "status") {
        return std::format("gun hand: {}\n  wish {}, published {}, eligible {}, weapon out {}, free grip {}, gun grip {}\n  last: {}; "
                           "draws {}, passes {}, back {}, draws with nothing {}",
            gStatus, Hand(gWish), Hand(gPublished), gEligible ? "yes" : "no", gWeaponOut ? "yes" : "no", gFreeDown ? "down" : "up",
            gGunDown ? "down" : "up", gLastEvent, gTotal.draws, gTotal.passes, gTotal.backs, gTotal.drawsNothing);
    }
    return "mevr gunhand [status | left | right | auto]";
}

std::string StatusJson() {
    return std::format("{{\"on\": {}, \"gunInLeft\": {}, \"published\": {}, \"eligible\": {}, \"weaponOut\": {}, \"override\": {}, "
                       "\"draws\": {}, \"passes\": {}, \"backs\": {}, \"drawsNothing\": {}, \"status\": \"{}\", \"last\": \"{}\"}}",
        gSettings.on ? "true" : "false", gWish ? "true" : "false", gPublished ? "true" : "false", gEligible ? "true" : "false",
        gWeaponOut ? "true" : "false", gOverride ? (*gOverride ? "\"left\"" : "\"right\"") : "null", gTotal.draws, gTotal.passes,
        gTotal.backs, gTotal.drawsNothing, gStatus, gLastEvent);
}

void LogStats() {
    log::Info("    gun hand: {}; draws {}, passes {}, back {}, draws with nothing {}", gStatus, gPeriod.draws, gPeriod.passes, gPeriod.backs,
        gPeriod.drawsNothing);
    gPeriod = {};
}

void Shutdown(Link const& link) {
    if (link.setGunHand != nullptr) {
        link.setGunHand(0);
    }
    gMachine.Reset();
    gOverride.reset();
    gWish = false;
}

} // namespace mevr::game::gun_hand
