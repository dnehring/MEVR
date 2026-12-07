// SPDX-License-Identifier: MIT
#include "core/vr/FakeHeadset.hpp"

#include "core/Json.hpp"

#include <cmath>

namespace mevr::vr::fake_headset {

namespace {

constexpr double kPi = 3.14159265358979323846;

bool InRange(double v, double lo, double hi) { return v >= lo && v <= hi; }

bool Fail(std::string* error, std::string text) {
    if (error) {
        *error = std::move(text);
    }
    return false;
}

} // namespace

std::optional<Profile> ParseProfile(std::string_view json, std::string* error) {
    auto const root = mevr::json::Parse(json, error);
    if (!root) {
        return std::nullopt;
    }
    if (!root->IsObject()) {
        Fail(error, "a profile is a JSON object");
        return std::nullopt;
    }
    Profile p;
    p.name = root->String("name", p.name);
    p.model = root->String("model", p.model);
    p.manufacturer = root->String("manufacturer", p.manufacturer);
    p.trackingSystem = root->String("trackingSystem", p.trackingSystem);
    p.serial = root->String("serial", p.serial);
    double const eyeW = root->Number("eyeWidth", p.eyeWidth);
    double const eyeH = root->Number("eyeHeight", p.eyeHeight);
    double const panelW = root->Number("panelWidth", 0);
    double const panelH = root->Number("panelHeight", 0);
    p.hz = root->Number("hz", p.hz);
    p.ipdMeters = root->Number("ipdMm", p.ipdMeters * 1000.0) / 1000.0;
    p.secondsFromVsyncToPhotons = root->Number("vsyncToPhotonsMs", p.secondsFromVsyncToPhotons * 1000.0) / 1000.0;
    auto const& fov = root->Get("fovDeg");
    p.fov.out = fov.Number("out", p.fov.out);
    p.fov.in = fov.Number("in", p.fov.in);
    p.fov.up = fov.Number("up", p.fov.up);
    p.fov.down = fov.Number("down", p.fov.down);
    p.compositeCopy = root->String("composite", "copy") != "none";
    p.provisional = root->Bool("provisional", false);
    if (!InRange(eyeW, 64, 8192) || !InRange(eyeH, 64, 8192) || !InRange(panelW, 0, 16384) || !InRange(panelH, 0, 16384)) {
        Fail(error, "eye or panel size out of range");
        return std::nullopt;
    }
    if (!InRange(p.hz, 30, 240) || !InRange(p.ipdMeters, 0.04, 0.08) || !InRange(p.secondsFromVsyncToPhotons, 0, 0.05)) {
        Fail(error, "hz, ipdMm or vsyncToPhotonsMs out of range");
        return std::nullopt;
    }
    for (double a : {p.fov.out, p.fov.in, p.fov.up, p.fov.down}) {
        if (!InRange(a, 5, 85)) {
            Fail(error, "a fovDeg half-angle is out of 5-85");
            return std::nullopt;
        }
    }
    p.eyeWidth = static_cast<std::uint32_t>(eyeW);
    p.eyeHeight = static_cast<std::uint32_t>(eyeH);
    p.panelWidth = panelW > 0 ? static_cast<std::uint32_t>(panelW) : 2 * p.eyeWidth;
    p.panelHeight = panelH > 0 ? static_cast<std::uint32_t>(panelH) : p.eyeHeight;
    return p;
}

Tangents ProjectionRaw(EyeFov const& f, bool rightEye) {
    auto const t = [](double deg) { return static_cast<float>(std::tan(deg * kPi / 180.0)); };
    Tangents r;
    r.left = -(rightEye ? t(f.in) : t(f.out));
    r.right = rightEye ? t(f.out) : t(f.in);
    r.top = -t(f.up);
    r.bottom = t(f.down);
    return r;
}

std::int64_t VsyncClock::IndexAfter(double now) const {
    double const k = std::floor((now - origin_) / period_) + 1.0;
    return static_cast<std::int64_t>(k);
}

} // namespace mevr::vr::fake_headset
