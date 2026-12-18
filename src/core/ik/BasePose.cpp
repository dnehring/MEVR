// SPDX-License-Identifier: MIT
#include "core/ik/BasePose.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <format>
#include <limits>
#include <string_view>
#include <unordered_map>

namespace mevr::ik::base_pose {

namespace {

bool Finite(Vec3 v) {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

bool Finite(Transform const& t) {
    return Finite(t.translation) && std::isfinite(t.rotation.x) && std::isfinite(t.rotation.y) && std::isfinite(t.rotation.z) &&
        std::isfinite(t.rotation.w) && std::isfinite(t.scale);
}

std::string Lower(std::string_view s) {
    std::string out(s);
    for (char& c : out) {
        if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c - 'A' + 'a');
        }
    }
    return out;
}

// Marks `root` and its subtree with `group` where nothing is marked yet (parents come first).
void MarkSubtree(std::vector<Group>& groups, std::vector<char>& marked, std::span<int const> parents, int root, Group group) {
    int const count = static_cast<int>(parents.size());
    if (root < 0 || root >= count) {
        return;
    }
    std::vector<char> in(static_cast<std::size_t>(count), 0);
    in[static_cast<std::size_t>(root)] = 1;
    for (int i = root; i < count; ++i) {
        int const p = parents[static_cast<std::size_t>(i)];
        if (i != root && !(p >= 0 && p < i && in[static_cast<std::size_t>(p)] != 0)) {
            continue;
        }
        in[static_cast<std::size_t>(i)] = 1;
        if (marked[static_cast<std::size_t>(i)] == 0) {
            groups[static_cast<std::size_t>(i)] = group;
            marked[static_cast<std::size_t>(i)] = 1;
        }
    }
}

bool Below(std::span<int const> parents, int bone, int ancestor) {
    for (int b = bone, guard = 0; b >= 0 && guard < 4096; b = parents[static_cast<std::size_t>(b)], ++guard) {
        if (b == ancestor) {
            return true;
        }
    }
    return false;
}

} // namespace

char const* GroupName(Group group) {
    switch (group) {
    case Group::None: return "none";
    case Group::Root: return "root";
    case Group::Hips: return "hips";
    case Group::Legs: return "legs";
    case Group::Upper: return "upper";
    case Group::Arms: return "arms";
    case Group::Grip: return "grip";
    }
    return "?";
}

bool IsGunBone(std::string const& name) {
    std::string const n = Lower(name);
    return n.starts_with("prop") || n == "lhik" || n == "rhik";
}

std::vector<Group> Classify(Skeleton const& s) {
    int const count = static_cast<int>(s.parents.size());
    if (s.body < 0 || s.body >= count || (!s.names.empty() && static_cast<int>(s.names.size()) != count)) {
        return {};
    }
    for (int i = 0; i < count; ++i) {
        int const p = s.parents[static_cast<std::size_t>(i)];
        if (p >= i) {
            return {};
        }
    }
    std::vector<Group> groups(static_cast<std::size_t>(count), Group::None);
    std::vector<char> marked(static_cast<std::size_t>(count), 0);
    // Kept bones (the camera hooks; God is one of them, so not their subtrees), and everything outside the body's subtree: None.
    for (int k : s.keep) {
        if (k >= 0 && k < count) {
            groups[static_cast<std::size_t>(k)] = Group::None;
            marked[static_cast<std::size_t>(k)] = 1;
        }
    }
    for (int i = 0; i < count; ++i) {
        if (!Below(s.parents, i, s.body)) {
            groups[static_cast<std::size_t>(i)] = Group::None;
            marked[static_cast<std::size_t>(i)] = 1;
        }
    }
    // The gun's bones wherever they hang, then below each hand, then the arms and the legs, then what's between the body's
    // root and the hips.
    for (int i = 0; i < count; ++i) {
        if (!s.names.empty() && marked[static_cast<std::size_t>(i)] == 0 && IsGunBone(s.names[static_cast<std::size_t>(i)])) {
            MarkSubtree(groups, marked, s.parents, i, Group::Grip);
        }
    }
    for (auto const& arm : s.arms) {
        if (!arm || arm->hand < 0 || arm->hand >= count) {
            continue;
        }
        for (int i = arm->hand + 1; i < count; ++i) {
            if (marked[static_cast<std::size_t>(i)] == 0 && Below(s.parents, i, arm->hand)) {
                groups[static_cast<std::size_t>(i)] = Group::Grip;
                marked[static_cast<std::size_t>(i)] = 1;
            }
        }
        MarkSubtree(groups, marked, s.parents, arm->upper, Group::Arms);
    }
    for (auto const& leg : s.legs) {
        if (leg) {
            MarkSubtree(groups, marked, s.parents, leg->upper, Group::Legs);  // both legs before the hips claim what's between
        }
    }
    for (auto const& leg : s.legs) {
        if (!leg) {
            continue;
        }
        // The bones from the hip up to (not including) the body's root, and what else hangs off them.
        for (int b = leg->upper >= 0 && leg->upper < count ? s.parents[static_cast<std::size_t>(leg->upper)] : -1, guard = 0;
             b >= 0 && b != s.body && guard < 4096; b = s.parents[static_cast<std::size_t>(b)], ++guard) {
            if (marked[static_cast<std::size_t>(b)] == 0) {
                MarkSubtree(groups, marked, s.parents, b, Group::Hips);
            }
        }
    }
    groups[static_cast<std::size_t>(s.body)] = marked[static_cast<std::size_t>(s.body)] != 0 && groups[static_cast<std::size_t>(s.body)] == Group::None
        ? Group::None
        : Group::Root;
    marked[static_cast<std::size_t>(s.body)] = 1;
    for (int i = 0; i < count; ++i) {
        if (marked[static_cast<std::size_t>(i)] == 0) {
            groups[static_cast<std::size_t>(i)] = Group::Upper;
        }
    }
    return groups;
}

Base Capture(std::span<Transform const> pose, std::span<int const> parents) {
    Base base;
    if (pose.size() != parents.size()) {
        return base;
    }
    int const count = static_cast<int>(pose.size());
    base.relative.assign(pose.size(), Transform{});
    base.valid.assign(pose.size(), 0);
    for (int i = 0; i < count; ++i) {
        int const p = parents[static_cast<std::size_t>(i)];
        if (p >= i) {
            return {};
        }
        if (p < 0) {
            continue;
        }
        Transform const r = Relative(pose[static_cast<std::size_t>(i)], pose[static_cast<std::size_t>(p)]);
        if (Finite(r)) {
            base.relative[static_cast<std::size_t>(i)] = r;
            base.valid[static_cast<std::size_t>(i)] = 1;
        }
    }
    return base;
}

Transform Blend(Transform const& a, Transform const& b, double t) {
    double const w = std::clamp(std::isfinite(t) ? t : 0.0, 0.0, 1.0);
    if (w <= 0.0) {
        return a;
    }
    if (w >= 1.0) {
        return b;
    }
    Transform out;
    out.translation = a.translation + (b.translation - a.translation) * w;
    out.scale = a.scale + (b.scale - a.scale) * w;
    Quat q = b.rotation;
    double const dot = a.rotation.x * q.x + a.rotation.y * q.y + a.rotation.z * q.z + a.rotation.w * q.w;
    if (dot < 0.0) {
        q = {-q.x, -q.y, -q.z, -q.w};
    }
    double const d = std::clamp(std::abs(dot), -1.0, 1.0);
    double const theta = std::acos(d);
    if (theta < 1e-6) {
        out.rotation = Normalize(Quat{a.rotation.x + (q.x - a.rotation.x) * w, a.rotation.y + (q.y - a.rotation.y) * w,
            a.rotation.z + (q.z - a.rotation.z) * w, a.rotation.w + (q.w - a.rotation.w) * w});
    } else {
        double const s = std::sin(theta);
        double const ka = std::sin((1.0 - w) * theta) / s;
        double const kb = std::sin(w * theta) / s;
        out.rotation = Normalize(Quat{a.rotation.x * ka + q.x * kb, a.rotation.y * ka + q.y * kb, a.rotation.z * ka + q.z * kb,
            a.rotation.w * ka + q.w * kb});
    }
    return out;
}

Result Apply(std::span<Transform> pose, std::span<int const> parents, std::span<Group const> groups, Base const& base, Weights w, Vec3 up) {
    Result result;
    std::size_t const n = pose.size();
    if (parents.size() != n || groups.size() != n || base.relative.size() != n || base.valid.size() != n) {
        return result;
    }
    auto weightOf = [&](Group g) {
        double v = 0.0;
        switch (g) {
        case Group::Root:
        case Group::Hips:
        case Group::Legs: v = w.legs; break;
        case Group::Upper:
        case Group::Arms: v = w.upper; break;
        case Group::Grip: v = w.grip; break;
        case Group::None: v = 0.0; break;
        }
        return std::clamp(std::isfinite(v) ? v : 0.0, 0.0, 1.0);
    };
    thread_local std::vector<Transform> animated;
    thread_local std::vector<char> changed;
    thread_local std::vector<char> below;
    animated.assign(pose.begin(), pose.end());
    changed.assign(n, 0);
    int body = -1;
    for (std::size_t i = 0; i < n; ++i) {
        int const p = parents[i];
        if (p >= static_cast<int>(i)) {
            return {};
        }
        if (groups[i] == Group::Root && body < 0) {
            body = static_cast<int>(i);
        }
        if (p < 0) {
            continue;
        }
        double const wi = base.valid[i] != 0 ? weightOf(groups[i]) : 0.0;
        bool const parentChanged = changed[static_cast<std::size_t>(p)] != 0;
        if (wi <= 0.0 && !parentChanged) {
            continue;  // exactly as animated
        }
        Transform const anim = Relative(animated[i], animated[static_cast<std::size_t>(p)]);
        Transform rel = anim;
        if (wi > 0.0) {
            Transform target = base.relative[i];
            if (groups[i] == Group::Root) {
                // Its place stays the animation's (the slide sets it), unless a seat's frame holds it (rootPlace).
                double const place = SafeClamp(w.rootPlace, 0.0, 1.0, 0.0);
                target.translation = anim.translation + (base.relative[i].translation - anim.translation) * place;
                target.scale = anim.scale;
            }
            rel = Blend(anim, target, wi);
            ++result.bones;
        }
        Transform const next = Compose(rel, pose[static_cast<std::size_t>(p)]);
        if (!Finite(next)) {
            continue;
        }
        pose[i] = next;
        changed[i] = 1;
        if (result.firstBone < 0) {
            result.firstBone = static_cast<int>(i);
        }
    }
    // The feet on the animated floor.
    double const legs = weightOf(Group::Legs);
    Vec3 const u = Normalize(up, {0.0, 0.0, 1.0});
    if (body >= 0 && legs > 0.0 && w.feetOnFloor) {
        double animFloor = std::numeric_limits<double>::infinity();
        double newFloor = std::numeric_limits<double>::infinity();
        for (std::size_t i = 0; i < n; ++i) {
            if (groups[i] == Group::None) {
                continue;
            }
            animFloor = (std::min)(animFloor, Dot(animated[i].translation, u));
            newFloor = (std::min)(newFloor, Dot(pose[i].translation, u));
        }
        if (std::isfinite(animFloor) && std::isfinite(newFloor)) {
            double const shift = (animFloor - newFloor) * legs;
            if (std::abs(shift) > 1e-9) {
                // Single O(N) parents-first pass replaces repeated O(depth) Below() ancestor walks.
                below.assign(n, 0);
                below[static_cast<std::size_t>(body)] = 1;
                for (std::size_t i = static_cast<std::size_t>(body) + 1u; i < n; ++i) {
                    int const p = parents[i];
                    below[i] = p >= 0 ? below[static_cast<std::size_t>(p)] : 0;
                }
                for (std::size_t i = static_cast<std::size_t>(body); i < n; ++i) {
                    if (below[i] != 0) {
                        pose[i].translation = pose[i].translation + u * shift;
                        if (groups[i] != Group::None) {
                            changed[i] = 1;
                        }
                    }
                }
                result.floorShift = shift;
                result.firstBone = result.firstBone < 0 ? body : (std::min)(result.firstBone, body);
            }
        }
    }
    result.ok = true;
    return result;
}

Base Seated(Base const& standing, Base const& seat, std::span<Group const> groups) {
    std::size_t const n = groups.size();
    if (standing.relative.size() != n || standing.valid.size() != n || seat.relative.size() != n || seat.valid.size() != n) {
        return {};
    }
    Base out = standing;
    for (std::size_t i = 0; i < n; ++i) {
        // Only the body's root's place: the seat's place and height. Its turn, the hips and the legs stay the standing base's (the
        // game's sitting pose never plays; the legs sit by leg IK, the facing is the player's).
        if (groups[i] == Group::Root && seat.valid[i] != 0) {
            out.relative[i].translation = seat.relative[i].translation;
            if (standing.valid[i] == 0) {
                out.relative[i].rotation = seat.relative[i].rotation;
                out.relative[i].scale = seat.relative[i].scale;
            }
            out.valid[i] = 1;
        }
    }
    return out;
}

char const* MovingLegsName(MovingLegs legs) {
    switch (legs) {
    case MovingLegs::Animation: return "animation";
    case MovingLegs::Base: return "base";
    case MovingLegs::Steps: return "steps";
    }
    return "?";
}

double LegsWeight(double groundSpeed, MovingLegs moving, double still, double movingSpeed) {
    if (moving == MovingLegs::Base || moving == MovingLegs::Steps) {
        return 1.0;
    }
    if (!std::isfinite(groundSpeed)) {
        return 0.0;
    }
    if (groundSpeed <= still) {
        return 1.0;
    }
    if (groundSpeed >= movingSpeed || movingSpeed <= still) {
        return 0.0;
    }
    return 1.0 - (groundSpeed - still) / (movingSpeed - still);
}

double StepWeight(double current, double target, double deltaSeconds, double perSecond) {
    if (!std::isfinite(target)) {
        return current;
    }
    if (!std::isfinite(current)) {
        return target;
    }
    double const step = std::isfinite(deltaSeconds) && deltaSeconds > 0.0 ? deltaSeconds * perSecond : 0.0;
    if (current < target) {
        return (std::min)(target, current + step);
    }
    return (std::max)(target, current - step);
}

std::string Format(Base const& base, std::span<std::string const> names) {
    std::string out;
    std::size_t const n = (std::min)(base.relative.size(), names.size());
    for (std::size_t i = 0; i < n; ++i) {
        if (base.valid[i] == 0) {
            continue;
        }
        Transform const& t = base.relative[i];
        out += std::format("{} {} {} {} {} {} {} {} {}\n", names[i], t.translation.x, t.translation.y, t.translation.z, t.rotation.x,
            t.rotation.y, t.rotation.z, t.rotation.w, t.scale);
    }
    return out;
}

std::optional<Base> Parse(std::string const& text, std::span<std::string const> names, std::span<int const> parents, double minFraction) {
    if (names.size() != parents.size()) {
        return std::nullopt;
    }
    std::unordered_map<std::string, std::size_t> index;
    for (std::size_t i = 0; i < names.size(); ++i) {
        index.emplace(Lower(names[i]), i);
    }
    Base base;
    base.relative.assign(names.size(), Transform{});
    base.valid.assign(names.size(), 0);
    std::size_t found = 0;
    std::string_view rest(text);
    while (!rest.empty()) {
        std::size_t const eol = rest.find('\n');
        std::string_view line = rest.substr(0, eol);
        rest = eol == std::string_view::npos ? std::string_view{} : rest.substr(eol + 1);
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) {
            line.remove_suffix(1);
        }
        std::size_t const space = line.find(' ');
        if (space == std::string_view::npos) {
            continue;
        }
        auto const it = index.find(Lower(line.substr(0, space)));
        if (it == index.end()) {
            continue;
        }
        double v[8] = {};
        char const* p = line.data() + space;
        char const* const end = line.data() + line.size();
        bool ok = true;
        for (double& x : v) {
            while (p < end && *p == ' ') {
                ++p;
            }
            auto const r = std::from_chars(p, end, x);
            if (r.ec != std::errc{}) {
                ok = false;
                break;
            }
            p = r.ptr;
        }
        if (!ok) {
            continue;
        }
        Transform t;
        t.translation = {v[0], v[1], v[2]};
        t.rotation = Normalize(Quat{v[3], v[4], v[5], v[6]});
        t.scale = v[7];
        if (!Finite(t) || base.valid[it->second] != 0) {
            continue;
        }
        base.relative[it->second] = t;
        base.valid[it->second] = 1;
        ++found;
    }
    std::size_t withParent = 0;
    for (int p : parents) {
        withParent += p >= 0 ? 1 : 0;
    }
    if (withParent == 0 || static_cast<double>(found) < minFraction * static_cast<double>(withParent)) {
        return std::nullopt;
    }
    return base;
}

} // namespace mevr::ik::base_pose
