// SPDX-License-Identifier: MIT
#pragma once

#include "core/vr/Controllers.hpp"
#include "core/vr/FirewalkerSeat.hpp"
#include "core/vr/HostView.hpp"
#include "core/vr/MakoControls.hpp"
#include "core/Ini.hpp"
#include "engine/XrToUnreal.hpp"
#include "halcyon/le2/engine_probe.h"

#include <cmath>
#include <algorithm>

namespace mevr::host::firewalker_hotas {

inline vr::mako_controls::Settings Response(ini::File const& file) {
    vr::mako_controls::Settings s;
    auto number = [&](char const* key, float fallback, float lo, float hi) {
        auto value = ini::GetNumber(file, "Hammerhead", key);
        if (!value) value = ini::GetNumber(file, "Mako", key);
        return std::clamp(static_cast<float>(value.value_or(fallback)), lo, hi);
    };
    s.grabRadiusM = number("grabRadiusM", .10f, .02f, 1.f);
    s.throttleTravelM = number("throttleTravelM", s.throttleTravelM, .03f, .60f);
    s.throttleDetent = number("throttleDetent", s.throttleDetent, 0.f, .5f);
    s.stickTiltDeg = number("stickTiltDeg", s.stickTiltDeg, 5.f, 60.f);
    s.stickHeightM = number("stickHeightM", s.stickHeightM, .03f, .50f);
    s.stickDeadZoneDeg = number("stickDeadZoneDeg", s.stickDeadZoneDeg, 0.f, 30.f);
    s.stickTwistDeg = number("stickTwistDeg", s.stickTwistDeg, 5.f, 170.f);
    s.stickTwist = number("stickTwist", 0.f, 0.f, 1.f) != 0.f;
    s.stickInvert = number("stickInvert", 0.f, 0.f, 1.f) != 0.f;
    s.tiltSteerMax = number("tiltSteerMax", s.tiltSteerMax, 0.f, 1.f);
    return s;
}

inline engine::TrackingFrame Tracking(ME2VR::EngineProbe::HammerheadBasis const& basis,
                                      vr::host_view::State const& view) {
    auto const& m = basis.axes;
    auto const yaw = static_cast<int>(std::lround(std::atan2(m[0][1], m[0][0]) * (65536.0 / 6.283185307179586)));
    return engine::FromCameraView({}, {0,yaw,0}, {view.lookPitch,view.lookYaw,0},
        {view.offsetForward,view.offsetRight,view.offsetUp}, view.head, view.unitsPerMeter);
}

inline vr::mako_controls::Seat GripPositions(ME2VR::EngineProbe::HammerheadBasis const& basis,
                                             vr::host_view::State const& view) {
    auto const& m = basis.axes;
    auto const frame = Tracking(basis, view);
    auto transformed = [&](double f, double r, double u) -> engine::UnrealVector {
        return {f*m[0][0]+r*m[1][0]+u*m[2][0], f*m[0][1]+r*m[1][1]+u*m[2][1], f*m[0][2]+r*m[1][2]+u*m[2][2]};
    };
    // Model grip centres in native cm from the driver eye.
    auto grip = [&](double f, double r, double u) {
        auto relative = transformed(f,r,u);
        relative.z -= basis.eyeShiftWorldZ;
        return engine::ToTracking(frame, relative);
    };
    auto const& [lever, stick] = vr::firewalker_seat::grips;
    return {grip(lever.x,lever.y,lever.z), grip(stick.x,stick.y,stick.z),
            engine::DirectionToTracking(frame, transformed(1,0,0)),
            engine::DirectionToTracking(frame, transformed(0,1,0))};
}

class Grips {
    vr::mako_controls::Controls controls_;
    std::uint64_t lastTime_{};
    unsigned recenters_{};
    bool active_{};
public:
    vr::mako_controls::Output Sample(vr::controllers::State const& hands, vr::mako_controls::Seat const* seat,
                                    unsigned recenters, std::uint64_t now, vr::mako_controls::Settings const& settings) {
        auto const& left = hands.gunInLeft ? hands.right : hands.left;
        auto const& right = hands.gunInLeft ? hands.left : hands.right;
        vr::mako_controls::Input in;
        in.left = {left.gripValid, left.grip, left.squeeze};
        in.right = {right.gripValid, right.grip, right.squeeze};
        in.deltaSeconds = lastTime_ ? (now-lastTime_) / 1000.0 : 0.0;
        bool const active = seat && hands.active && left.gripValid && right.gripValid;
        // A squeeze held across entry, recenter or tracking loss must be released before reacquiring.
        if (!active || !active_ || recenters != recenters_ || now-lastTime_ > 250)
            in.stop = vr::mako_controls::Stop::Level;
        if (seat) { in.modelSeat = *seat; in.haveModelSeat = true; }
        active_ = active;
        lastTime_ = now;
        recenters_ = recenters;
        return controls_.Step(in, settings);
    }
};
} // namespace mevr::host::firewalker_hotas
