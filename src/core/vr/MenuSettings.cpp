// SPDX-License-Identifier: MIT
#include "core/vr/MenuSettings.hpp"

#include "core/I18n.hpp"
#include "core/Ini.hpp"
#include "core/vr/CheekyNeuralRendering.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <format>

namespace mevr::vr::menu_settings {
namespace {

std::string Signed(float value, int decimals, char const* unit) {
    // No "-0" and no "+0": zero reads plain.
    float const rounded = std::round(value * std::pow(10.0f, static_cast<float>(decimals))) / std::pow(10.0f, static_cast<float>(decimals));
    std::string const number = std::format("{:.{}f}", std::fabs(rounded), decimals);
    char const* sign = rounded > 0.0f ? "+" : rounded < 0.0f ? "-" : "";
    return std::string(sign) + number + unit;
}

std::string Plain(float value, int decimals, char const* unit) {
    float const rounded = std::round(value * std::pow(10.0f, static_cast<float>(decimals))) / std::pow(10.0f, static_cast<float>(decimals));
    return std::format("{:.{}f}", rounded == 0.0f ? 0.0f : rounded, decimals) + unit;
}

std::string Lower(std::string_view text) {
    std::string out;
    for (char const c : text) {
        out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    }
    return out;
}

std::string Upper(std::string_view text) {
    std::string out;
    for (char const c : text) {
        out.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(c))));
    }
    return out;
}

std::string Trim(std::string_view text) {
    std::size_t begin = 0;
    std::size_t end = text.size();
    while (begin < end && std::isspace(static_cast<unsigned char>(text[begin]))) {
        ++begin;
    }
    while (end > begin && std::isspace(static_cast<unsigned char>(text[end - 1]))) {
        --end;
    }
    return std::string(text.substr(begin, end - begin));
}

} // namespace

std::string FormatValue(Format format, float value) {
    if (!std::isfinite(value)) {
        return "?";
    }
    switch (format) {
    case Format::None: return Plain(value, 2, "");
    case Format::SignedPercent: return Signed(value, 0, "%");
    case Format::Percent: return Plain(value, 0, "%");
    case Format::SignedDegrees: return Signed(value, 0, "\xC2\xB0");
    case Format::Degrees: return Plain(value, 0, "\xC2\xB0");
    case Format::DegreesOrNever: return std::lround(value) <= 0 ? std::string("Never") : Plain(value, 0, "\xC2\xB0");
    case Format::DegreesPerSec: return Plain(value, 0, "\xC2\xB0/s");
    case Format::Fixed1: return Plain(value, 1, "");
    case Format::Fixed2: return Plain(value, 2, "");
    case Format::Fixed3: return Plain(value, 3, "");
    case Format::SignedFixed3: return Signed(value, 3, "");
    case Format::Times1: return Plain(value, 1, "\xC3\x97");
    case Format::Times2: return Plain(value, 2, "\xC3\x97");
    case Format::Meters1: return Plain(value, 1, " m");
    case Format::Meters2: return Plain(value, 2, " m");
    case Format::SignedMeters2: return Signed(value, 2, " m");
    case Format::Signed0: return Signed(value, 0, "");
    case Format::Centimeters1: return Plain(value, 1, " cm");
    case Format::SignedCentimeters1: return Signed(value * 100.0f, 1, " cm");
    case Format::SignedDecibels: return Signed(value, 0, " dB");
    }
    return Plain(value, 2, "");
}

std::vector<Field> const& Schema() {
    using F = Format;
    static std::vector<Field> const fields = [] {
        std::vector<Field> schema{
        // The menu's own state.
        {"section", Type::Choice, 0, "comfort", 0, 1, F::None, true},
        {"advtab", Type::Choice, 0, "tracking", 0, 1, F::None, true},
        {"fine", Type::Flag, 0, "", 0, 1, F::None, true},
        {"reset_armed", Type::Flag, 0, "", 0, 1, F::None, true},
        {"comparing", Type::Flag, 0, "", 0, 1, F::None, true},
        {"first_run", Type::Flag, 0, "", 0, 1, F::None, true},  // opened by itself on the controller guide (MainMenu's first run)
        // Mass Effect 2's host (research/le2-menus.md): the document greys out the rows ME2 doesn't have yet. 0 on LE1.
        {"le2", Type::Flag, 0, "", 0, 1, F::None, true},
        {"le3", Type::Flag, 0, "", 0, 1, F::None, true},
        // The renderer has no 3D cinema screen (renderer::Caps::cineScreen false): the menu offers the flat screen only. 0 on
        // every game's renderer since ME3's got it (2026-11-18).
        {"cine_flat_only", Type::Flag, 0, "", 0, 1, F::None, true},
        {"game_title", Type::Text, 0, "Mass Effect 1", 0, 0, F::None, true},
        // The top bar's Leave (ME2 and ME3, research/28 "Leave"): shown while the mod says LeaveWorld would act. 0 on LE1.
        {"can_leave", Type::Flag, 0, "", 0, 1, F::None, true},
        // The top bar.
        {"chip_headset", Type::Text, 0, "Headset not started"},
        {"chip_controllers", Type::Text, 0, "No controllers"},
        {"chip_calibrated", Type::Text, 0, "Not calibrated"},
        {"calibrated", Type::Flag, 0},
        // Comfort.
        {"turn", Type::Choice, 0, "smooth"},
        {"snap", Type::Choice, 0, "45"},
        {"vignette", Type::Flag, 0},
        {"vignette_strength", Type::Number, 60, "", 10, 100, F::Percent},
        {"vignette_when", Type::Choice, 0, "turn"},
        {"walk", Type::Choice, 0, "head"},
        {"crouch", Type::Flag, 1},
        // [Comfort] screenShake (0, 0.3, 1) and viewShake (game/CameraShake, research/71).
        {"screen_shake", Type::Choice, 0, "off"},
        {"view_shake", Type::Flag, 0},
        {"pause", Type::Flag, 1},
        {"language", Type::Choice, 0, "auto"},  // [Menu] language (core/I18n)
        // Comfort: conversations and cutscenes (research/52), each in VR (Halcyon's), on the 3D cinema screen, or the flat screen.
        {"cine_convo", Type::Choice, 0, "screen"},
        {"cine_cut", Type::Choice, 0, "screen"},
        {"cine_width", Type::Number, 2.9f, "", 1.5f, 8, F::Meters1},
        {"cine_distance", Type::Number, 3.5f, "", 1, 6, F::Meters1},
        {"cine_depth", Type::Number, 100, "", 0, 150, F::Percent},
        // The first-person dialogue wheel's size (the owner's tester, 2026-12-20: "too large"): of 0.40 m, [Cinematics] wheelWidthM.
        {"cine_wheel_size", Type::Number, 100, "", 40, 150, F::Percent},
        {"wrist_screen", Type::Choice, 0, "wrist"},  // the hacking screen: "wrist" (projected from it) or "room" (research/53)
        {"wrist_width", Type::Number, 0.7f, "", 0.4f, 1.0f, F::Meters2},  // [WorldUi] wristMenuWidthM (research/57)
        {"world_ui", Type::Flag, 1},     // [WorldUi] on: the game's screens in the room (research/53)
        {"galaxy_holo", Type::Flag, 1},  // [Galaxy] hologram: the galaxy map as a hologram over the CIC's table (research/51)
        // Controls.
        {"grip_holds", Type::Flag, 1},
        {"holsters", Type::Flag, 1},
        {"holster_buzz", Type::Number, 50, "", 0, 100, F::Percent},
        {"left_trigger", Type::Choice, 0, "lb"},
        {"throwables", Type::Flag, 1},
        {"recoil_buzz", Type::Number, 50, "", 0, 100, F::Percent},
        {"aim_assist", Type::Flag, 0},
        {"biotic_god", Type::Flag, 0},     // [BioticGod] on: "I am a biotic god" mode (research/120; off by default)
        {"explore_stance", Type::Flag, 0},  // [Hands] exploreStance (research/38 A; off by default since 2026-10-25)
        {"constant_eye", Type::Flag, 1},    // [Hands] constantEye (B, the host)
        {"eye_test", Type::Choice, 0, "today"},  // [Hands] eyeTest: the sequels' first-person eye, a headset A/B (the host)
        {"draw_rate", Type::Number, 6, "", 1, 10, F::Times1},  // [Hands] drawRate (D)
        {"gun_kick", Type::Flag, 1},       // [Hands] gunKick (research/24 section 8)
        // The weapon sight picture (research/126): [Controls] sightPicture, and the fixed grip's Gun angle per controller type
        // ([ManualCalibration.<key>] gunPitchDeg, positive raises the barrel).
        {"sight_picture", Type::Choice, 0, "fixed"},
        {"gun_angle", Type::Number, 0, "", -25, 25, F::SignedDegrees},
        {"gun_angle_ready", Type::Flag, 0},
        {"gun_angle_note", Type::Text, 0, ""},
        {"gun_from_pistol_ok", Type::Flag, 0},
        {"gun_from_pistol_note", Type::Text, 0, ""},
        {"fingers", Type::Flag, 1},        // [Hands] fingers (research/43)
        {"vent", Type::Flag, 1},           // [Vent] enabled (research/45)
        {"mako_controls", Type::Flag, 1},  // [Mako] controls: the lever and the stick (research/46)
        {"hh_cockpit", Type::Flag, 1},
        {"hh_display", Type::Flag, 1},
        {"hh_hotas", Type::Flag, 1},
        {"hh_eye", Type::Number, 0, "", -.5f, .5f, F::SignedCentimeters1},
        {"hh_grab", Type::Number, 10, "", 2, 100, F::Centimeters1},
        {"hh_travel", Type::Number, 5.5f, "", 3, 60, F::Centimeters1},
        {"hh_tilt", Type::Number, 20, "", 5, 60, F::Degrees},
        {"hh_dead", Type::Number, 4, "", 0, 30, F::Degrees},
        {"cockpit", Type::Flag, 1},        // [Cockpit] enabled (research/47)
        {"hair_physics", Type::Flag, 1},   // [Hair] on: hair and soft tissue move (docs/trilogy-hair-plan.md)
        {"body_jiggle", Type::Flag, 1},    // [Hair] jiggle: the female bodies' soft tissue (section 12)
        {"club_boost", Type::Flag, 1},     // [Hair] clubJiggle > 1 or clubSize: the clubs' dancers (section 12)
        {"mako_seat", Type::Choice, 0, "top"},
        {"mako_bottom_available", Type::Flag, 0, "", 0, 1, F::None, true},
        // The controller guide's texts (core/vr/MenuSettings GuideTexts; "<id>" the drawing's label, "<id>_how" the list's line).
        {"guide_lt", Type::Text, 0, ""},
        {"guide_lt_how", Type::Text, 0, ""},
        {"guide_lgrip", Type::Text, 0, ""},
        {"guide_lgrip_how", Type::Text, 0, ""},
        {"guide_lstick", Type::Text, 0, ""},
        {"guide_lstick_how", Type::Text, 0, ""},
        {"guide_x", Type::Text, 0, ""},
        {"guide_x_how", Type::Text, 0, ""},
        {"guide_y", Type::Text, 0, ""},
        {"guide_y_how", Type::Text, 0, ""},
        {"guide_menu", Type::Text, 0, ""},
        {"guide_menu_how", Type::Text, 0, ""},
        {"guide_rt", Type::Text, 0, ""},
        {"guide_rt_how", Type::Text, 0, ""},
        {"guide_rgrip", Type::Text, 0, ""},
        {"guide_rgrip_how", Type::Text, 0, ""},
        {"guide_rstick", Type::Text, 0, ""},
        {"guide_rstick_how", Type::Text, 0, ""},
        {"guide_a", Type::Text, 0, ""},
        {"guide_a_how", Type::Text, 0, ""},
        {"guide_b", Type::Text, 0, ""},
        {"guide_b_how", Type::Text, 0, ""},
        {"guide_grenade", Type::Text, 0, ""},
        {"guide_melee", Type::Text, 0, ""},
        {"guide_pick", Type::Text, 0, ""},
        {"guide_cast", Type::Text, 0, ""},
        {"guide_self", Type::Text, 0, ""},
        {"guide_biotics", Type::Text, 0, ""},
        // Body and calibration.
        {"play_position", Type::Choice, 0, "standing"},
        {"position_known", Type::Flag, 0},
        {"cal_running", Type::Flag, 0},
        {"manual_hand", Type::Choice, 0, "right", 0, 1, F::None, true},
        {"manual_expanded", Type::Flag, 0, "", 0, 1, F::None, true},
        {"manual_live", Type::Flag, 0, "", 0, 1, F::None, true},
        {"manual_markers", Type::Flag, 0, "", 0, 1, F::None, true},
        {"manual_live_left", Type::Flag, 0, "", 0, 1, F::None, true},
        {"manual_live_title", Type::Text, 0, "", 0, 1, F::None, true},
        {"manual_live_axis", Type::Text, 0, "", 0, 1, F::None, true},
        {"manual_live_value", Type::Text, 0, "", 0, 1, F::None, true},
        {"manual_live_controls", Type::Text, 0, "", 0, 1, F::None, true},
        {"manual_live_status", Type::Text, 0, "", 0, 1, F::None, true},
        {"manual_live_note", Type::Text, 0, "", 0, 1, F::None, true},
        {"manual_ready", Type::Flag, 0},
        {"manual_height", Type::Number, 0, "", -0.5f, 0.5f, F::SignedCentimeters1},
        {"manual_left_out", Type::Number, 0, "", -0.15f, 0.15f, F::SignedCentimeters1},
        {"manual_left_up", Type::Number, 0, "", -0.15f, 0.15f, F::SignedCentimeters1},
        {"manual_left_forward", Type::Number, 0, "", -0.15f, 0.15f, F::SignedCentimeters1},
        {"manual_left_pitch", Type::Number, 0, "", -45.0f, 45.0f, F::SignedDegrees},
        {"manual_left_yaw", Type::Number, 0, "", -45.0f, 45.0f, F::SignedDegrees},
        {"manual_left_roll", Type::Number, 0, "", -45.0f, 45.0f, F::SignedDegrees},
        {"manual_right_out", Type::Number, 0, "", -0.15f, 0.15f, F::SignedCentimeters1},
        {"manual_right_up", Type::Number, 0, "", -0.15f, 0.15f, F::SignedCentimeters1},
        {"manual_right_forward", Type::Number, 0, "", -0.15f, 0.15f, F::SignedCentimeters1},
        {"manual_right_pitch", Type::Number, 0, "", -45.0f, 45.0f, F::SignedDegrees},
        {"manual_right_yaw", Type::Number, 0, "", -45.0f, 45.0f, F::SignedDegrees},
        {"manual_right_roll", Type::Number, 0, "", -45.0f, 45.0f, F::SignedDegrees},
        {"cal_status", Type::Text, 0, "Not calibrated for these controllers yet"},
        {"cal_action", Type::Text, 0, "Start calibration"},
        {"t_stand", Type::Text, 0, "\xE2\x80\x93"},
        {"t_crouch", Type::Text, 0, "\xE2\x80\x93"},
        {"t_arm", Type::Text, 0, "\xE2\x80\x93"},
        {"t_eye", Type::Text, 0, "\xE2\x80\x93"},
        {"t_pistol", Type::Text, 0, "\xE2\x80\x93"},
        {"t_rifle", Type::Text, 0, "\xE2\x80\x93"},
        {"measure_msg", Type::Text, 0, ""},
        {"align_msg", Type::Text, 0, ""},
        {"trim_pitch", Type::Number, 0, "", -30, 30, F::SignedDegrees},
        {"trim_yaw", Type::Number, 0, "", -30, 30, F::SignedDegrees},
        {"trim_roll", Type::Number, 0, "", -30, 30, F::SignedDegrees},
        // Display.
        {"profile", Type::Choice, 0, "auto"},
        {"profile_info", Type::Text, 0, ""},
        {"c_brightness", Type::Number, 0, "", -20, 20, F::SignedPercent},
        {"c_contrast", Type::Number, 0, "", -20, 30, F::SignedPercent},
        {"c_saturation", Type::Number, 0, "", -30, 40, F::SignedPercent},
        {"c_midtones", Type::Number, 1, "", 0.7f, 1.3f, F::Fixed2},
        {"c_black", Type::Number, 0, "", -0.05f, 0.05f, F::SignedFixed3},
        {"quality", Type::Choice, 0, "performance"},
        {"quality_text", Type::Text, 0, "3072 \xC3\x97 3188"},
        {"quality_note", Type::Text, 0, "applies after a restart"},
        {"res_scale", Type::Number, 85, "", kHeadsetPercentMin, kHeadsetPercentMax, F::Percent},  // of the headset's eye size
        {"headset_known", Type::Flag, 0},
        {"headset_text", Type::Text, 0, "Your headset's own eye size, known once VR starts"},
        {"upscale", Type::Choice, 0, "fsr"},  // FSR 1 by default (2026-11-05): it acts only when the target is below the eye
        {"dlss_available", Type::Flag, 0},
        {"dlss_pending", Type::Flag, 0},
        {"dlss_confirm_restart", Type::Flag, 0},
        {"dlss_session", Type::Text, 0, ""},
        {"dlss_next", Type::Text, 0, ""},
        {"dlss_restart_note", Type::Text, 0, ""},
        {"dlss_ready", Type::Flag, 0},
        {"dlss_foveated", Type::Flag, 0},
        {"dlss_mode", Type::Choice, 0, "0"},
        {"dlss_quality", Type::Choice, 0, "0"},
        {"dlss_base", Type::Text, 0, ""},
        {"neural_ready", Type::Flag, 0},
        {"neural_mode", Type::Choice, 0, "off"},
        {"neural_status", Type::Text, 0, ""},
        {"neural_tuning_available", Type::Flag, 0},
        {"neural_tuning_open", Type::Flag, 0, "", 0, 1, F::None, true},
        {"afw_available", Type::Flag, 0},
        {"afw_pending", Type::Flag, 0},
        {"afw_blocked", Type::Flag, 0},
        {"afw_mode", Type::Choice, 0, "0"},
        {"afw_session", Type::Text, 0, ""},
        {"afw_conflict", Type::Text, 0, ""},
        {"afw_next", Type::Text, 0, ""},
        {"steamvr_runtime", Type::Flag, 0, "", 0, 1, Format::None, true},
        {"steamvr_smoothing", Type::Choice, 0, "steamvr"},
        {"steamvr_smoothing_note", Type::Text, 0, ""},
        {"steady_cine", Type::Flag, 1},
        // Display > Streamer desktop (the streamer view, research/49, 2026-12-12): [Spectator] enabled, view (full | wide | tight),
        // and stabilize (off | gentle | strong).
        {"streamer", Type::Flag, 0},
        {"streamer_view", Type::Choice, 0, "full"},
        {"streamer_stab", Type::Choice, 0, "gentle"},
        // Display's Performance row (core/vr/PerformanceModes, research/60): quality | balanced | performance | custom, what it
        // trades, what waits for a restart. Advanced > Performance's rows are the bundled levers one by one.
        {"perf_mode", Type::Choice, 0, "balanced"},
        {"perf_desc", Type::Text, 0, ""},
        {"perf_note", Type::Text, 0, ""},
        {"cull_px", Type::Choice, 0, "4"},                              // [Performance] minScreenRadiusPx
        {"grass", Type::Number, 50, "", 25, 100, F::Percent},         // [SystemSettings] FoliageDrawRadiusMultiplier x 100
        {"dyn_shadows", Type::Flag, 0},                                 // [SystemSettings] DynamicShadows
        {"ambient_occl", Type::Flag, 1},                                // [SystemSettings] AmbientOcclusion
        {"fsr_sharpness", Type::Number, 50, "", 0, 100, F::Percent},  // [Upscale] sharpness x 100 (0.5 since research/87)
        {"fsr_denoise", Type::Flag, 0},                                 // [Upscale] denoise (RCAS's FSR_RCAS_DENOISE)
        // Advanced > Performance's experiments (2026-12-06, the owner: for players to try; research/111 issue 7). No mode sets them.
        {"eye_edge", Type::Choice, 0, "2"},                             // [Performance] otherEyeWedge: 0 | 1 | 2 (ME1)
        {"view_shape", Type::Choice, 0, "own"},                         // [Performance] oneDrawWindow: own (0) | shared (1) (ME1)
        {"frame_wait", Type::Choice, 0, "auto"},                        // [Performance] earlyFrameWait: auto | 1 | 0
        // [Performance] heldVisibility + heldVisibilityFloor/SharePct (ME2, ME3; core/vr/HeldVisibility MenuChoice):
        // off | standard | strict.
        {"held_vis", Type::Choice, 0, "standard"},
        // HUD and sights.
        {"hud_distance", Type::Number, 1.5f, "", 1, 3, F::Meters1},
        {"hud_size", Type::Number, 100, "", 45, 155, F::Percent},  // of 1.3 m: Halcyon's hudPanelWidthM, 0.6 to 2 m
        {"panel_below", Type::Number, 0.25f, "", -0.3f, 0.6f, F::SignedMeters2},
        {"panel_follow", Type::Number, 70, "", 0, 120, F::DegreesOrNever},
        {"reticle", Type::Flag, 1},
        {"wrist_status", Type::Flag, 1},    // [Hud] wristStatus (research/41)
        {"gun_status", Type::Flag, 1},      // [Hud] gunStatus
        {"interact_label", Type::Flag, 1},  // [Interact] label (research/40)
        {"interact_label_size", Type::Number, 100, "", 30, 150, F::Percent},  // of 6 deg: [Interact] labelHeightDeg, 1.8 to 9 deg
        {"sight_pistol", Type::Choice, 0, "dot"},
        {"sight_shotgun", Type::Choice, 0, "dot"},
        {"sight_rifle", Type::Choice, 0, "dot"},  // the assault rifle's (scope: its own, 1.5x)
        {"sight_sniper", Type::Choice, 0, "scope"},
        {"sight_assist", Type::Flag, 1},
        {"sight_converge", Type::Flag, 1},
        {"scope_grade", Type::Flag, 1},  // [Sights] scopeCapturePost (research/39)
        // Advanced: Halcyon's renderer.
        {"recenter_key", Type::Flag, 1},
        {"look_speed", Type::Number, 1, "", 0.25f, 2, F::Times2},
        {"look_smooth", Type::Number, 0.4f, "", 0, 0.9f, F::Fixed2},
        {"flat_menus", Type::Flag, 1},
        {"flat_galaxy", Type::Flag, 1},
        {"fp_on", Type::Flag, 0},
        {"fp_hide_head", Type::Flag, 1},
        {"fp_back", Type::Number, 0, "", -2, 2, F::SignedMeters2},
        {"fp_right", Type::Number, 0, "", -1, 1, F::SignedMeters2},
        {"fp_up", Type::Number, 0, "", -1, 1, F::SignedMeters2},
        {"lean", Type::Flag, 1},
        {"flat_size", Type::Number, 2.35f, "", 1, 3.5f, F::Meters2},
        {"fov_fill", Type::Flag, 1},
        {"vr_mode", Type::Choice, 0, "stereo"},
        {"mode_note", Type::Text, 0, ""},
        {"life_size", Type::Flag, 1},
        {"extra_depth", Type::Number, 1, "", 0.5f, 2, F::Times2},
        {"eye_frustum", Type::Flag, 1},
        {"eye_distance", Type::Number, 6.8f, "", 1, 16, F::Centimeters1},  // twice Halcyon's sfr2HalfEyeUU (game cm at life size)
        {"convergence", Type::Number, 0.012f, "", -0.02f, 0.05f, F::Fixed3},
        {"swap_eyes", Type::Flag, 1},
        {"quest_fov", Type::Flag, 1},
        {"dof", Type::Flag, 1},
        {"cine_ui_screen_depth", Type::Flag, 0},  // [Cinematics] uiAtScreenDepth
        {"mirror", Type::Choice, 0, "smooth"},  // the deploy's mirrorPresentEvery = 2
        // Advanced > Game UI: Halcyon's size and place of the conversation wheel's and the mission overlays' movies (its HUD
        // tab's sliders), as a percentage of its tuned size and a nudge in the movie's pixels from its tuned place (up +).
        {"g_convo", Type::Flag, 1},
        {"convo_size", Type::Number, 100, "", 40, 250, F::Percent},
        {"convo_x", Type::Number, 0, "", -600, 600, F::Signed0},
        {"convo_y", Type::Number, 0, "", -600, 600, F::Signed0},
        {"g_designer", Type::Flag, 1},
        {"designer_size", Type::Number, 100, "", 40, 250, F::Percent},
        {"designer_x", Type::Number, 0, "", -900, 900, F::Signed0},
        {"designer_y", Type::Number, 0, "", -900, 900, F::Signed0},
        {"prof_active", Type::Choice, 0, "0"},
        {"prof0_name", Type::Text, 0, "Default"},
        {"prof1_name", Type::Text, 0, "Custom 1"},
        {"prof2_name", Type::Text, 0, "Custom 2"},
        {"prof3_name", Type::Text, 0, "Custom 3"},
        {"prof_msg", Type::Text, 0, ""},
        {"recording", Type::Flag, 0},
        {"diag_msg", Type::Text, 0, ""},
        {"perf_msg", Type::Text, 0, ""},
        {"content_installed", Type::Text, 0, ""},  // Display > Optional content (research/33)
        {"content_msg", Type::Text, 0, ""},
        // Report a problem (Diagnostics, research/33 section 8): what happened to the last request, the crash offer, and
        // what the zip should also hold (the menu's own choices, sent with the request).
        {"report_msg", Type::Text, 0, ""},
        {"crash_offer", Type::Flag, 0},
        {"report_snapshot", Type::Flag, 0, "", 0, 1, F::None, true},
        {"report_perf", Type::Flag, 0, "", 0, 1, F::None, true},
        // The top bar's Report a bug page (research/100): the spoken description, the recognizer's state, what goes with it.
        {"bug_text", Type::Text, 0, ""},
        {"bug_listening", Type::Flag, 0},
        {"bug_finishing", Type::Flag, 0},
        {"bug_voice", Type::Flag, 0},
        {"bug_level", Type::Number, 0, "", 0, 100},
        {"bug_msg", Type::Text, 0, ""},
        {"bug_snapshot", Type::Flag, 1, "", 0, 1, F::None, true},
        {"bug_recent", Type::Flag, 1, "", 0, 1, F::None, true},
        {"bug_can_send", Type::Flag, 0},    // the report relay is set (research/101): Send beside Save
        {"bug_accepted", Type::Flag, 0},    // [Report] sendAccepted: no consent line before Send
        {"bug_send_armed", Type::Flag, 0},  // the consent line shows; Send again sends
        {"bug_local", Type::Flag, 0},       // development mode ([Report] mode = local): Send keeps it for the agents
        // The headset tour (research/113, plugin/HeadsetTour): the stop tools/headset-tour.ps1 shows, while one runs. Read only.
        {"tour_on", Type::Flag, 0, "", 0, 1, F::None, true},        // a fresh stop.json: the rail's Tour and its section
        {"tour_answered", Type::Flag, 0, "", 0, 1, F::None, true},  // this stop's answer is written; the next one is on its way
        {"tour_report", Type::Flag, 0, "", 0, 1, F::None, true},    // Problem pressed: the next Send or Save carries the stop's tag
        {"tour_progress", Type::Text, 0, ""},
        {"tour_title", Type::Text, 0, ""},
        {"tour_game", Type::Text, 0, ""},
        {"tour_check", Type::Text, 0, ""},
        {"tour_how", Type::Text, 0, ""},
        {"tour_state", Type::Text, 0, ""},
        {"tour_tag", Type::Text, 0, ""},
        {"tour_msg", Type::Text, 0, ""},
        // Status and per-machine texts (2026-10-26).
        {"save_msg", Type::Text, 0, ""},            // the top bar: the settings file couldn't be written
        {"update_msg", Type::Text, 0, ""},          // the rail and About: a newer release (MEVR Setup's update-check.json)
        {"throwables_note", Type::Text, 0, ""},     // grenades and melee set apart in the file
        {"recenter_key_desc", Type::Text, 0, "R on the keyboard recenters (the right stick's double-click works either way)"},
        {"classic_desc", Type::Text, 0, "The original MELE-VR settings menu, with expert settings these pages don't have (also: Ctrl + "
                                        "the menu key)"},
        {"about_build", Type::Text, 0, ""},  // Diagnostics > About: version and commit (AboutBuild)
        // The menu key's name on this keyboard layout (\ in our deploy, ^ on a German one): the controller guide names the
        // both-sticks hold first and this second (the owner, 2026-11-14).
        {"menu_key", Type::Text, 0, "\\"},
        // Voice (research/54 "The menu's Voice page"): [Voice] in <GAME>MEVR.ini and the host's recognizer (plugin/Voice).
        {"voice_on", Type::Flag, 1},                                 // [Voice] enabled
        {"voice_status", Type::Text, 0, ""},                         // VoiceStatusText
        {"voice_ready", Type::Flag, 0},                              // the recognizer is ready (the status line's colour)
        {"voice_level", Type::Number, 0, "", 0, 100, F::Percent},    // the bar (VoiceMeterPercent), set by MainMenu each frame
        {"voice_heard", Type::Flag, 0},                              // the bar went past kVoiceHeardPercent in the last 1.5 s
        {"mic", Type::Choice, 0, "default"},                         // "default", "0".."7", or "missing"
        {"mic_count", Type::Number, 0, "", 0, kMicSlots},
        {"mic0", Type::Text, 0, ""},
        {"mic1", Type::Text, 0, ""},
        {"mic2", Type::Text, 0, ""},
        {"mic3", Type::Text, 0, ""},
        {"mic4", Type::Text, 0, ""},
        {"mic5", Type::Text, 0, ""},
        {"mic6", Type::Text, 0, ""},
        {"mic7", Type::Text, 0, ""},
        {"mic_default", Type::Text, 0, "Windows' default communications microphone"},
        {"mic_missing", Type::Text, 0, ""},                          // [Voice] device when no listed device holds it
        {"mic_note", Type::Text, 0, ""},                             // why there's no list
        {"voice_model", Type::Choice, 0, "tiny"},                    // [Voice] model
        {"voice_key", Type::Text, 0, "(none)"},                      // [Voice] key by name
        {"voice_key_wait", Type::Flag, 0},                           // waiting for the key to press
        {"ear_cue", Type::Number, 40, "", 0, 100, F::Percent},       // [Voice] earCueStrength x 100 (the mod's)
        // Thespian mode (research/70): the mod's, live.
        {"thespian_on", Type::Flag, 0},                              // [Thespian] on
        {"thespian_strictness", Type::Choice, 0, "performer"},       // [Thespian] strictness = relaxed | performer | method
        {"thespian_hand", Type::Choice, 0, "voice"},                 // [Thespian] handPick = voice | silent
        // Sound (research/69 A3): [Audio] in <GAME>MEVR.ini. spatial and gainDb are the host's, read once when the game starts
        // (plugin/OpenAlSoft); overheard and gun the mod's, live (game/SoundPlace).
        {"audio_spatial", Type::Choice, 0, "hrtf"},                                                       // [Audio] spatial
        {"audio_gain", Type::Number, kAudioGainDefaultDb, "", kAudioGainMinDb, kAudioGainMaxDb, F::SignedDecibels},  // [Audio] gainDb
        {"audio_now", Type::Text, 0, ""},                            // what the game's audio runs on now (openal_soft::Describe)
        {"audio_note", Type::Text, 0, "Applies when the game next starts"},  // AudioNote
        {"audio_overheard", Type::Flag, 1},                          // [Audio] overheard: people near the player from where they stand
        {"audio_gun", Type::Flag, 1},                                // [Audio] gun: the player's gun from the gun
        };
        for (auto const& control : cheeky_nr::kControls) schema.push_back(control.field);
        return schema;
    }();
    return fields;
}

Field const* Find(std::string_view key) {
    for (Field const& field : Schema()) {
        if (key == field.key) {
            return &field;
        }
    }
    return nullptr;
}

float Clamp(Field const& field, float value) {
    if (!std::isfinite(value)) {
        return field.number;
    }
    if (field.type == Type::Flag) {
        return value != 0.0f ? 1.0f : 0.0f;
    }
    if (field.type != Type::Number) {
        return value;
    }
    return std::clamp(value, std::min(field.min, field.max), std::max(field.min, field.max));
}

std::vector<QualityTier> const& QualityTiers() {
    static std::vector<QualityTier> const tiers = {
        {"low", 2048}, {"performance", 3072}, {"balanced", 4096}, {"sharp", 5120}, {"max", 6144}};
    return tiers;
}

char const* QualityFor(int width) {
    char const* best = QualityTiers().front().key;
    int bestDistance = 1 << 30;
    for (QualityTier const& tier : QualityTiers()) {
        int const distance = std::abs(tier.width - width);
        if (distance < bestDistance) {
            bestDistance = distance;
            best = tier.key;
        }
    }
    return best;
}

int QualityWidth(std::string_view key) {
    for (QualityTier const& tier : QualityTiers()) {
        if (key == tier.key) {
            return tier.width;
        }
    }
    return 0;
}

int EyeHeight(int width) {
    if (width < 2) {
        return 2;
    }
    int h = static_cast<int>(static_cast<float>(width) / 0.964f + 0.5f);
    if ((h & 1) != 0) {
        ++h;
    }
    return h;
}

std::string QualityText(int width) {
    return SizeText(width, EyeHeight(width));
}

std::string SizeText(int width, int height) {
    return std::format("{} \xC3\x97 {}", width, height);
}

std::vector<HeadsetChoice> const& HeadsetChoices() {
    static std::vector<HeadsetChoice> const choices = [] {
        std::vector<HeadsetChoice> out{{"headset", 1.0f}};
        for (int p = kHeadsetPercentMin; p <= kHeadsetPercentMax; p += kHeadsetPercentStep) {
            if (p != 100) {
                out.push_back({std::format("headset{}", p), static_cast<float>(p) / 100.0f});
            }
        }
        return out;
    }();
    return choices;
}

float HeadsetScale(std::string_view key) {
    if (key == "headset") {
        return 1.0f;
    }
    if (!key.starts_with("headset") || key.size() < 9 || key.size() > 10) {
        return 0.0f;
    }
    int percent = 0;
    for (char const ch : key.substr(7)) {
        if (ch < '0' || ch > '9') {
            return 0.0f;
        }
        percent = percent * 10 + (ch - '0');
    }
    if (percent < kHeadsetPercentMin || percent > kHeadsetPercentMax || percent == 100) {
        return 0.0f;
    }
    return static_cast<float>(percent) / 100.0f;
}

std::string HeadsetKey(float percent) {
    if (!std::isfinite(percent)) {
        percent = 100.0f;
    }
    float const clamped = std::clamp(percent, static_cast<float>(kHeadsetPercentMin), static_cast<float>(kHeadsetPercentMax));
    int const p = kHeadsetPercentStep * static_cast<int>(std::lround(clamped / kHeadsetPercentStep));
    return p == 100 ? std::string("headset") : std::format("headset{}", p);
}

float HeadsetPercent(std::string_view key, int side, int recommendedSide) {
    if (float const scale = HeadsetScale(key); scale > 0.0f) {
        return std::round(scale * 100.0f);
    }
    if (side <= 0 || recommendedSide <= 0) {
        return 100.0f;
    }
    std::string const nearest = HeadsetKey(100.0f * static_cast<float>(side) / static_cast<float>(recommendedSide));
    return std::round(HeadsetScale(nearest) * 100.0f);
}

int RoundEven(float value) {
    if (!std::isfinite(value) || value < 2.0f) {
        return 2;
    }
    return 2 * static_cast<int>(std::lround(value * 0.5f));
}

Size HeadsetSize(std::string_view key, int recommendedWidth, int recommendedHeight) {
    if (recommendedWidth <= 0 || recommendedHeight <= 0) {
        return {};
    }
    if (key == "dlss-dlaa") {
        return {recommendedWidth, recommendedHeight};
    }
    // Balanced: NVIDIA's 58% per axis. Ultra Quality: 77% (1 / 1.3, research/78 "Ultra Quality").
    float const divisor = key == "dlss-quality" ? 1.5f : key == "dlss-balanced" ? 1.0f / 0.58f : key == "dlss-performance" ? 2.0f
        : key == "dlss-ultra" ? 3.0f : key == "dlss-ultraquality" ? 1.3f : 0.0f;
    if (divisor > 0.0f) {
        return {RoundEven(recommendedWidth / divisor), RoundEven(recommendedHeight / divisor)};
    }
    float const scale = HeadsetScale(key);
    if (scale <= 0.0f) {
        return {};
    }
    if (scale == 1.0f) {
        return {recommendedWidth, recommendedHeight};  // the runtime's size exactly, even or not
    }
    return {RoundEven(static_cast<float>(recommendedWidth) * scale), RoundEven(static_cast<float>(recommendedHeight) * scale)};
}

std::string ResolutionChoice(int resX, int resY, int recommendedWidth, int recommendedHeight) {
    for (HeadsetChoice const& choice : HeadsetChoices()) {
        Size const size = HeadsetSize(choice.key, recommendedWidth, recommendedHeight);
        if (size.width > 0 && size == Size{resX, resY}) {
            return choice.key;
        }
    }
    for (QualityTier const& tier : QualityTiers()) {
        if (tier.width == resX) {
            return tier.key;
        }
    }
    return "";
}

Size FirstStartSize(bool wanted, bool alreadySet, Size current, int recommendedWidth, int recommendedHeight) {
    if (!wanted || alreadySet) {
        return {};
    }
    // 0.85 of it (the owner, 2026-11-05: the dev settings are the defaults; theirs was 0.83), which FSR, on by default,
    // scales up to the eye.
    Size const size = HeadsetSize("headset85", recommendedWidth, recommendedHeight);
    if (size.width <= 0 || size.height <= 0 || size == current) {
        return {};
    }
    return size;
}

std::string HeadsetSizesText(int recommendedWidth, int recommendedHeight) {
    if (recommendedWidth <= 0 || recommendedHeight <= 0) {
        return "Your headset's own eye size, known once VR starts";
    }
    return std::format("100% is your headset's own eye size, {}", SizeText(recommendedWidth, recommendedHeight));
}

std::string UpscaleChoice(std::string_view method) {
    // As core/vr/Upscale's Parse (kept apart: the menu library doesn't link the upscale).
    std::string const m = Lower(Trim(method));
    return m == "fsr" || m == "fsr1" || m == "easu" || m == "on" || m == "1" ? "fsr" : "off";
}

std::string SightKind(std::string_view value, std::string_view fallback) {
    std::string const text = Lower(Trim(value));
    std::string const kind = text.substr(0, text.find(' '));
    if (kind == "none" || kind == "dot" || kind == "holo" || kind == "scope") {
        return kind;
    }
    return std::string(fallback);
}

std::string SightValue(std::string_view kind, std::string_view previous, float fallbackZoom) {
    if (kind != "scope") {
        return std::string(kind);
    }
    std::string const text = Lower(Trim(previous));
    float zoom = fallbackZoom >= 1.0f && fallbackZoom <= 12.0f ? fallbackZoom : fallbackZoom == 0.0f ? 0.0f : 4.0f;
    if (text.rfind("scope", 0) == 0 && text.size() > 5) {
        std::string const rest = Trim(std::string_view(text).substr(5));
        if (rest == "auto" || rest == "game") {
            return "scope auto";  // the held weapon's own (research/21 section 16)
        }
        float const parsed = static_cast<float>(ini::Number(rest).value_or(0.0));
        if (parsed >= 1.0f && parsed <= 12.0f) {
            zoom = parsed;
        }
    }
    if (zoom == 0.0f) {
        return "scope auto";
    }
    return std::format("scope {}", Plain(zoom, zoom == std::floor(zoom) ? 0 : 1, ""));
}

std::string MirrorChoice(int presentEvery) {
    return presentEvery <= 1 ? "every" : presentEvery == 2 ? "smooth" : "normal";
}

int MirrorPresentEvery(std::string_view choice) {
    return choice == "every" ? 1 : choice == "smooth" ? 2 : 8;
}

std::string SnapChoice(float degrees) {
    if (!std::isfinite(degrees)) {
        return "45";
    }
    return degrees < 37.5f ? "30" : degrees < 52.5f ? "45" : "60";
}

std::string TurnChoice(std::string_view value) {
    return Lower(Trim(value)) == "snap" ? "snap" : "smooth";
}

float ColourPercent(float value) {
    return std::round((value - 1.0f) * 100.0f);
}

float ColourFromPercent(float percent) {
    return 1.0f + percent / 100.0f;
}

std::string HeadsetLabel(std::string_view runtimeName, std::string_view systemName) {
    std::string system = Trim(systemName);
    if (system.empty()) {
        return {};
    }
    std::string const lower = Lower(system);
    if (std::size_t const colon = lower.find(" : "); lower.rfind("steamvr", 0) == 0 && colon != std::string::npos) {
        std::string const driver = Trim(std::string_view(lower).substr(colon + 3));
        struct Known {
            char const* driver;
            char const* name;
        };
        static constexpr Known kKnown[] = {{"playstation_vr2", "PlayStation VR2"}, {"oculus", "Meta Quest"},
            {"vrlink", "Quest (Steam Link)"}, {"lighthouse", "Index / Vive"}, {"holographic", "Windows Mixed Reality"},
            {"pico", "Pico"}, {"virtual_desktop", "Virtual Desktop"}};
        system.clear();
        for (Known const& k : kKnown) {
            if (driver == k.driver) {
                system = k.name;
            }
        }
        if (system.empty()) {
            bool start = true;
            for (char const c : driver) {
                system.push_back(c == '_' ? ' ' : start ? static_cast<char>(std::toupper(static_cast<unsigned char>(c))) : c);
                start = c == '_';
            }
        }
    }
    std::string const runtime = Lower(Trim(runtimeName));
    char const* via = runtime.find("steamvr") != std::string::npos      ? "SteamVR"
                    : runtime.find("oculus") != std::string::npos ||
                          runtime.find("meta") != std::string::npos      ? "Link"
                    : runtime.find("virtualdesktop") != std::string::npos ? "Virtual Desktop"
                    : runtime.find("vdxr") != std::string::npos           ? "Virtual Desktop"
                                                                          : "";
    return *via != '\0' ? system + " \xC2\xB7 " + via : system;
}

std::string ControllersLabel(std::string_view calibrationLabel) {
    std::string label = Trim(calibrationLabel);
    if (std::size_t const bracket = label.find(" ("); bracket != std::string::npos) {
        label.resize(bracket);
    }
    return label;
}

std::vector<std::pair<std::string, std::string>> GuideTexts(GuideInput const& in) {
    using i18n::Tr;
    using i18n::TrF;
    // Every sentence is looked up whole (core/I18n): a translator sees full sentences, and the few phrases put into one
    // ("Walk toward {0}.") are named by their placeholder.
    std::vector<std::pair<std::string, std::string>> out;
    auto put = [&out](char const* id, std::string label, std::string how) {
        out.emplace_back(std::string("guide_") + id, std::move(label));
        out.emplace_back(std::string("guide_") + id + "_how", std::move(how));
    };
    // Where the powers are (the game's RB: hold = the power wheel, tap = the power mapped in it). The right grip is RB
    // unless it holds the gun (holsters with gripHolds); then [Holsters] powerWheel names the control that is.
    bool const gripIsRb = !(in.holsters && in.gripHolds);
    std::string const power = gripIsRb ? std::string("grip") : Lower(Trim(in.powerWheel));
    std::string const powersLine = Tr("Powers: hold for the power wheel, tap for the power you mapped in it.");
    bool const grenadeRight = in.grenades && Lower(Trim(in.grenadeHands)) != "left";
    bool const grenadeLeft = in.grenades && (Lower(Trim(in.grenadeHands)) == "left" || Lower(Trim(in.grenadeHands)) == "both");
    std::string const lt = Lower(Trim(in.leftTrigger));
    // With the Biotics tile equipped, a pull with the hand off the gun is the biotics' focus (research/88); on the foregrip the
    // wheel's, as always.
    std::string const bioticsLt = in.handWheel && in.castLock && (in.biotics || in.tech) && in.bioticTrigger
        ? " " + (in.biotics && in.tech ? Tr("With Biotics or Tech equipped and your hand off the gun, hold it to cast by gesture; on "
                                            "the gun's foregrip it stays the wheel.")
                 : in.tech ? Tr("With Tech equipped and your hand off the gun, hold it to cast tech by gesture; on the gun's foregrip it "
                                "stays the wheel.")
                           : Tr("With Biotics equipped and your hand off the gun, hold it to cast biotics; on the gun's foregrip it "
                                "stays the wheel."))
        : std::string();

    // ---- The left controller ----
    if (lt == "lt") {
        put("lt", Tr("Aim"), Tr("The game's aim button: steadier, zoomed fire. Aimed fire also comes from holding the gun at your "
                                "cheek with both hands."));
    } else if (lt == "lb" && in.le2) {
        // The sequels: the trigger is the game's own button (game/SquadWeapons, 2026-11-18: always the game's own wheel).
        put("lt", Tr("Weapon wheel"), Tr("Hold for the game's weapon wheel at your hand: your weapons and your squad's.") + bioticsLt);
    } else if (lt == "lb" && in.squad) {
        put("lt", Tr("Weapon wheel"), Tr("Pull to open the weapon wheel at your hand. Point at a squadmate to arm them; the right "
                                         "stick picks a weapon; let go to choose it.") + bioticsLt);
    } else if (lt == "lb") {
        put("lt", Tr("Weapon wheel"), Tr("Hold for the game's weapon wheel; tap to switch to your other weapon.") + bioticsLt);
    } else {
        put("lt", Tr("Nothing"), Tr("Off (Controls > Left trigger). Aimed fire comes from holding the gun at your cheek with both hands."));
    }
    put("lgrip", in.vent ? Tr("Two-handed grip, vent") : Tr("Two-handed grip"),
        Tr("With your hand on the gun: hold it with both hands; at your cheek that is aimed fire.") +
            (in.vent ? " " + Tr("On a hot gun, squeeze just ahead of your right hand and rack it back to vent the heat.") : std::string()) +
            (grenadeLeft ? " " + Tr("At the left of your chest: take a grenade.") : std::string()));
    std::string const walk = in.walk == "hand" ? Tr("Walk toward where your left hand points.")
                           : in.walk == "body" ? Tr("Walk toward where Shepard faces.")
                                               : Tr("Walk toward where you look.");
    if (in.le2) {
        put("lstick", Tr("Walk"), walk + (!in.seated && in.physicalCrouch ? " " + Tr("Lower your head to crouch.") : std::string()));
    } else {
        put("lstick", Tr("Walk, click: crouch"),
            walk + " " + (in.seated ? Tr("Click to crouch or stand. Seated play: lowering your head never crouches Shepard.")
                          : in.physicalCrouch ? Tr("Click to crouch or stand; or just crouch for real.")
                                              : Tr("Click to crouch or stand.")));
    }
    if (in.handWheel) {
        put("x", Tr("Power wheel"), Tr("Hold for your powers around your left hand: move the hand toward one and let go of X to "
                                       "equip it (a tap keeps the wheel open).") +
                                        " " + Tr("X is only the power wheel on foot, for taps and holds."));
    } else if (power == "x") {
        put("x", Tr("Powers"), powersLine);
    } else if (in.grenadeButton) {
        put("x", Tr("Grenade"), Tr("Throw a grenade the game's way."));
    } else {
        put("x", Tr("Nothing"), Tr("Nothing on foot: take grenades from your chest."));
    }
    if (power == "y") {
        put("y", Tr("Powers"), powersLine + " " + Tr("Medi-gel is in the power wheel."));
    } else {
        put("y", Tr("Medi-gel"), Tr("Use medi-gel: heals you and your squad."));
    }
    put("menu", Tr("Game menu"), Tr("The game's pause menu, on controllers that send this button. The Game menu button at the top of "
                                    "this menu always opens it."));

    // ---- The right controller ----
    put("rt", Tr("Fire"), Tr("Fire the gun in your hand."));
    if (!in.holsters) {
        put("rgrip", Tr("Powers"), powersLine);
    } else if (!in.gripHolds) {
        put("rgrip", Tr("Draw, powers"), Tr("At a holster on your body: squeeze to draw that weapon; squeeze and let go there to put it "
                                            "away. Anywhere else, powers: hold for the power wheel, tap for the power you mapped in it."));
    } else {
        put("rgrip", Tr("Draw and holster"), Tr("Squeeze at a holster on your body to draw that weapon and keep squeezing to hold "
                                                "it. Let go at its holster to put it away; anywhere else it goes back by itself."));
    }
    std::string const turnHow = in.turn == "snap" ? Tr("Turn in steps (Comfort > Turn style).") : Tr("Turn (Comfort > Turn style).");
    if (power == "r3") {
        // The squad's power wheel at the right hand (game/SquadPowerWheel, the owner 2026-12-01).
        put("rstick", Tr("Turn, squad powers"), turnHow + " " + Tr("Click: your squad's powers at your right hand, the game paused. "
                                                                   "Move the hand (or this stick) to one; the target is marked as for "
                                                                   "your own powers; A orders it. Click again to close. Double-click: "
                                                                   "recenter the view."));
    } else {
        put("rstick", Tr("Turn"), turnHow + " " + Tr("Double-click the stick to recenter the view."));
    }
    // The sequels' double A (ME2's vault, ME3's vault and climb up: research/81 section 9.5; the owner's yes, 2026-11-27).
    put("a", Tr("Use, hold: sprint"), Tr("Use what you look at: doors, consoles, people, loot. Hold to sprint.") +
        (in.le2 && in.doubleTapA ? " " + Tr("Double-tap A at a low wall or ledge: vault or climb up.") : std::string()));
    if (power == "b") {
        put("b", Tr("Powers"), powersLine);
    } else if (in.meleeButton) {
        put("b", Tr("Melee"), Tr("Strike with your weapon."));
    } else {
        // ME2's and ME3's B tap also left a level where its script allowed it (LeaveWorld); that is the top bar's Leave now
        // (research/28 "Leave"). ME1's B never did.
        put("b", Tr("Back (menus)"), Tr("Nothing on foot: melee is a real strike (below). In menus it backs out.") +
                                         (in.le2 ? " " + Tr("Where a level lets you leave (a finished assignment's way back to the "
                                                            "Normandy), Leave at the top of this menu does it.")
                                                 : std::string()));
    }

    // ---- Gestures ----
    out.emplace_back("guide_grenade",
        !in.grenades ? Tr("Off (Controls > Physical grenades and melee).")
        : grenadeRight && grenadeLeft
            ? Tr("Either hand to the left of your chest, squeeze the grip to take a grenade, then throw: let go mid-swing. Let go "
                 "slowly to put it back.")
        : grenadeLeft ? Tr("Left hand to the left of your chest, squeeze the grip to take a grenade, then throw: let go mid-swing. Let "
                           "go slowly to put it back.")
                      : Tr("Right hand to the left of your chest, squeeze the grip to take a grenade, then throw: let go mid-swing. "
                           "Let go slowly to put it back."));
    out.emplace_back("guide_melee", in.melee ? Tr("Strike fast at an enemy within reach, with either hand, about once a second.") +
                                                   (in.meleeFist ? " " + Tr("With your weapon away, punch with your right fist: squeeze "
                                                                            "the grip and the trigger.")
                                                                 : std::string())
                                             : in.le2 ? Tr("Off (Controls > Physical melee).")
                                                      : Tr("Off (Controls > Physical grenades and melee)."));

    // ---- Powers (research/55): the wheel at the left hand, the lock and the push, the self-cast gestures ----
    std::string const gameWheel = power == "r3" ? Tr("the right stick click is your squad's powers only")
                                : power == "grip" ? Tr("hold the right grip for the game's power wheel")
                                : power == "none" || power.empty() ? Tr("the game's power wheel isn't on a button (Controls)")
                                                                   : TrF("hold {0} for the game's power wheel", Upper(power));
    out.emplace_back("guide_pick", in.handWheel ? Tr("Hold X: your powers around your left hand. Move the hand toward one and let go of "
                                                     "X to equip it. A card then shows how to cast it. No power, the last tile, puts "
                                                     "them away.")
                                                : TrF("The power wheel at your hand is off ([PowerWheel] on): {0}.", gameWheel));
    out.emplace_back("guide_cast", in.handWheel && in.castLock
                                       ? Tr("Raise your left hand at an enemy: orange brackets lock on (or on the one you face). Push "
                                            "your open hand toward it to cast what you equipped.") + " " +
                                             (in.le2 ? std::string() : Tr("Powers that land somewhere go where your hand points.") + " ") +
                                             Tr("Your right hand can keep the gun.")
                                       : TrF("Cast from the game's power wheel: {0}.", gameWheel));
    std::string const selfGestures = in.le2
        ? Tr("Hold your open left palm against your chest for powers like Adrenaline Rush. Slap your open left palm against the "
             "drawn gun to apply an ammo power. The glowing target shows where to move your hand.")
        : Tr("Powers on yourself are gestures of the open left hand: flat on your chest, held (Barrier, Shield Boost, Immunity, "
             "Adrenaline Burst); slapped onto the gun (Marksman, Overkill, Carnage, Assassination: each on its own gun); raised "
             "above your head, held (Unity). The glowing target shows when it's ready.");
    out.emplace_back("guide_self", !(in.handWheel && in.castLock) ? Tr("From the game's power wheel, like the others.")
                                   : in.selfGestures ? selfGestures : Tr("Pushed forward like the others."));
    // The Biotics tile (research/88): which game's powers each gesture casts by default.
    std::string const bioticPowers = in.le2 ? Tr("Singularity, Throw, Pull and Slam; the shield Barrier")
                                            : Tr("Lift, Throw and Singularity; the shield Barrier");
    std::string const fistPowers = in.le2 ? Tr("a fist punch charges or throws Warp, a fist yank Reaves, a fist slam is Nova or "
                                               "Shockwave, a fist lift Stasis or Shockwave")
                                          : Tr("a fist punch throws Warp, a fist lift is Stasis");
    // The Tech tile (research/88 section 15, the owner 2026-12-01): the same motions, the tech powers by what the hand does.
    std::string const techPowers = in.le2 ? Tr("push Overload, punch Incinerate, pull Energy Drain, yank AI Hacking or Sabotage, "
                                               "lift a Combat Drone, fist lift Cryo Blast, slam a Sentry Turret or Decoy, the chest "
                                               "Tech Armor")
                                          : Tr("push Overload, punch Sabotage, pull AI Hacking, yank Neural Shock, slam Damping, the "
                                               "chest Shield Boost");
    std::string const tech = in.handWheel && in.castLock && in.tech
        ? " " + TrF("Tech works the same way: equip Tech on the wheel and the same motions cast your tech powers ({0}).", techPowers)
        : std::string();
    out.emplace_back("guide_biotics", !(in.handWheel && in.castLock && (in.biotics || in.tech))
                                          ? Tr("Off ([PowerWheel] biotics, tech).")
                                          : !in.biotics
                                          ? Tr("Equip Tech on the wheel, then cast each tech power by its gesture, no tile to pick.") + " " +
                                                (in.bioticTrigger ? TrF("Hold the left trigger with your hand off the gun and move: {0}.", techPowers)
                                                                  : TrF("Move your open left hand: {0}.", techPowers)) +
                                                " " + Tr("Make a fist too (the grip) for the punch, the yank and the fist lift; the chest "
                                                         "is the grip alone, without the trigger.")
                                          : Tr("Equip Biotics on the wheel, then cast each biotic by its gesture, no tile to pick.") + " " +
                                                (in.bioticTrigger ? Tr("Hold the left trigger with your hand off the gun and: ")
                                                                  : Tr("With your open left hand: ")) +
                                                TrF("raise a low, palm-up hand fast (lift); push toward them (push); arm out, yank it "
                                                    "back (pull); bring a high, palm-down hand down fast (slam). Make a fist too (the "
                                                    "grip) for a second set: {0}. Without the trigger, hand on your chest and squeeze "
                                                    "the grip: the shield. By default these are {1}.", fistPowers, bioticPowers) + tech);
    return out;
}

std::string AboutBuild(std::string_view version, std::string_view commit, bool development) {
    std::string text = "MEVR " + (version.empty() ? std::string("(no version)") : std::string(version));
    if (!commit.empty() && commit != "unknown") {
        text += " \xC2\xB7 commit " + std::string(commit);
    }
    if (development) {
        text += " \xC2\xB7 " + i18n::Tr("development build");
    }
    return text;
}

std::string VoiceModelChoice(std::string_view value) {
    std::string const v = Lower(Trim(value));
    return v == "small" || v == "medium" ? v : std::string("tiny");
}

int MicIndex(std::vector<std::string> const& names, std::string_view setting) {
    std::string const want = Lower(setting);
    if (want.empty()) {
        return -1;
    }
    for (std::size_t i = 0; i < names.size(); ++i) {
        if (Lower(names[i]).find(want) != std::string::npos) {
            return static_cast<int>(i);
        }
    }
    return -2;
}

float VoiceMeterPercent(float rms) {
    if (!std::isfinite(rms) || rms <= 1e-6f) {
        return 0.0f;
    }
    float const db = 20.0f * std::log10(rms);
    return std::clamp((db + 60.0f) / 60.0f * 100.0f, 0.0f, 100.0f);
}

float VoiceMeterStep(float shown, float target, float dtS, float fallPerS) {
    if (!std::isfinite(shown)) shown = 0.0f;
    if (!std::isfinite(target)) target = 0.0f;
    if (target >= shown) {
        return target;
    }
    return std::max(target, shown - std::max(dtS, 0.0f) * fallPerS);
}

std::string VoiceStatusText(VoiceStatusInput const& in) {
    using i18n::Tr;
    using i18n::TrF;
    if (in.restarting) {
        return Tr("Restarting the recognizer with the new settings\xE2\x80\xA6");
    }
    if (!in.enabled) {
        return Tr("Voice orders are off.");
    }
    switch (in.status) {
    case 1:
        return Tr("Loading the recognizer\xE2\x80\xA6");
    case 2: {
        std::string text = in.listening ? Tr("Listening") : Tr("Ready");
        if (!in.device.empty()) {
            text += " \xC2\xB7 " + TrF("microphone: {0}", in.device);
        } else {
            text += " \xC2\xB7 " + Tr("no microphone opened");
        }
        if (!in.model.empty()) {
            text += " \xC2\xB7 " + TrF("{0} model", in.model);
        }
        if (!in.error.empty()) {
            text += " \xC2\xB7 " + in.error;
        }
        return text;
    }
    case 3:
        return TrF("The recognizer failed: {0}", in.error.empty() ? Tr("see LE1MEVR.log") : in.error);
    default:
        break;
    }
    if (in.error.find("MEVR-Voice.dll") != std::string::npos || in.error.find("models") != std::string::npos) {
        return TrF("Not installed: add Voice orders in Display > Optional content ({0})", in.error);
    }
    return in.error.empty() ? Tr("Off.") : TrF("Off: {0}", in.error);
}

int VoiceKeyFromPress(int vk, int menuKey) {
    if (vk <= 0 || vk > 0xFE) {
        return 0;
    }
    switch (vk) {
    case 0x01: case 0x02: case 0x04: case 0x05: case 0x06:  // the mouse buttons
    case 0x1B:                                              // Escape
    case 0x23: case 0x24:                                   // End, Home: the test loop's snapshot and recording
    case 0x10: case 0x11: case 0x12:                        // Shift, Ctrl, Alt (the generic ones; their left and right are fine)
        return 0;
    default:
        break;
    }
    return vk == menuKey ? 0 : vk;
}

std::string AudioSpatialChoice(std::string_view value) {
    std::string const v = Lower(Trim(value));
    if (v == "game" || v == "off" || v == "0" || v == "creative") {
        return "game";
    }
    if (v == "soft" || v == "pan" || v == "speakers") {
        return "soft";
    }
    return "hrtf";
}

std::string AudioNote(std::string_view chosen, float chosenGainDb, std::string_view running, float runningGainDb, bool softInstalled) {
    std::string const want = AudioSpatialChoice(chosen);
    std::string const now = AudioSpatialChoice(running);
    if (want != "game" && !softInstalled) {
        return i18n::Tr("OpenAL Soft isn't installed, so the game's own sound plays: MEVR Setup's Repair puts it back");
    }
    bool const gainMatters = want != "game";
    bool const same = want == now && (!gainMatters || std::abs(chosenGainDb - runningGainDb) < 0.05f);
    return same ? i18n::Tr("In use now") : i18n::Tr("Applies when the game next starts");
}

void PendingWrites::Put(std::string section, std::string key, std::string value, std::uint64_t dueMs) {
    for (Edit& edit : edits_) {
        if (edit.section == section && edit.key == key) {
            edit.value = std::move(value);
            edit.dueMs = dueMs;
            return;
        }
    }
    edits_.push_back({std::move(section), std::move(key), std::move(value), dueMs});
}

std::vector<PendingWrites::Edit> PendingWrites::TakeDue(std::uint64_t nowMs, bool all) {
    std::vector<Edit> due;
    std::vector<Edit> kept;
    for (Edit& edit : edits_) {
        (all || edit.dueMs <= nowMs ? due : kept).push_back(std::move(edit));
    }
    edits_ = std::move(kept);
    return due;
}

std::optional<std::string> PendingWrites::Overlay(std::string_view section, std::string_view key) const {
    for (Edit const& edit : edits_) {
        if (edit.section == section && edit.key == key) {
            return edit.value;
        }
    }
    return std::nullopt;
}

std::map<std::string, std::string> ParseSection(std::string_view lines) {
    // core/Ini's reader (the mod's too): lower-cased keys, the first occurrence wins as in Win32's profile API.
    ini::Section const section = ini::ParseKeys(lines);
    return std::map<std::string, std::string>(section.begin(), section.end());
}

// LE3 presentation foundation: reject unsupported writes even if an old document or queued event requests one.
} // namespace mevr::vr::menu_settings
