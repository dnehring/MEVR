// SPDX-License-Identifier: MIT
#include "game/HandsTrace.hpp"

#include "core/Ini.hpp"
#include "core/Log.hpp"
#include "core/vr/Controllers.hpp"
#include "core/vr/HostView.hpp"
#include "engine/BonePose.hpp"
#include "engine/Skeleton.hpp"
#include "game/BodyBase.hpp"
#include "game/HandTargets.hpp"
#include "game/ViewAnchor.hpp"

#include <Windows.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <format>
#include <limits>
#include <numbers>
#include <sstream>

namespace mevr::game::hands_trace {
namespace {

struct Goals {
    bool valid = false;
    ue3::Object const* mesh = nullptr;
    std::array<int, 2> bones{-1, -1};
    ik::Affine componentToWorld;
    engine::TrackingFrame frame;
    std::array<std::optional<ik::Vec3>, 2> wrists;     // where the controllers were (the goals' own frame)
    std::array<std::optional<ik::Vec3>, 2> published;  // what the writer was given (moved into the predicted frame)
};

struct Trace {
    std::FILE* file = nullptr;
    std::string path;
    double seconds = 0.0;
    LARGE_INTEGER frequency{};
    LARGE_INTEGER start{};
    std::uint64_t rows = 0;
};

Trace gTrace;
Goals gGoals;  // the last tick's, drawn in the frame since

void Close(char const* why) {
    if (gTrace.file == nullptr) {
        return;
    }
    std::fclose(gTrace.file);
    log::Info("arm IK: hands trace {} ({} rows): {}", why, gTrace.rows, gTrace.path);
    gTrace = Trace{};
}

std::string Xyz(XrVector3f const& v) {
    return std::format(",{:.5f},{:.5f},{:.5f}", v.x, v.y, v.z);
}

std::string Empty3() {
    return ",,,";
}

} // namespace

void NoteGoals(ue3::Object const* mesh, std::array<int, 2> const& handBones, ik::Affine const& componentToWorld,
    engine::TrackingFrame const& frame, std::array<std::optional<ik::Vec3>, 2> const& wrists,
    std::array<std::optional<ik::Vec3>, 2> const& published) {
    if (gTrace.file == nullptr) {
        gGoals.valid = false;
        return;
    }
    gGoals.valid = true;
    gGoals.mesh = mesh;
    gGoals.bones = handBones;
    gGoals.componentToWorld = componentToWorld;
    gGoals.frame = frame;
    gGoals.wrists = wrists;
    gGoals.published = published;
}

void NoGoals() {
    gGoals.valid = false;
}

bool Running() {
    return gTrace.file != nullptr;
}

void Tick(ue3::Object* mesh, double deltaSeconds) {
    if (gTrace.file == nullptr) {
        return;
    }
    LARGE_INTEGER now{};
    QueryPerformanceCounter(&now);
    double const t = static_cast<double>(now.QuadPart - gTrace.start.QuadPart) / static_cast<double>(gTrace.frequency.QuadPart);
    if (t >= gTrace.seconds) {
        Close("done");
        return;
    }
    Goals const goals = gGoals;
    gGoals.valid = false;  // used once: the next row needs this tick's
    auto frame = view_anchor::BodyFrame();
    if (frame && goals.valid) {
        frame->unitsPerMeter = goals.frame.unitsPerMeter;  // the scale arm IK mapped the controllers at (hand_targets::Current)
    }
    vr::controllers::State const controllers = vr::controllers::Latest();
    vr::host_view::State const view = vr::host_view::Latest();
    engine::bone_pose::StepStats const step = engine::bone_pose::GetStepStats();
    ULONGLONG const ms = GetTickCount64();
    std::string row = std::format("{:.6f},{:.6f},{},{},{},{},{},{},{},{:.3f},{}", t, deltaSeconds, view.sequence,
        view.valid ? static_cast<long long>(ms - view.timeMs) : -1LL, controllers.sequence,
        controllers.active ? static_cast<long long>(ms - controllers.timeMs) : -1LL, engine::bone_pose::TotalWrites(),
        body_base::On() ? 1 : 0, goals.valid && goals.mesh == mesh ? 1 : 0, step.lastAnchorUnits, step.lastCorrected ? 1 : 0);
    bool const usable = mesh != nullptr && frame.has_value();
    ik::Affine const l2w = usable ? engine::skeleton::LocalToWorld(mesh) : ik::Affine{};
    if (usable) {
        double const yaw = std::atan2(l2w.m[0][1], l2w.m[0][0]) * 180.0 / std::numbers::pi;
        row += std::format(",{:.3f},{:.3f},{:.3f},{:.3f},{:.3f},{:.3f},{:.3f}", l2w.m[3][0], l2w.m[3][1], l2w.m[3][2], yaw,
            frame->headWorld.x, frame->headWorld.y, frame->headWorld.z);
    } else {
        row += ",,,,,,,";
    }
    // The torso's last solve (research/29 "The turn past half a circle"): the body's turn, the spine's twist, the turn wanted.
    if (auto const torso = engine::bone_pose::LatestTorso(); torso && torso->ok) {
        row += std::format(",{:.2f},{:.2f},{:.2f}", torso->bodyTurnDegrees, torso->twistDegrees, torso->wantedTurnDegrees);
    } else {
        row += ",,,";
    }
    // The forearm's twist (research/14 "The forearm's twist"), degrees, per arm: the animated hand's angle on its forearm, the
    // controller's, the roll arm IK added between them, what each twist bone took (from the elbow) and what the wrist kept.
    std::array<engine::bone_pose::ForearmTwistSample, 2> const twists = engine::bone_pose::LatestForearmTwist();
    std::string twistColumns;
    for (int side : {0, 1}) {
        ik::forearm_twist::Result const& tw = twists[static_cast<std::size_t>(side)].result;
        if (twists[static_cast<std::size_t>(side)].valid && tw.measured) {
            constexpr double kDeg = 180.0 / std::numbers::pi;
            double const none = std::numeric_limits<double>::quiet_NaN();
            twistColumns += std::format(",{:.2f},{:.2f},{:.2f},{:.2f},{:.2f},{:.2f},{:.2f},{:.2f},{:.2f}", tw.hasAngles ? tw.animated * kDeg : none,
                tw.hasAngles ? tw.hand * kDeg : none,
                tw.added * kDeg, tw.turned[0] * kDeg, tw.turned[1] * kDeg, tw.atWrist * kDeg, tw.animatedHandTwist * kDeg,
                tw.animatedBoneTwist[0] * kDeg, tw.animatedBoneTwist[1] * kDeg);
        } else {
            twistColumns += ",,,,,,,,,";
        }
    }
    for (int side : {0, 1}) {
        // Drawn: the pose the writer wrote into the frame just drawn, through the mesh's LocalToWorld as drawn.
        bool const same = usable && goals.valid && goals.mesh == mesh && goals.bones[side] >= 0;
        std::optional<engine::UnrealVector> drawn;
        if (same) {
            drawn = engine::skeleton::BoneLocation(mesh, goals.bones[side], engine::skeleton::Space::World);
        }
        row += drawn ? Xyz(engine::ToTracking(*frame, *drawn)) : Empty3();
        // The goal as published (in the frame it was computed in: the controllers then), and carried by the mesh's move since.
        if (same && goals.wrists[side] && goals.published[side]) {
            ik::Vec3 const thenWorld = ik::TransformPoint(goals.componentToWorld, *goals.wrists[side]);
            row += Xyz(engine::ToTracking(goals.frame, {thenWorld.x, thenWorld.y, thenWorld.z}));
            ik::Vec3 const carried = ik::TransformPoint(l2w, *goals.published[side]);
            row += Xyz(engine::ToTracking(*frame, {carried.x, carried.y, carried.z}));
        } else {
            row += Empty3() + Empty3();
        }
        // The controller's wrist now (this tick's sample, in this tick's frame: what the next frame's goal will be).
        vr::controllers::Hand const& hand = side == 0 ? controllers.left : controllers.right;
        if (usable && controllers.active && hand.gripValid) {
            row += Xyz(engine::ToTracking(*frame, hand_targets::WristFromGrip(*frame, hand.grip)));
        } else {
            row += Empty3();
        }
    }
    row += twistColumns;
    row += '\n';
    std::fputs(row.c_str(), gTrace.file);
    ++gTrace.rows;
}

std::string Command(std::string const& args) {
    std::istringstream words(args);
    double seconds = 10.0;
    std::string label;
    words >> seconds >> label;
    label.erase(std::remove_if(label.begin(), label.end(), [](char c) { return !std::isalnum(static_cast<unsigned char>(c)) && c != '-'; }),
        label.end());
    if (!std::isfinite(seconds)) seconds = 10.0;
    seconds = std::clamp(seconds, 1.0, 120.0);
    Close("replaced");
    gGoals.valid = false;
    wchar_t buffer[MAX_PATH] = {};
    if (GetEnvironmentVariableW(L"LOCALAPPDATA", buffer, MAX_PATH) == 0) {
        return "arm IK: no LOCALAPPDATA";
    }
    std::filesystem::path const folder = std::filesystem::path(buffer) / L"MEVR";
    std::error_code ec;
    std::filesystem::create_directories(folder, ec);
    SYSTEMTIME st{};
    GetLocalTime(&st);
    std::filesystem::path const file = folder / std::format(L"hands-trace-{:04}-{:02}-{:02}_{:02}-{:02}-{:02}{}{}.csv", st.wYear,
        st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond, label.empty() ? L"" : L"-", std::wstring(label.begin(), label.end()));
    std::FILE* f = nullptr;
    if (_wfopen_s(&f, file.c_str(), L"w") != 0 || f == nullptr) {
        return "arm IK: can't write the hands trace file";
    }
    std::string header = "t,dt,viewSeq,viewAgeMs,ctlSeq,ctlAgeMs,writes,basePose,goals,stepUnits,stepCorrected,meshX,meshY,meshZ,meshYaw,"
                         "headX,headY,headZ,bodyTurn,twist,wantedTurn";
    for (char const* side : {"l", "r"}) {
        for (char const* what : {"Drawn", "Goal", "Carried", "Ctl"}) {
            header += std::format(",{0}{1}X,{0}{1}Y,{0}{1}Z", side, what);
        }
    }
    for (char const* side : {"l", "r"}) {
        header += std::format(",{0}TwistAnimated,{0}TwistHand,{0}TwistAdded,{0}Twist1,{0}Twist2,{0}TwistWrist,{0}AnimHandTwist,"
                              "{0}AnimTwist1,{0}AnimTwist2", side);
    }
    header += '\n';
    std::fputs(header.c_str(), f);
    gTrace.file = f;
    gTrace.path = ini::Utf8(file);
    gTrace.seconds = seconds;
    QueryPerformanceFrequency(&gTrace.frequency);
    QueryPerformanceCounter(&gTrace.start);
    log::Info("arm IK: hands trace for {:.0f} s: {}", seconds, gTrace.path);
    return std::format("arm IK: tracing the hands {:.0f} s to {}", seconds, gTrace.path);
}

void Shutdown() {
    Close("closed at shutdown");
    gGoals = Goals{};
}

} // namespace mevr::game::hands_trace
