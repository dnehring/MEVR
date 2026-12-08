// SPDX-License-Identifier: MIT
#pragma once

#include "core/Json.hpp"
#include "core/vr/MenuSettings.hpp"

#include <array>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <format>
#include <string>
#include <string_view>

namespace mevr::vr::cheeky_nr {

struct Control {
    menu_settings::Field field;
    char const* runtime;
};

using menu_settings::Format;
using menu_settings::Type;

// Cheeky v0.7.0's shared controls and per-pass overrides. Choice values are the runtime's numeric enum values.
inline constexpr Control kControls[]{
    {{"neural_passes", Type::Choice, 0, "1", 1, 3}, "NrPasses"},
    {{"neural_preset", Type::Choice, 0, "0", 0, 2}, "NrPreset"},
    {{"neural_foveated", Type::Flag, 1}, "NrFoveated"},
    {{"neural_mask", Type::Flag, 0}, "NrAutomaticMask"},
    {{"neural_skin", Type::Number, 1, "", 0, 2, Format::Fixed2}, "NrSkinStructureStrength"},
    {{"neural_style", Type::Choice, 0, "0", 0, 2}, "NrStyle"},
    {{"neural_intensity", Type::Number, 1, "", 0, 1, Format::Fixed2}, "NrIntensity"},
    {{"neural_structure", Type::Number, 1, "", 0, 2, Format::Fixed2}, "NrLocalStructureStrength"},
    {{"neural_tone", Type::Number, 1, "", 0, 2, Format::Fixed2}, "NrLocalToneStrength"},
    {{"neural_pass2_link", Type::Flag, 1}, "NrPass2SameAsPass1"},
    {{"neural_pass2_style", Type::Choice, 0, "0", 0, 2}, "NrPass2Style"},
    {{"neural_pass2_intensity", Type::Number, 1, "", 0, 1, Format::Fixed2}, "NrPass2Intensity"},
    {{"neural_pass2_structure", Type::Number, 1, "", 0, 2, Format::Fixed2}, "NrPass2LocalStructureStrength"},
    {{"neural_pass2_tone", Type::Number, 1, "", 0, 2, Format::Fixed2}, "NrPass2LocalToneStrength"},
    {{"neural_pass3_link", Type::Flag, 1}, "NrPass3SameAsPass1"},
    {{"neural_pass3_style", Type::Choice, 0, "0", 0, 2}, "NrPass3Style"},
    {{"neural_pass3_intensity", Type::Number, 1, "", 0, 1, Format::Fixed2}, "NrPass3Intensity"},
    {{"neural_pass3_structure", Type::Number, 1, "", 0, 2, Format::Fixed2}, "NrPass3LocalStructureStrength"},
    {{"neural_pass3_tone", Type::Number, 1, "", 0, 2, Format::Fixed2}, "NrPass3LocalToneStrength"},
};

// CheekyFoveatedDLSS standalone host protocol, v0.7.0.
struct State {
    bool ready = false;
    bool enabled = false;
    bool universal = false;
    std::string status = "Cheeky is starting. Check again after entering VR.";
    bool tuningAvailable = false;
    std::array<float, std::size(kControls)> tuning{};
};

inline std::optional<std::string> SettingValue(Control const& control, float value, std::string_view choice) {
    auto const& field = control.field;
    if (field.type == Type::Choice) {
        int number = 0;
        if (choice.empty()) return std::nullopt;
        auto const end = choice.data() + choice.size();
        auto const parsed = std::from_chars(choice.data(), end, number);
        if (parsed.ec != std::errc{} || parsed.ptr != end || number < static_cast<int>(field.min) ||
            number > static_cast<int>(field.max)) return std::nullopt;
        return std::to_string(number);
    }
    if (!std::isfinite(value) || value < field.min || value > field.max) return std::nullopt;
    if (field.type == Type::Flag) return value != 0.0f ? "1" : "0";
    return std::format("{:.3f}", value);
}

inline State ReadSnapshot(std::string_view snapshot) {
    auto const root = json::Parse(snapshot);
    if (!root) return {};
    auto const& settings = root->Get("settings");
    auto const& enabled = settings.Get("NrEnabled");
    auto const& order = settings.Get("NrProcessingOrder");
    auto const& stereo = root->Get("nr_details").Get("universal");
    bool const validEnabled = enabled.GetKind() == json::Value::Kind::Bool ||
        (enabled.GetKind() == json::Value::Kind::Number && (enabled.AsNumber() == 0 || enabled.AsNumber() == 1));
    if (!validEnabled || order.GetKind() != json::Value::Kind::Number || !stereo.IsObject()) {
        return {false, false, false, "This Cheeky version does not expose Universal DLSS 5 controls."};
    }
    State result{true, enabled.AsBool(enabled.AsNumber() == 1), order.AsNumber() == 2, "Off"};
    result.tuningAvailable = true;
    for (std::size_t i = 0; i < std::size(kControls); ++i) {
        auto const& control = kControls[i];
        auto const& value = settings.Get(control.runtime);
        auto const& field = control.field;
        if (field.type == Type::Flag && value.GetKind() == json::Value::Kind::Bool) {
            result.tuning[i] = value.AsBool() ? 1.0f : 0.0f;
            continue;
        }
        double const number = value.AsNumber();
        // Cheeky's settings permit numeric presets beyond the three presets in its menu.
        double const max = std::string_view(control.runtime) == "NrPreset" ? 7.0 : field.max;
        if (value.GetKind() != json::Value::Kind::Number || !std::isfinite(number) || number < field.min || number > max ||
            (field.type != Type::Number && std::trunc(number) != number)) {
            result.tuningAvailable = false;
            break;
        }
        result.tuning[i] = static_cast<float>(number);
    }
    if (!result.enabled) return result;
    if (!result.universal) {
        result.status = "Cheeky is using a different neural rendering mode.";
    } else if (stereo.Bool("layer_reporting") && stereo.Bool("evaluated_left") && stereo.Bool("evaluated_right")) {
        result.status = "Last OpenXR result: both eyes evaluated.";
    } else {
        result.status = stereo.String("reason");
        if (result.status.empty()) result.status = root->Get("nr_details").String("skip_reason");
        if (result.status.empty()) result.status = "Waiting for a compatible OpenXR stereo frame.";
    }
    return result;
}

inline std::string SetCommand(std::uint64_t request, bool enabled) {
    if (enabled) return std::format("1\n{}\nset\nNrProcessingOrder=2\nNrEnabled=1\n", request);
    return std::format("1\n{}\nset\nNrEnabled=0\n", request);
}

inline std::string SetCommand(std::uint64_t request, std::vector<menu_settings::PendingWrites::Edit> const& edits) {
    auto command = std::format("1\n{}\nset\n", request);
    for (auto const& edit : edits) command += std::format("{}={}\n", edit.key, edit.value);
    return command;
}

} // namespace mevr::vr::cheeky_nr
