// SPDX-License-Identifier: MIT
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

// The pure half of our SteamVR fake-headset driver (tools/fake-headset-driver, research/125): a headset profile read from
// JSON, the projection tangents SteamVR asks for, and the clock that stands in for a panel's vsync. Unit-tested in
// tests/Main.cpp (TestFakeHeadset); nothing here knows OpenVR.
namespace mevr::vr::fake_headset {

// One eye's half-angles in degrees, as a headset reports them for the LEFT eye: `out` toward the temple, `in` toward the
// nose. The right eye mirrors them.
struct EyeFov {
    double out = 50.0, in = 45.0, up = 50.0, down = 50.0;
};

struct Profile {
    std::string name;            // the file's own name for it ("psvr2")
    std::string model = "MEVR fake headset";
    std::string manufacturer = "MEVR";
    std::string trackingSystem = "mevrfake";
    std::string serial = "MEVRFAKE-0001";
    std::uint32_t eyeWidth = 2160, eyeHeight = 2160;  // the recommended render size, one eye
    std::uint32_t panelWidth = 0, panelHeight = 0;    // both eyes side by side (0: twice the eye width, the eye height)
    double hz = 90.0;
    double ipdMeters = 0.064;
    double secondsFromVsyncToPhotons = 0.011;
    EyeFov fov;
    bool compositeCopy = true;   // copy both eyes into a panel-sized texture each present (the compositor's last pass)
    bool provisional = false;    // numbers not taken from a real session of the headset
};

// Reads a profile; nullopt and `error` when the JSON is invalid or a number is out of range.
std::optional<Profile> ParseProfile(std::string_view json, std::string* error = nullptr);

// SteamVR's GetProjectionRaw for one eye: tangents, left and top negative (OpenVR's convention, y down).
struct Tangents {
    float left = -1, right = 1, top = -1, bottom = 1;
};
Tangents ProjectionRaw(EyeFov const& leftEyeFov, bool rightEye);

// A panel's vsync from a clock: vsyncs at origin + k * period. `NextAfter(now)` is the first vsync strictly after `now`;
// a frame presented late lands on a later vsync (whole periods skipped, as a panel does).
class VsyncClock {
public:
    VsyncClock(double originSeconds, double periodSeconds) : origin_(originSeconds), period_(periodSeconds) {}
    double Period() const { return period_; }
    std::int64_t IndexAfter(double now) const;           // k of the first vsync strictly after `now`
    double TimeOf(std::int64_t index) const { return origin_ + static_cast<double>(index) * period_; }
    double NextAfter(double now) const { return TimeOf(IndexAfter(now)); }

private:
    double origin_;
    double period_;
};

} // namespace mevr::vr::fake_headset
