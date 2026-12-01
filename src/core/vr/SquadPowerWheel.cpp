// SPDX-License-Identifier: MIT
// The squad's power wheel at the right hand (core/vr/SquadPowerWheel.hpp).

#include "core/vr/SquadPowerWheel.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <mutex>

namespace mevr::vr::squad_power_wheel {
namespace {

float Normalized(float deg) {
    while (deg > 180.0f) {
        deg -= 360.0f;
    }
    while (deg <= -180.0f) {
        deg += 360.0f;
    }
    return deg;
}

std::mutex gLatestMutex;
View gLatest;
std::chrono::steady_clock::time_point gLatestAt{};

}  // namespace

Layout MakeLayout(int left, int right, pw::TileSettings const& tile, LayoutSettings const& settings) {
    left = std::clamp(left, 0, kMaxPerSide);
    right = std::clamp(right, 0, kMaxPerSide);
    Layout out;
    if (left == 0 || right == 0) {
        // One squadmate: the power wheel's own ring, the gap at the bottom (where the forearm comes in).
        int const count = left + right;
        pw::LayoutSettings ring;
        ring.gapCentreDeg = -90.0f;
        ring.gapDeg = settings.oneSideGapDeg;
        out.angles = pw::Angles(count, ring);
        out.side.assign(static_cast<std::size_t>(count), left > 0 ? 0 : 1);
        out.halfWidthDeg = pw::HalfWidthDeg(count, tile, ring, settings.spacingDeg);
        out.halfWidths.assign(static_cast<std::size_t>(count), out.halfWidthDeg);
        return out;
    }
    // The gaps: roomy up to roomyPerSide tiles on the fuller side, crowded from crowdedPerSide, in proportion between.
    int const fuller = std::max(left, right);
    float const span = static_cast<float>(std::max(1, settings.crowdedPerSide - settings.roomyPerSide));
    float const crowd = std::clamp(static_cast<float>(fuller - settings.roomyPerSide) / span, 0.0f, 1.0f);
    out.topGapDeg = settings.topGapDeg + (settings.crowdedTopGapDeg - settings.topGapDeg) * crowd;
    out.bottomGapDeg = settings.bottomGapDeg + (settings.crowdedBottomGapDeg - settings.bottomGapDeg) * crowd;
    // Each side's arc: half the wheel less half of each gap; its tiles centred on it, top to bottom, as wide as its own
    // spacing allows.
    float const arc = 180.0f - (out.topGapDeg + out.bottomGapDeg) * 0.5f;
    float const leftCentre = 90.0f + out.topGapDeg * 0.5f + arc * 0.5f;
    float const rightCentre = 180.0f - leftCentre;
    out.halfWidthDeg = tile.halfWidthDeg;
    auto side = [&](int count, float centre, float direction, int index) {
        float const step = count <= 1 ? 0.0f : std::min(settings.maxStepDeg, arc / static_cast<float>(count));
        float const room = count <= 1 ? arc : step;
        float const half = std::max(1.0f, std::min(tile.halfWidthDeg, (room - settings.spacingDeg) * 0.5f));
        out.halfWidthDeg = std::min(out.halfWidthDeg, half);
        for (int i = 0; i < count; ++i) {
            // The left side runs down counter-clockwise (direction +1), the right clockwise (-1).
            float const offset = (static_cast<float>(i) - static_cast<float>(count - 1) * 0.5f) * step;
            out.angles.push_back(Normalized(centre + direction * offset));
            out.side.push_back(index);
            out.halfWidths.push_back(half);
        }
    };
    side(left, leftCentre, 1.0f, 0);
    side(right, rightCentre, -1.0f, 1);
    return out;
}

float WidthFor(int left, int right) {
    int const fuller = std::clamp(std::max(left, right), 0, kMaxPerSide);
    return 0.42f + 0.045f * static_cast<float>(std::max(0, fuller - 4));
}

char const* Name(Event event) {
    switch (event) {
    case Event::None: return "none";
    case Event::Opened: return "opened";
    case Event::Refused: return "refused";
    case Event::Picked: return "picked";
    case Event::Order: return "order";
    case Event::Unpicked: return "unpicked";
    case Event::Cancelled: return "cancelled";
    }
    return "?";
}

Event Step(Machine& m, Input const& in, std::vector<float> const& angles, Settings const& settings) {
    bool const aPressed = in.a && !m.aWas;
    m.aWas = in.a;
    if (!m.open) {
        if (!in.openAsked) {
            return Event::None;
        }
        if (!in.allowed || angles.empty()) {
            m.why = !in.allowed ? "not allowed now" : "no squadmate with a power";
            return Event::Refused;
        }
        m.open = true;
        m.openedAt = in.time;
        m.selected = -1;
        m.selectedAt = in.time;
        m.aArmed = !in.a;  // A already held when it opened orders nothing
        m.stickPicked = false;
        m.stickHand = {};
        m.why = "";
        ++m.serial;
        return Event::Opened;
    }
    auto cancel = [&m](char const* why) {
        m.open = false;
        m.selected = -1;
        m.why = why;
        return Event::Cancelled;
    };
    if (!in.allowed) {
        return cancel("no longer allowed");
    }
    if (angles.empty()) {
        return cancel("no squadmate with a power any more");
    }
    if (in.closeAsked) {
        return cancel("the right stick clicked again");
    }
    if (!in.a) {
        m.aArmed = true;
    }
    if (m.selected >= static_cast<int>(angles.size())) {
        m.selected = -1;
    }

    // The pick: the stick's direction while it's pushed, else the hand's (once it moves on from where the stick left it): the
    // power wheel's rule.
    int pick = m.selected;
    pw::PickSettings const byStick{0.0f, settings.keepDeg};
    pw::PickSettings const byHand{settings.deadZoneM, settings.keepDeg};
    if (std::hypot(in.stickX, in.stickY) > settings.stickPick) {
        pick = pw::Pick({in.stickX, in.stickY}, angles, m.selected, byStick);
        m.stickPicked = true;
        m.stickHand = in.hand;
    } else if (in.handValid) {
        bool const moved = std::hypot(in.hand.x - m.stickHand.x, in.hand.y - m.stickHand.y) > settings.deadZoneM;
        if (!m.stickPicked || moved) {
            m.stickPicked = false;
            pick = pw::Pick(in.hand, angles, m.selected, byHand);
        }
    }
    bool const changed = pick != m.selected;
    if (changed) {
        m.selected = pick;
        m.selectedAt = in.time;
    }
    if (aPressed && m.aArmed) {
        return m.selected >= 0 ? Event::Order : Event::Unpicked;
    }
    return changed && m.selected >= 0 ? Event::Picked : Event::None;
}

void Close(Machine& m) {
    m.open = false;
    m.selected = -1;
    m.why = "ordered";
}

void Publish(View const& view) {
    std::lock_guard lock(gLatestMutex);
    gLatest = view;
    gLatestAt = std::chrono::steady_clock::now();
}

View Latest(std::uint64_t maxAgeMs) {
    std::lock_guard lock(gLatestMutex);
    View out = gLatest;
    auto const age = std::chrono::steady_clock::now() - gLatestAt;
    if (gLatestAt == std::chrono::steady_clock::time_point{} || age > std::chrono::milliseconds(maxAgeMs)) {
        out.open = 0;
    }
    return out;
}

}  // namespace mevr::vr::squad_power_wheel
