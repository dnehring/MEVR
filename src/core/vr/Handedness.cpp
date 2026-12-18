// SPDX-License-Identifier: MIT
#include "core/vr/Handedness.hpp"

#include <atomic>
#include <utility>

namespace mevr::vr::handedness {
namespace {

std::atomic<bool> gWish{false};
std::atomic<std::uint64_t> gWishMs{0};
std::atomic<bool> gPublished{false};

// The stick's axes and click, and the menu button: they stay on their own controller in role order.
void SwapSticks(controllers::Hand& a, controllers::Hand& b) {
    std::swap(a.stickX, b.stickX);
    std::swap(a.stickY, b.stickY);
    std::swap(a.stickClick, b.stickClick);
    std::swap(a.menu, b.menu);
}

} // namespace

controllers::State ToRoles(controllers::State const& physical, bool gunInLeft) {
    controllers::State out = physical;
    out.gunInLeft = false;
    if (!gunInLeft) {
        return out;
    }
    std::swap(out.left, out.right);
    SwapSticks(out.left, out.right);
    out.gunInLeft = true;
    return out;
}

controllers::State Physical(controllers::State const& roles) {
    controllers::State out = roles;
    out.gunInLeft = false;
    if (!roles.gunInLeft) {
        return out;
    }
    std::swap(out.left, out.right);
    SwapSticks(out.left, out.right);
    return out;
}

void SetWish(bool gunInLeft, std::uint64_t nowMs) {
    gWish.store(gunInLeft, std::memory_order_relaxed);
    gWishMs.store(nowMs, std::memory_order_relaxed);
}

void Reset() {
    gWish.store(false, std::memory_order_relaxed);
    gWishMs.store(0, std::memory_order_relaxed);
    gPublished.store(false, std::memory_order_relaxed);
}

bool Wanted(std::uint64_t nowMs) {
    std::uint64_t const at = gWishMs.load(std::memory_order_relaxed);
    return gWish.load(std::memory_order_relaxed) && at != 0 && nowMs >= at && nowMs - at <= kWishFreshMs;
}

void NotePublished(bool gunInLeft) {
    gPublished.store(gunInLeft, std::memory_order_relaxed);
}

bool Published() {
    return gPublished.load(std::memory_order_relaxed);
}

int PhysicalOfRole(int role) {
    return BodyOfRole(role, Published());
}

} // namespace mevr::vr::handedness
