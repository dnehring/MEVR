// SPDX-License-Identifier: MIT
#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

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

// What the panel does with a frame that comes after its refresh was due (research/125 "Late frames"). SteamVR's own direct
// mode (the PS VR2, the Beyond) reprojects and lets a late app run at its own rate; driver direct mode does not, so a
// driver that holds a late frame to the next vsync makes SteamVR throttle the app to half rate.
enum class LatePolicy {
    Hold,      // a fixed grid: a late frame waits for the next vsync (a panel; the default)
    Adaptive,  // a variable refresh: a late frame scans out at once and the next refresh is a period after it
    Free,      // Adaptive, and a present that repeats the last frame (the compositor timed out) returns at once, once
};
std::optional<LatePolicy> ParseLatePolicy(std::string_view name);
char const* LatePolicyName(LatePolicy policy);

// The panel's refresh decisions for each present: when the driver's PostPresent returns. Pure, so the policies are tested.
class PanelPacer {
public:
    PanelPacer(double originSeconds, double periodSeconds, LatePolicy policy)
        : clock_(originSeconds, periodSeconds), policy_(policy), lastScan_(originSeconds) {}

    struct Wake {
        double at = 0;           // return from PostPresent at this time
        bool scanned = true;     // the frame scans out at `at` (false: a repeat let through at once)
        bool late = false;       // it came after the refresh was due
        std::int64_t skipped = 0;  // Hold: whole vsyncs passed without a new frame
        bool doubled = false;    // Hold: a second present for one vsync (it waits for the next)
    };
    // A present at `now`; `repeat`: the compositor presented the same frame as last time.
    Wake Present(double now, bool repeat);
    LatePolicy Policy() const { return policy_; }

private:
    VsyncClock clock_;
    LatePolicy policy_;
    std::int64_t lastIndex_ = -1;  // Hold
    double lastScan_;              // Adaptive, Free
    bool repeatPassed_ = false;    // Free: a repeat already returned at once since the last scan
};

// The head of a pose recording (.mevrrec, core/vr/PoseRecording.hpp: read here without OpenXR's headers), played by the
// driver so SteamVR's own tracking moves (research/125 "The head through SteamVR"). The head is the middle of the two eye
// views, its orientation the left view's; positions and orientations are in the recording's LOCAL space, which matches
// OpenVR's axes (+Y up, -Z forward, meters).
struct HeadPose {
    double q[4] = {0, 0, 0, 1};      // x, y, z, w
    double p[3] = {0, 0, 0};         // meters
    double velocity[3] = {0, 0, 0};  // meters a second
    double angularVelocity[3] = {0, 0, 0};  // radians a second, about the world axes
};

struct HeadTrack {
    struct Key {
        std::int64_t timeNs = 0;
        double q[4] = {0, 0, 0, 1};
        double p[3] = {0, 0, 0};
    };
    std::vector<Key> keys;  // only the frames whose head was valid, times from the first frame
    std::int64_t periodNs = 0;  // a loop's period: the duration plus one mean frame step (the last key to the first again)
    bool seamless = false;      // the last key is about one step from the first (a full turn): the loop has no jump
    std::int64_t DurationNs() const { return keys.empty() ? 0 : keys.back().timeNs - keys.front().timeNs; }
};

// Reads the head from a recording's bytes; nullopt and `error` when it isn't one or no frame has a valid head.
std::optional<HeadTrack> ReadHeadTrack(std::uint8_t const* data, std::size_t size, std::string* error = nullptr);

// The head `timeNs` after the first key: positions interpolated, orientations shortest-path nlerped; with `loop`, times
// wrap at `periodNs`, the last key moving on to the first over one frame step (else past the end: the last key).
// Velocities from the poses 5 ms either side; none across a loop's seam whose ends are apart (a jump), kept across a
// seamless one.
HeadPose SampleHead(HeadTrack const& track, std::int64_t timeNs, bool loop);

} // namespace mevr::vr::fake_headset
