// SPDX-License-Identifier: MIT
#include "game/CameraProbe.hpp"

#include "core/Ini.hpp"
#include "core/Log.hpp"
#include "core/ik/CameraHook.hpp"
#include "core/ik/BoneNames.hpp"
#include "engine/Skeleton.hpp"
#include "game/HeadTracking.hpp"
#include "game/Player.hpp"
#include "ue3/Handles.hpp"

#include <Windows.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <format>
#include <numbers>
#include <sstream>
#include <string>

namespace mevr::game::camera_probe {
namespace {

#if defined(MEVR_GAME_LE1) || defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)

// `mevr camera trace <seconds>`: one CSV row a mod tick (an idle sway report, 2026-11-14; ME3 too since 2026-11-17, lane FP3).
ue3::FieldRef gActorVelocity{"Engine.Actor", "Velocity", ue3::kEveryGame};
#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
// On the sequels each row also has the camera mode's bCollisionEnabled (and the one an interpolation blends to): Halcyon's
// first person clears it on the mode it writes, the parity ledger's G12 (research/trilogy-first-person.md).
ue3::ClassRef gTraceCameraBase{"SFXGame.SFXCameraNativeBase", ue3::kEveryGame};
ue3::ClassRef gTraceCameraMode{"SFXGame.SFXCameraMode", ue3::kEveryGame};
ue3::ClassRef gTraceInterpolate{"SFXGame.SFXCameraMode_Interpolate", ue3::kEveryGame};
ue3::FieldRef gTraceCurrentMode{"SFXGame.SFXCameraNativeBase", "CurrentCameraMode", ue3::kEveryGame};
ue3::FieldRef gTraceInterpolateTo{"SFXGame.SFXCameraMode_Interpolate", "To", ue3::kEveryGame};
ue3::FieldRef gTraceCollision{"SFXGame.SFXCameraMode", "bCollisionEnabled", ue3::kEveryGame};

// A camera mode's bCollisionEnabled: 1, 0, or -1 (no mode, or not an SFXCameraMode: ME3's galaxy behaviour sits there too).
int ModeCollision(ue3::Object* mode) {
    if (mode == nullptr || !ue3::runtime::IsAlive(mode) || !ue3::IsA(mode, gTraceCameraMode)) {
        return -1;
    }
    std::optional<bool> const on = gTraceCollision.ReadBool(mode);
    return on ? (*on ? 1 : 0) : -1;
}
#endif
// The arms and the gun's bone last (research/76 section 14, lane BETA10: the cast's motion on the arms and the gun in the hand,
// `skeleton-audit.py --still --arms`).
constexpr char const* kTraceBones[] = {"Camera", "God", "Root", "Pelvis", "LowerBack", "Chest2", "Neck", "Head", "LeftCollar",
    "RightCollar", "LeftHip", "RightHip", "LeftAnkle", "RightAnkle", "LeftShoulder", "RightShoulder", "LeftElbow", "RightElbow",
    "LeftWrist", "RightWrist", "Prop01"};
constexpr int kTraceBoneCount = static_cast<int>(sizeof(kTraceBones) / sizeof(kTraceBones[0]));
constexpr int kTraceWorldBones[] = {3, 12, 13};  // Pelvis, LeftAnkle, RightAnkle: also written in the world
struct Trace {
    std::FILE* file = nullptr;
    std::string path;
    LARGE_INTEGER start{}, frequency{};
    double seconds = 0.0;
    ue3::Object* mesh = nullptr;
    int bones[kTraceBoneCount] = {};
    std::uint64_t rows = 0;
};
Trace gTrace;

std::string PortraitEyes(std::istringstream& words) {
    std::string className, pathFilter;
    if (!(words >> className >> pathFilter)) return "usage: mevr camera eyes <Class> <actor path filter>";
    auto& reflection = ue3::runtime::Get();
    auto* const actorClass = reflection.FindClass(className);
    if (actorClass == nullptr) return "camera eyes: actor class unavailable";
#if defined(MEVR_GAME_LE3)
    static ue3::ClassRef stuntClass{"SFXGame.SFXStuntActor", ue3::kEveryGame};
    static ue3::FieldRef stuntHead{"SFXGame.SFXStuntActor", "HeadMesh", ue3::kEveryGame};
    static ue3::FieldRef stuntBody{"SFXGame.SFXStuntActor", "BodyMesh", ue3::kEveryGame};
#endif
    ue3::Object* actor = nullptr;
    for (int i = 0, count = reflection.ObjectCount(); i < count; ++i) {
        auto* const candidate = reflection.ObjectAt(i);
        if (candidate == nullptr || !reflection.IsAlive(candidate) || !reflection.IsA(candidate, actorClass)) continue;
#if defined(MEVR_GAME_LE3)
        if (!player::IsBioPawn(candidate) && !ue3::IsA(candidate, stuntClass)) continue;
#else
        if (!player::IsBioPawn(candidate)) continue;
#endif
        auto const name = reflection.FullName(candidate);
        if (name.find("Default__") != std::string::npos || name.find(pathFilter) == std::string::npos) continue;
        if (actor != nullptr) return "camera eyes: multiple matching actors";
        actor = candidate;
    }
    if (actor == nullptr) return "camera eyes: no matching actor";
#if defined(MEVR_GAME_LE1)
    static ue3::FieldRef headMesh{"SFXGame.BioPawn", "m_oHeadMesh", ue3::kEveryGame};
#else
    static ue3::FieldRef headMesh{"SFXGame.BioPawn", "HeadMesh", ue3::kEveryGame};
#endif
    static ue3::FieldRef actorHidden{"Engine.Actor", "bHidden", ue3::kEveryGame};
    static ue3::FieldRef hiddenGame{"Engine.PrimitiveComponent", "HiddenGame", ue3::kEveryGame};
    auto const at = player::Location(actor);
    auto const rotation = player::Rotation(actor);
    auto* const head = headMesh.Read<ue3::Object*>(actor).value_or(nullptr);
    auto* const body = player::Mesh(actor);
#if defined(MEVR_GAME_LE3)
    bool const stunt = ue3::IsA(actor, stuntClass);
    auto* const portraitHead = stunt ? stuntHead.Read<ue3::Object*>(actor).value_or(nullptr) : head;
    auto* const portraitBody = stunt ? stuntBody.Read<ue3::Object*>(actor).value_or(nullptr) : body;
#else
    auto* const portraitHead = head;
    auto* const portraitBody = body;
#endif
    std::string diagnostics = std::format(" actorHidden={}", actorHidden.ReadBool(actor).value_or(false));
    for (auto* const mesh : {portraitHead, portraitBody}) {
        if (mesh == nullptr || !reflection.IsAlive(mesh)) continue;
        auto const rig = engine::skeleton::ReadRefSkeleton(mesh);
        if (!rig) continue;
        diagnostics += std::format(" mesh={} hidden={} parent={}", reflection.FullName(mesh),
            hiddenGame.ReadBool(mesh).value_or(false), ue3::runtime::FullName(engine::skeleton::PoseParent(mesh)));
        std::optional<engine::UnrealVector> left, right;
        for (std::size_t i = 0; i < rig->names.size(); ++i) {
            auto const tokens = ik::NameTokens(rig->names[i]);
            if (rig->names[i] == "Head") {
                auto const point = engine::skeleton::BoneLocation(mesh, static_cast<int>(i), engine::skeleton::Space::World);
                if (point) diagnostics += std::format(" head=({:.5f} {:.5f} {:.5f})", point->x, point->y, point->z);
            }
            if (tokens.size() != 2 || tokens[0] != "eye") continue;
            if (tokens[1] == "left" || tokens[1] == "l")
                left = engine::skeleton::NativeBoneLocation(mesh, rig->keys[i], engine::skeleton::Space::World);
            if (tokens[1] == "right" || tokens[1] == "r")
                right = engine::skeleton::NativeBoneLocation(mesh, rig->keys[i], engine::skeleton::Space::World);
        }
        if (left && right) diagnostics += std::format(" eyePair=({:.5f} {:.5f} {:.5f})/({:.5f} {:.5f} {:.5f})",
            left->x, left->y, left->z, right->x, right->y, right->z);
        if (at && rotation && left && right && std::hypot(left->x - right->x, left->y - right->y) > 1.0) {
            return std::format("camera eyes: {} actor=({:.5f} {:.5f} {:.5f}) yaw={} left=({:.5f} {:.5f} {:.5f}) "
                "right=({:.5f} {:.5f} {:.5f})", reflection.FullName(actor), at->x, at->y, at->z, rotation->yaw,
                left->x, left->y, left->z, right->x, right->y, right->z);
        }
    }
    return "camera eyes: no valid eye pair." + diagnostics;
}

void TraceClose(char const* why) {
    if (gTrace.file == nullptr) {
        return;
    }
    std::fclose(gTrace.file);
    log::Info("camera: trace {} ({} rows): {}", why, gTrace.rows, gTrace.path);
    gTrace = Trace{};
}

void TraceTick() {
    if (gTrace.file == nullptr) {
        return;
    }
    LARGE_INTEGER now{};
    QueryPerformanceCounter(&now);
    double const t = static_cast<double>(now.QuadPart - gTrace.start.QuadPart) / static_cast<double>(gTrace.frequency.QuadPart);
    if (t >= gTrace.seconds) {
        TraceClose("done");
        return;
    }
    ue3::Object* const controller = player::Controller();
    ue3::Object* const pawn = controller != nullptr ? player::BioPawn(controller) : nullptr;
    ue3::Object* const mesh = pawn != nullptr ? player::Mesh(pawn) : nullptr;
    ue3::Object* const camera = controller != nullptr ? player::Camera(controller) : nullptr;
    if (pawn == nullptr || mesh == nullptr || camera == nullptr) {
        return;
    }
    if (mesh != gTrace.mesh) {
        gTrace.mesh = mesh;
        auto const skeleton = engine::skeleton::ReadRefSkeleton(mesh);
        for (int b = 0; b < kTraceBoneCount; ++b) {
            gTrace.bones[b] = -1;
            for (std::size_t i = 0; skeleton && i < skeleton->names.size(); ++i) {
                if (skeleton->names[i] == kTraceBones[b]) {
                    gTrace.bones[b] = static_cast<int>(i);
                }
            }
        }
    }
    auto const at = player::Location(pawn).value_or(ue3::Vector{});
    auto const rot = player::Rotation(pawn).value_or(ue3::Rotator{});
    auto const vel = gActorVelocity.Read<ue3::Vector>(pawn).value_or(ue3::Vector{});
    auto const pov = player::CameraPov(camera);
    if (!pov || pov->location == nullptr || pov->rotation == nullptr) {
        return;
    }
    std::string row = std::format("{:.4f},{},{:.2f},{:.2f},{:.2f},{},{:.2f},{:.2f},{:.2f},{:.3f},{:.3f},{:.3f},{},{},{}", t,
        head_tracking::OnFoot() ? 1 : 0, at.x, at.y, at.z, rot.yaw, vel.x, vel.y, vel.z, pov->location->x, pov->location->y,
        pov->location->z, pov->rotation->pitch, pov->rotation->yaw, pov->rotation->roll);
#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
    {
        int modeCollision = -1, toCollision = -1;
        if (ue3::IsA(camera, gTraceCameraBase)) {
            ue3::Object* const mode = gTraceCurrentMode.Read<ue3::Object*>(camera).value_or(nullptr);
            modeCollision = ModeCollision(mode);
            if (mode != nullptr && ue3::runtime::IsAlive(mode) && ue3::IsA(mode, gTraceInterpolate)) {
                toCollision = ModeCollision(gTraceInterpolateTo.Read<ue3::Object*>(mode).value_or(nullptr));
            }
        }
        row += std::format(",{},{}", modeCollision, toCollision);
    }
#endif
    for (int b = 0; b < kTraceBoneCount; ++b) {
        auto const c = gTrace.bones[b] >= 0
            ? engine::skeleton::BoneLocation(mesh, gTrace.bones[b], engine::skeleton::Space::Component) : std::nullopt;
        row += c ? std::format(",{:.3f},{:.3f},{:.3f}", c->x, c->y, c->z) : std::string(",,,");
    }
    // The pelvis and the ankles in the world too (the feet's slide while planted, research/79: the mesh's turn against the pawn
    // isn't in the trace, so its component space can't be carried into the world afterwards).
    for (int b : kTraceWorldBones) {
        auto const w = gTrace.bones[b] >= 0
            ? engine::skeleton::BoneLocation(mesh, gTrace.bones[b], engine::skeleton::Space::World) : std::nullopt;
        row += w ? std::format(",{:.3f},{:.3f},{:.3f}", w->x, w->y, w->z) : std::string(",,,");
    }
    row += '\n';
    std::fputs(row.c_str(), gTrace.file);
    ++gTrace.rows;
}

#endif

#if defined(MEVR_GAME_LE1) || defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)

// Our reflection layer (research/34): the fields research/18 read from the code (CalculateOffsetHook
// 0xCAEF50, GetCameraLocation 0xCB2240): PlayerController.PlayerCamera +0x6B0,
// SFXCameraNativeBase.CurrentCameraMode +0x568, SFXCameraMode m_pov +0x98, Offset +0xB4, HookOffset +0xC0,
// LastHookPos +0xCC, HookName +0xE4, SFXCameraMode_Interpolate.To +0x168; engine/ReflectCheck compares each.
ue3::ClassRef gCameraNativeBase{"SFXGame.SFXCameraNativeBase", ue3::kEveryGame};
ue3::ClassRef gCameraModeInterpolate{"SFXGame.SFXCameraMode_Interpolate", ue3::kEveryGame};
ue3::FieldRef gCurrentCameraMode{"SFXGame.SFXCameraNativeBase", "CurrentCameraMode", ue3::kEveryGame};
ue3::FieldRef gInterpolateTo{"SFXGame.SFXCameraMode_Interpolate", "To", ue3::kEveryGame};
ue3::FieldRef gModePov{"SFXGame.SFXCameraMode", "m_pov", ue3::kEveryGame};
ue3::FieldRef gModePovLocation{gModePov, "Location"};
ue3::FieldRef gModePovRotation{gModePov, "Rotation"};
ue3::FieldRef gModeOffset{"SFXGame.SFXCameraMode", "Offset", ue3::kEveryGame};
ue3::FieldRef gModeHookOffset{"SFXGame.SFXCameraMode", "HookOffset", ue3::kEveryGame};
ue3::FieldRef gModeLastHookPos{"SFXGame.SFXCameraMode", "LastHookPos"};
ue3::FieldRef gModeHookName{"SFXGame.SFXCameraMode", "HookName", ue3::kEveryGame};
ue3::FieldRef gModeFirstPerson{"SFXGame.SFXCameraMode", "bFirstPerson"};

constexpr ULONGLONG kMinIntervalMs = 250;
constexpr double kRotatorToRadians = std::numbers::pi / 32768.0;

ik::CameraModeKey gLogged;
bool gHaveLogged = false;
std::string gLoggedMode;
ULONGLONG gLastLogMs = 0;

ik::Vec3 V(ue3::Vector const& v) {
    return {v.x, v.y, v.z};
}

ik::Vec3 Read(ue3::FieldRef& field, void const* base) {
    return V(field.Read<ue3::Vector>(base).value_or(ue3::Vector{}));
}

std::string Text(ik::Vec3 const& v) {
    return std::format("({:.1f}, {:.1f}, {:.1f})", v.x, v.y, v.z);
}

std::string ModeName(ue3::Object* mode) {
    return mode != nullptr ? std::format("{} '{}'", ue3::runtime::FullName(ue3::runtime::Get().ClassOf(mode)), ue3::runtime::FullName(mode))
                           : std::string("none");
}

// The hook bone against the game camera and the formula's camera against the real one.
std::string HookPlacement(ue3::Object* mode, ue3::Object* camera, std::uint64_t hookName) {
    ue3::Object* const pawn = player::BioPawn(player::Controller());
    ue3::Object* const mesh = player::Mesh(pawn);
    if (pawn == nullptr || mesh == nullptr || player::SkeletalMesh(mesh) == nullptr) {
        return "no player body";
    }
    int const bone = engine::skeleton::FindBone(mesh, hookName);
    if (bone < 0) {
        return std::format("the hook isn't a bone of {} (None: the feet; CoverSlot: the cover slot)",
            ue3::runtime::FullName(player::SkeletalMesh(mesh)));
    }
    auto const at = engine::skeleton::BoneLocation(mesh, bone, engine::skeleton::Space::World);
    if (!at) {
        return std::format("hook bone {} not posed", bone);
    }
    auto const pov = player::CameraPov(camera);
    void* const own = gModePov.Address(mode);
    ue3::Rotator const* const ownRotation = gModePovRotation.In<ue3::Rotator>(own);
    if (!pov || ownRotation == nullptr) {
        return "the camera's views unreadable";
    }
    ik::Vec3 const hook{at->x, at->y, at->z};
    ik::Vec3 const game = V(*pov->location);
    double const gameYaw = pov->rotation->yaw * kRotatorToRadians;
    ik::Vec3 const fromView = ik::InViewAxes(hook - game, gameYaw);
    // GetCameraLocation's formula, with the mode's own view rotation (what it used).
    ik::Vec3 const predicted = ik::CameraFromHook(hook, Read(gModeHookOffset, mode), Read(gModeOffset, mode),
        ownRotation->pitch * kRotatorToRadians, ownRotation->yaw * kRotatorToRadians);
    ik::Vec3 const modeAt = Read(gModePovLocation, own);
    // ME2's SFXCameraMode has no LastHookPos (research/le2-vrik.md "The camera's hook").
    std::optional<ue3::Vector> const lastHookRead = gModeLastHookPos.Read<ue3::Vector>(mode);
    ik::Vec3 const lastHook = V(lastHookRead.value_or(ue3::Vector{}));
    return std::format("hook bone {}({}) at {} world, {:.1f} forward, {:.1f} right, {:.1f} up of the game camera {} (yaw {}); "
                       "the formula from it puts the camera at {}: {:.1f} units from the mode's m_pov {}, {:.1f} from the "
                       "game camera{}",
        ue3::runtime::NameText(hookName), bone, Text(hook), fromView.x, fromView.y, fromView.z, Text(game), pov->rotation->yaw,
        Text(predicted), ik::Length(predicted - modeAt), Text(modeAt), ik::Length(predicted - game),
        lastHookRead ? std::format("; LastHookPos {} is {:.1f} from the bone", Text(lastHook), ik::Length(lastHook - hook))
                     : std::string());
}

void TickLe1() {
    if (!head_tracking::OnFoot()) {
        return;  // conversations and cutscenes cut between their own cameras
    }
    ue3::Object* const camera = player::Camera(player::Controller());
    if (camera == nullptr || !ue3::IsA(camera, gCameraNativeBase)) {
        return;
    }
    ue3::Object* const mode = gCurrentCameraMode.Read<ue3::Object*>(camera).value_or(nullptr);
    if (mode == nullptr || !ue3::runtime::IsAlive(mode)) {
        return;
    }
    // The mode whose hook is logged: an interpolation's target (it blends from one mode to it).
    ue3::Object* placing = mode;
    std::string to;
    if (ue3::IsA(mode, gCameraModeInterpolate)) {
        ue3::Object* const target = gInterpolateTo.Read<ue3::Object*>(mode).value_or(nullptr);
        if (target != nullptr && ue3::runtime::IsAlive(target)) {
            to = std::format(", interpolating to {} (its hook below)", ModeName(target));
            placing = target;
        }
    }
    std::optional<ue3::Name> const hookName = gModeHookName.Read<ue3::Name>(placing);
    if (!hookName) {
        return;
    }
    ik::CameraModeKey const key{reinterpret_cast<std::uintptr_t>(mode), hookName->Key(), Read(gModeHookOffset, placing),
        Read(gModeOffset, placing)};
    if (gHaveLogged && !ik::CameraModeChanged(gLogged, key)) {
        return;
    }
    ULONGLONG const now = GetTickCount64();
    if (gHaveLogged && now - gLastLogMs < kMinIntervalMs) {
        return;  // seen again next tick
    }
    std::string const name = ModeName(mode);
    bool const sameMode = gHaveLogged && gLogged.mode == key.mode;
    log::Info("camera: mode {}{}{}: HookName {}, HookOffset {}, Offset {}{}; {}", name, to,
        sameMode ? " (its hook or offset changed)" : gHaveLogged ? std::format(" (was {})", gLoggedMode) : std::string(),
        ue3::runtime::NameText(*hookName), Text(key.hookOffset), Text(key.offset),
        gModeFirstPerson.ReadBool(placing).value_or(false) ? ", bFirstPerson" : "", HookPlacement(placing, camera, key.hookName));
    gLogged = key;
    gLoggedMode = name;
    gHaveLogged = true;
    gLastLogMs = now;
}

#endif

} // namespace

void Tick() {
#if defined(MEVR_GAME_LE1) || defined(MEVR_GAME_LE2)
    TraceTick();
    TickLe1();
#elif defined(MEVR_GAME_LE3)
    TraceTick();
    TickLe1();  // the mode's hook and offsets on ME3 too (lane AU5: the eye on a draw)
#endif
}

std::string Command(std::string const& args) {
#if defined(MEVR_GAME_LE1) || defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
    std::istringstream words(args);
    std::string sub;
    double seconds = 10.0;
    std::string label;
    words >> sub;
    if (sub == "eyes") return PortraitEyes(words);
    words >> seconds >> label;
    label.erase(std::remove_if(label.begin(), label.end(), [](char c) { return !std::isalnum(static_cast<unsigned char>(c)) && c != '-'; }),
        label.end());
    if (sub != "trace") {
        return "usage: mevr camera trace <seconds> [label]";
    }
    seconds = std::clamp(seconds, 1.0, 120.0);
    TraceClose("replaced");
    wchar_t buffer[MAX_PATH] = {};
    if (GetEnvironmentVariableW(L"LOCALAPPDATA", buffer, MAX_PATH) == 0) {
        return "camera: no LOCALAPPDATA";
    }
    std::filesystem::path const folder = std::filesystem::path(buffer) / L"MEVR";
    std::error_code ec;
    std::filesystem::create_directories(folder, ec);
    SYSTEMTIME st{};
    GetLocalTime(&st);
    std::filesystem::path const file = folder / std::format(L"camera-trace-{:04}-{:02}-{:02}_{:02}-{:02}-{:02}{}{}.csv", st.wYear,
        st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond, label.empty() ? L"" : L"-", std::wstring(label.begin(), label.end()));
    std::FILE* f = nullptr;
    if (_wfopen_s(&f, file.c_str(), L"w") != 0 || f == nullptr) {
        return "camera: can't write the trace file";
    }
    std::string header = "t,onFoot,pawnX,pawnY,pawnZ,pawnYaw,velX,velY,velZ,camX,camY,camZ,camPitch,camYaw,camRoll";
#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
    header += ",modeCollision,toCollision";
#endif
    for (char const* name : kTraceBones) {
        header += std::format(",{0}X,{0}Y,{0}Z", name);
    }
    for (int b : kTraceWorldBones) {
        header += std::format(",w{0}X,w{0}Y,w{0}Z", kTraceBones[b]);
    }
    header += '\n';
    std::fputs(header.c_str(), f);
    gTrace.file = f;
    gTrace.path = ini::Utf8(file);
    gTrace.seconds = seconds;
    QueryPerformanceFrequency(&gTrace.frequency);
    QueryPerformanceCounter(&gTrace.start);
    log::Info("camera: trace for {:.0f} s: {}", seconds, gTrace.path);
    return std::format("camera: tracing {:.0f} s to {}", seconds, gTrace.path);
#else
    (void)args;
    return "camera: LE1 only";
#endif
}

void Shutdown() {
#if defined(MEVR_GAME_LE1) || defined(MEVR_GAME_LE2)
    TraceClose("stopped (unload)");
    gLogged = {};
    gHaveLogged = false;
    gLoggedMode.clear();
    gLastLogMs = 0;
#elif defined(MEVR_GAME_LE3)
    TraceClose("stopped (unload)");
#endif
}

} // namespace mevr::game::camera_probe
