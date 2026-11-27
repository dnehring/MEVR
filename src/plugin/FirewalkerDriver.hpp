// SPDX-License-Identifier: MIT
#pragma once

#include "core/vr/FirewalkerSeat.hpp"
#include "engine/SkycarSeatFrame.hpp"
#include "plugin/FirewalkerHotas.hpp"
#include "halcyon/le2/engine_probe.h"
#include <Windows.h>
#include <mutex>

namespace mevr::host::firewalker_driver {

// Pad polling and mod ticks need not run on the same thread. Key the held
// buttons to the actual fitted vehicle, and expire them if polling stops.
struct Hold { std::uintptr_t vehicle; ULONGLONG at; unsigned mask; };
inline Hold last{};
inline std::mutex mutex;
inline void Publish(std::uintptr_t vehicle, bool lever, bool stick) {
    std::lock_guard lock(mutex);
    last = {vehicle, GetTickCount64(), unsigned(lever) | (unsigned(stick) << 1)};
}

inline vr::skycar_seat::Frame MakeFrame(ME2VR::EngineProbe::HammerheadBasis const& basis, vr::host_view::State const& view) {
    vr::skycar_seat::Frame frame{};
    frame.taxi = basis.vehicle;
    frame.tracking = firewalker_hotas::Tracking(basis, view);
    frame.tracking.headWorld.x += basis.authoredEye[0];
    frame.tracking.headWorld.y += basis.authoredEye[1];
    frame.tracking.headWorld.z += basis.authoredEye[2] + basis.eyeShiftWorldZ;
    for (int col = 0; col < 3; ++col) {
        frame.eye[col] = basis.authoredEye[col];
        for (int row = 0; row < 3; ++row) frame.axes[row][col] = basis.axes[row][col];
        for (int side = 0; side < 2; ++side) {
            auto const grip = vr::firewalker_seat::grips[side];
            frame.grip[side][col] = static_cast<float>(basis.authoredEye[col] +
                grip.x * basis.axes[0][col] + grip.y * basis.axes[1][col] + grip.z * basis.axes[2][col]);
            auto const axis = vr::firewalker_seat::axes[side];
            frame.tangent[side][col] = static_cast<float>(axis.x * basis.axes[0][col] +
                axis.y * basis.axes[1][col] + axis.z * basis.axes[2][col]);
        }
    }
    return frame;
}

inline bool Read(vr::skycar_seat::Frame* frame) {
    ME2VR::EngineProbe::HammerheadBasis basis{};
    auto const view = vr::host_view::Latest();
    if (!frame || !view.valid || view.unitsPerMeter <= 0 || !ME2VR::EngineProbe::GetHammerheadBasis(basis)) return false;
    *frame = MakeFrame(basis, view);
    std::lock_guard lock(mutex);
    if (last.vehicle == basis.vehicle && GetTickCount64() - last.at <= 250) frame->held = last.mask;
    return true;
}

} // namespace mevr::host::firewalker_driver
