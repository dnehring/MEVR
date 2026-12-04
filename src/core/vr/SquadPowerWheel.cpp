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
        out.innerRadii.assign(static_cast<std::size_t>(count), tile.innerRadius);
        out.outerRadii.assign(static_cast<std::size_t>(count), tile.outerRadius);
        out.row.assign(static_cast<std::size_t>(count), 0);
        out.widthM = WidthFor(count, 0);
        out.weapon.assign(static_cast<std::size_t>(count), -1);
        out.powers = count;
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
    // Two rows (the owner, 2026-12-01: "when it gets too narrow maybe we consider 2 rows"): the band from twoRowInnerPx to the
    // tile's outer radius split in two, the outer row and the inner one a gap apart.
    float const rowDepth = (tile.outerRadius - settings.twoRowInnerPx - settings.rowGapPx) * 0.5f;
    float const outerRowInner = tile.outerRadius - rowDepth;
    float const innerRowOuter = outerRowInner - settings.rowGapPx;
    out.halfWidthDeg = tile.halfWidthDeg;
    int perRow[kSides] = {0, 0};
    auto side = [&](int count, float centre, float direction, int index) {
        float step = count <= 1 ? 0.0f : std::min(settings.maxStepDeg, arc / static_cast<float>(count));
        float half = std::max(1.0f, std::min(tile.halfWidthDeg, ((count <= 1 ? arc : step) - settings.spacingDeg) * 0.5f));
        bool const two = count >= 2 && half < settings.twoRowsBelowHalfDeg;
        if (two) {
            // Staggered: the slots alternate outer, inner, outer..., each row's tiles two slots apart, so every tile keeps a
            // direction of its own (the stick still picks by direction) and is twice as wide; the outermost tiles' edges stay
            // inside the arc: ((count - 1) / 2 + 1) slots and a half-width less half a spacing.
            step = std::min(settings.maxStepDeg, (arc + settings.spacingDeg) / static_cast<float>(count + 1));
            half = std::max(1.0f, std::min(tile.halfWidthDeg, (2.0f * step - settings.spacingDeg) * 0.5f));
        }
        perRow[index] = two ? (count + 1) / 2 : count;
        out.twoRows = out.twoRows || two;
        out.halfWidthDeg = std::min(out.halfWidthDeg, half);
        for (int i = 0; i < count; ++i) {
            // The left side runs down counter-clockwise (direction +1), the right clockwise (-1).
            float const offset = (static_cast<float>(i) - static_cast<float>(count - 1) * 0.5f) * step;
            out.angles.push_back(Normalized(centre + direction * offset));
            out.side.push_back(index);
            out.halfWidths.push_back(half);
            int const row = !two ? 0 : i % 2 == 0 ? 1 : 2;
            out.row.push_back(row);
            out.innerRadii.push_back(row == 0 ? tile.innerRadius : row == 1 ? outerRowInner : settings.twoRowInnerPx);
            out.outerRadii.push_back(row == 0 ? tile.outerRadius : row == 1 ? tile.outerRadius : innerRowOuter);
        }
    };
    side(left, leftCentre, 1.0f, 0);
    side(right, rightCentre, -1.0f, 1);
    out.widthM = WidthFor(perRow[0], perRow[1]);
    out.weapon.assign(out.angles.size(), -1);
    out.powers = static_cast<int>(out.angles.size());
    return out;
}

char const* WeaponLabel(int type) {
    switch (type) {
    case 0: return "Pistol";
    case 1: return "Shotgun";
    case 2: return "Assault Rifle";
    case 3: return "Sniper Rifle";
    case 4: return "SMG";
    default: return "Weapon";
    }
}

char const* WeaponShortLabel(int type) {
    switch (type) {
    case 2: return "Assault";
    case 3: return "Sniper";
    default: return WeaponLabel(type);
    }
}

Layout MakeLayout(int left, int right, std::vector<int> const& leftWeapons, std::vector<int> const& rightWeapons,
    pw::TileSettings const& tile, LayoutSettings const& settings) {
    Layout out = MakeLayout(left, right, tile, settings);
    out.powers = static_cast<int>(out.angles.size());
    out.weapon.assign(out.angles.size(), -1);
    int const leftCount = std::min(static_cast<int>(leftWeapons.size()), kMaxWeaponsPerSide);
    int const rightCount = std::min(static_cast<int>(rightWeapons.size()), kMaxWeaponsPerSide);
    if (leftCount + rightCount == 0) {
        return out;
    }
    // The powers' rings shrink in canvas pixels and the wheel widens by as much: the powers keep their size in the room, the
    // weapons' band gets the canvas's outer part.
    float const k = std::clamp(settings.weaponsScale, 0.5f, 1.0f);
    out.scale = k;
    float powersOuter = 0.0f;
    for (std::size_t i = 0; i < out.angles.size(); ++i) {
        out.innerRadii[i] *= k;
        out.outerRadii[i] *= k;
        powersOuter = std::max(powersOuter, out.outerRadii[i]);
    }
    if (powersOuter <= 0.0f) {
        powersOuter = tile.outerRadius * k;
    }
    out.widthM /= k;
    float const inner = powersOuter + settings.weaponGapPx;
    float const outer = inner + settings.weaponDepthPx;
    // Each side's weapons centred on its side (the powers' sides: the gaps as MakeLayout left them); one squadmate's (the powers
    // round the whole wheel) centred at the top.
    // (Powers on one side only but weapons on both: the top split between them.)
    bool const twoSides = left > 0 && right > 0;
    bool const split = !twoSides && leftCount > 0 && rightCount > 0;
    float const arc = twoSides ? 180.0f - (out.topGapDeg + out.bottomGapDeg) * 0.5f : split ? 80.0f : 150.0f;
    float const leftCentre = twoSides ? 90.0f + out.topGapDeg * 0.5f + arc * 0.5f : split ? 135.0f : 90.0f;
    float const rightCentre = twoSides ? 180.0f - leftCentre : split ? 45.0f : 90.0f;
    auto side = [&](std::vector<int> const& weapons, int count, float centre, float direction, int index) {
        if (count <= 0) {
            return;
        }
        float const step = std::min(2.0f * settings.weaponMaxHalfDeg + settings.weaponSpacingDeg, arc / static_cast<float>(count));
        float const half = std::max(1.0f, std::min(settings.weaponMaxHalfDeg, (step - settings.weaponSpacingDeg) * 0.5f));
        for (int i = 0; i < count; ++i) {
            float const offset = (static_cast<float>(i) - static_cast<float>(count - 1) * 0.5f) * step;
            out.angles.push_back(Normalized(centre + direction * offset));
            out.side.push_back(index);
            out.halfWidths.push_back(half);
            out.innerRadii.push_back(inner);
            out.outerRadii.push_back(outer);
            out.row.push_back(3);
            out.weapon.push_back(weapons[static_cast<std::size_t>(i)]);
        }
    };
    // Two sides: each top to bottom, as the powers. Across the top (one squadmate, or split): left to right.
    side(leftWeapons, leftCount, leftCentre, twoSides ? 1.0f : -1.0f, 0);
    side(rightWeapons, rightCount, rightCentre, -1.0f, 1);
    return out;
}

float WidthFor(int left, int right) {
    int const fuller = std::clamp(std::max(left, right), 0, kMaxPerSide);
    return 0.42f + 0.045f * static_cast<float>(std::max(0, fuller - 4));
}

std::vector<pw::Vec2> Centres(Layout const& layout, float widthM) {
    std::vector<pw::Vec2> out;
    out.reserve(layout.angles.size());
    float const metresPerPx = widthM / kCanvasPx;
    for (std::size_t i = 0; i < layout.angles.size(); ++i) {
        float const inner = i < layout.innerRadii.size() ? layout.innerRadii[i] : pw::TileSettings{}.innerRadius;
        float const outer = i < layout.outerRadii.size() ? layout.outerRadii[i] : pw::TileSettings{}.outerRadius;
        float const r = (inner + outer) * 0.5f * metresPerPx;
        float const a = layout.angles[i] * 3.14159265f / 180.0f;
        out.push_back({r * std::cos(a), r * std::sin(a)});
    }
    return out;
}

int PickNearest(pw::Vec2 hand, std::vector<pw::Vec2> const& centres, int current, float deadZoneM, float keepM) {
    int const n = static_cast<int>(centres.size());
    if (n == 0) {
        return -1;
    }
    bool const valid = current >= 0 && current < n;
    if (std::hypot(hand.x, hand.y) < deadZoneM) {
        return valid ? current : -1;  // the way back to the centre, not a choice
    }
    auto distance = [&](int i) {
        pw::Vec2 const c = centres[static_cast<std::size_t>(i)];
        return std::hypot(hand.x - c.x, hand.y - c.y);
    };
    int best = 0;
    for (int i = 1; i < n; ++i) {
        if (distance(i) < distance(best)) {
            best = i;
        }
    }
    if (valid && best != current && distance(current) - distance(best) < keepM) {
        return current;
    }
    return best;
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

Event Step(Machine& m, Input const& in, std::vector<float> const& angles, Settings const& settings,
    std::vector<pw::Vec2> const* centres) {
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
        m.stickRimSince = -1.0;
        m.stickOuter = false;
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
    float const push = std::hypot(in.stickX, in.stickY);
    // The rim: pushed all the way and held there, the stick reaches out into the weapons' band (Settings::stickRim), and stays
    // out there until it comes back in (Settings::stickCentre).
    std::size_t const powers = in.stickTiles < 0 ? angles.size() : std::min(angles.size(), static_cast<std::size_t>(in.stickTiles));
    bool const weapons = powers < angles.size();
    if (!weapons || (m.stickOuter && push < settings.stickCentre)) {
        m.stickRimSince = -1.0;
        m.stickOuter = false;
    } else if (!m.stickOuter) {
        if (push < settings.stickRim) {
            m.stickRimSince = -1.0;
        } else {
            if (m.stickRimSince < 0.0) {
                m.stickRimSince = in.time;
            }
            m.stickOuter = in.time - m.stickRimSince >= settings.stickRimHoldS;
        }
    }
    // The stick by direction: part way among the powers, at the rim among the weapons beyond them.
    auto byDirection = [&](std::size_t from, std::size_t to) {
        std::vector<float> const stickAngles(angles.begin() + static_cast<std::ptrdiff_t>(from), angles.begin() + static_cast<std::ptrdiff_t>(to));
        int const current = m.selected >= static_cast<int>(from) && m.selected < static_cast<int>(to) ? m.selected - static_cast<int>(from) : -1;
        int const picked = stickAngles.empty() ? -1 : pw::Pick({in.stickX, in.stickY}, stickAngles, current, byStick);
        return picked >= 0 ? picked + static_cast<int>(from) : m.selected;
    };
    if (m.stickOuter) {
        // Out among the weapons: steered near the rim, held on the way in.
        if (push >= settings.stickRim - settings.stickRimRelease) {
            pick = byDirection(powers, angles.size());
        }
        m.stickPicked = true;
        m.stickHand = in.hand;
    } else if (push > settings.stickPick) {
        pick = byDirection(0, powers);
        m.stickPicked = true;
        m.stickHand = in.hand;
    } else if (in.handValid) {
        bool const moved = std::hypot(in.hand.x - m.stickHand.x, in.hand.y - m.stickHand.y) > settings.deadZoneM;
        if (!m.stickPicked || moved) {
            m.stickPicked = false;
            // The tile under the hand when the centres are known (two rows: the inner one nearer the palm); else by direction.
            pick = centres != nullptr && centres->size() == angles.size()
                       ? PickNearest(in.hand, *centres, m.selected, settings.deadZoneM, settings.keepM)
                       : pw::Pick(in.hand, angles, m.selected, byHand);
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

XrPosef Place(XrVector3f palm, XrVector3f eye, float towardM, float minTiltDeg) {
    // Raise the point it faces until the line from the palm climbs at least minTiltDeg; power_wheel::Place keeps it upright.
    float const dx = eye.x - palm.x;
    float const dz = eye.z - palm.z;
    float const level = std::hypot(dx, dz);
    float const climb = level * std::tan(std::clamp(minTiltDeg, 0.0f, 80.0f) * 3.14159265f / 180.0f);
    if (level > 1e-3f && eye.y - palm.y < climb) {
        eye.y = palm.y + climb;
    }
    return pw::Place(palm, eye, towardM);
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
