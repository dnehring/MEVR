// SPDX-License-Identifier: MIT
#include "core/vr/ScriptedCover.hpp"

#include <cmath>
#include <numbers>

namespace mevr::vr::scripted_cover {

char const* Name(Why why) {
    switch (why) {
    case Why::NoSlot: return "no cover slot the script asks about";
    case Why::TooFar: return "too far from the cover";
    case Why::PastCover: return "out past the cover's front";
    case Why::StandingLow: return "standing at low cover (crouch behind it)";
    case Why::InCover: return "in cover";
    }
    return "?";
}

bool IsTutorialCheck(std::string_view opPath) {
    constexpr std::string_view kWord = "tutorial";
    if (opPath.size() < kWord.size()) {
        return false;
    }
    for (std::size_t i = 0; i + kWord.size() <= opPath.size(); ++i) {
        bool same = true;
        for (std::size_t k = 0; k < kWord.size() && same; ++k) {
            char c = opPath[i + k];
            if (c >= 'A' && c <= 'Z') {
                c = static_cast<char>(c - 'A' + 'a');
            }
            same = c == kWord[k];
        }
        if (same) {
            return true;
        }
    }
    return false;
}

bool TutorialAnswers::Answer(std::string_view opPath, double nowS) {
    std::uint64_t key = 1469598103934665603ull;  // FNV-1a of the path
    for (char const c : opPath) {
        key = (key ^ static_cast<unsigned char>(c)) * 1099511628211ull;
    }
    Op* op = nullptr;
    for (Op& o : ops_) {
        if (o.key == key) {
            op = &o;
            break;
        }
    }
    flipped_ = false;
    if (op == nullptr) {
        op = &ops_[next_];
        next_ = (next_ + 1) % kOps;
        *op = Op{key, nowS, true};
        return true;
    }
    if (nowS - op->atS <= kQuietS) {
        op->answer = !op->answer;
        flipped_ = true;
    } else {
        op->answer = true;
    }
    op->atS = nowS;
    return op->answer;
}

namespace {

// How well a slot fits: the order of the reasons (a better reason wins), then the distance.
int Rank(Why why) {
    switch (why) {
    case Why::InCover: return 4;
    case Why::StandingLow: return 3;
    case Why::PastCover: return 2;
    case Why::TooFar: return 1;
    case Why::NoSlot: return 0;
    }
    return 0;
}

} // namespace

Verdict Judge(Player const& player, std::span<Slot const> slots, Settings const& settings) {
    double const upm = settings.unitsPerMeter > 0.0 ? settings.unitsPerMeter : 100.0;
    Verdict best;
    for (Slot const& slot : slots) {
        if (!slot.enabled || slot.height == Height::None) {
            continue;
        }
        double const dx = player.at.x - slot.at.x;
        double const dy = player.at.y - slot.at.y;
        double const flatM = std::hypot(dx, dy) / upm;
        double const upM = std::abs(player.at.z - slot.at.z) / upm;
        // The slot faces into the cover: how far the player stands past the slot toward it.
        double const yaw = slot.yawDeg * std::numbers::pi / 180.0;
        double const pastM = (dx * std::cos(yaw) + dy * std::sin(yaw)) / upm;
        Verdict v;
        v.id = slot.id;
        v.distanceM = flatM;
        if (flatM > settings.reachM || upM > settings.heightM) {
            v.why = Why::TooFar;
        } else if (pastM > settings.pastM) {
            v.why = Why::PastCover;
        } else if (slot.height == Height::Low && !player.crouched) {
            v.why = Why::StandingLow;
        } else {
            v.why = Why::InCover;
        }
        if (Rank(v.why) > Rank(best.why) || (Rank(v.why) == Rank(best.why) && v.distanceM < best.distanceM)) {
            best = v;
        }
    }
    return best;
}

Entry DecideEntry(EntryAsk const& ask) {
    return ask.noCover && ask.vr && ask.player && ask.inEntry ? Entry::Refused : Entry::Game;
}

} // namespace mevr::vr::scripted_cover
