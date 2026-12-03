// SPDX-License-Identifier: MIT
#include "core/ik/HeavyLoot.hpp"

namespace mevr::ik::heavy_loot {

LetGoStep LetGo::Update(LetGoInput const& input) {
    LetGoStep step;
    if (!input.heavyHeld) {
        Reset();
        return step;
    }
    if (input.gripDown) {
        gripWas_ = true;
        pending_ = false;  // squeezed again: whatever waited is called off
        return step;
    }
    if (gripWas_) {
        gripWas_ = false;  // the grip just opened: where decides
        pending_ = true;
        pendingInBack_ = input.inBack;
    }
    if (!pending_) {
        return step;
    }
    step.inBack = pendingInBack_;
    if (input.trigger) {
        step.waitsForTrigger = true;
        return step;
    }
    pending_ = false;
    step.action = pendingInBack_ ? LetGoAction::Stow : LetGoAction::Drop;
    return step;
}

void LetGo::Reset() {
    gripWas_ = false;
    pending_ = false;
    pendingInBack_ = false;
}

void HandVelocity::Add(double deltaSeconds, Vec3 const& position) {
    now_ += deltaSeconds > 0.0 ? deltaSeconds : 0.0;
    samples_[next_] = {now_, position};
    next_ = (next_ + 1) % kSamples;
    if (count_ < kSamples) {
        ++count_;
    }
}

void HandVelocity::Reset() {
    count_ = 0;
    next_ = 0;
    now_ = 0.0;
}

std::optional<Vec3> HandVelocity::Velocity() const {
    if (count_ < 2) {
        return std::nullopt;
    }
    int const newestIndex = (next_ + kSamples - 1) % kSamples;
    Sample const& newest = samples_[newestIndex];
    // The oldest sample still inside the window (else the one just past it, so a slow tick still gives two).
    Sample const* oldest = nullptr;
    for (int i = 1; i < count_; ++i) {
        Sample const& s = samples_[(newestIndex + kSamples - i) % kSamples];
        oldest = &s;
        if (newest.t - s.t >= kWindowS) {
            break;
        }
    }
    double const dt = newest.t - oldest->t;
    if (dt < 0.01) {
        return std::nullopt;
    }
    return (newest.at - oldest->at) * (1.0 / dt);
}

Vec3 CapSpeed(Vec3 const& velocity, double maxSpeed) {
    double const speed = Length(velocity);
    if (maxSpeed <= 0.0 || speed <= maxSpeed || speed <= 0.0) {
        return velocity;
    }
    return velocity * (maxSpeed / speed);
}

SettleStep Settle(SettleInput const& input) {
    double const upm = input.unitsPerMeter > 0.0 ? input.unitsPerMeter : 100.0;
    if (input.z < input.floorZ - kFellThroughM * upm) {
        return {Verdict::Rescue, "it went through the floor"};
    }
    if (input.falling) {
        if (input.ageS > kFallingMaxS) {
            return {Verdict::Rescue, "it was still falling"};
        }
        return {Verdict::Watching, {}};
    }
    if (input.z > input.floorZ + kOutOfReachAboveM * upm) {
        return {Verdict::Rescue, "it came to rest out of reach above the floor"};
    }
    return {Verdict::Settled, {}};
}

} // namespace mevr::ik::heavy_loot
