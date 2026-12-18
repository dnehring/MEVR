// SPDX-License-Identifier: MIT
// Unified planar reflection manager (game/PlanarReflections.hpp, research/128).
#include "game/PlanarReflections.hpp"

#include "core/Log.hpp"
#include "core/WriteJournal.hpp"
#include "core/vr/SettingsFile.hpp"
#include "engine/Engine.hpp"
#include "engine/SettingsFile.hpp"
#include "game/Player.hpp"
#include "ue3/Handles.hpp"
#include "ue3/Params.hpp"
#include "ue3/Runtime.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <format>
#include <optional>
#include <vector>

namespace mevr::game::planar_reflections {
namespace {

constexpr int kSliceObjects = 20000;
constexpr float kRescanSeconds = 3.0f;
constexpr float kCheckSeconds = 0.25f;
constexpr float kSettingsSeconds = 2.0f;
constexpr float kReleaseShare = 0.8f;
constexpr float kHighFrameRate = 1000.0f;
#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
constexpr float kDefaultHoldM = 100.0f;
#else
constexpr float kDefaultHoldM = 0.0f;
#endif
constexpr std::uint64_t kTemplateFlags = 0x200 | 0x400;  // ClassDefaultObject | ArchetypeObject
#if defined(MEVR_GAME_LE1)
constexpr int kDefaultReflections = 0;
#else
constexpr int kDefaultReflections = 1;
#endif
constexpr float kBlankViewDistance = 1.0f;

ue3::ClassRef gReflectClass{"Engine.SceneCaptureReflectComponent", ue3::kEveryGame};
ue3::FieldRef gEnabled{"Engine.SceneCaptureComponent", "bEnabled", ue3::kEveryGame};
ue3::FieldRef gClearColor{"Engine.SceneCaptureComponent", "ClearColor", ue3::kEveryGame};
ue3::FieldRef gViewDistance{"Engine.SceneCaptureComponent", "MaxViewDistanceOverride", ue3::kEveryGame};
ue3::FieldRef gFrameRate{"Engine.SceneCaptureComponent", "FrameRate", ue3::kEveryGame};
ue3::FieldRef gMaxUpdateDist{"Engine.SceneCaptureComponent", "MaxUpdateDist", ue3::kEveryGame};
ue3::FieldRef gSkipUsers{"Engine.SceneCaptureComponent", "bSkipUpdateIfTextureUsersOccluded", ue3::kEveryGame};
ue3::FieldRef gSkipOwner{"Engine.SceneCaptureComponent", "bSkipUpdateIfOwnerOccluded", ue3::kEveryGame};
ue3::FieldRef gTextureTarget{"Engine.SceneCaptureReflectComponent", "TextureTarget", ue3::kEveryGame};
ue3::FieldRef gTextureResource{"Engine.Texture", "Resource", ue3::kEveryGame};
ue3::FieldRef gTargetSizeX{"Engine.TextureRenderTarget2D", "SizeX", ue3::kEveryGame};
ue3::FieldRef gTargetSizeY{"Engine.TextureRenderTarget2D", "SizeY", ue3::kEveryGame};
ue3::FieldRef gTargetClear{"Engine.TextureRenderTarget2D", "ClearColor", ue3::kEveryGame};
ue3::FieldRef gOwner{"Engine.ActorComponent", "Owner", ue3::kEveryGame};
ue3::FunctionRef gSetEnabled{"Engine.SceneCaptureComponent.SetEnabled", ue3::kEveryGame};
ue3::FunctionRef gSetFrameRate{"Engine.SceneCaptureComponent.SetFrameRate", ue3::kEveryGame};

enum class Blank { None, Black };

struct Look {
    std::uint32_t clearColor = 0;
    float viewDistance = 0.0f;
    float maxUpdateDist = 0.0f;
    bool skipUsers = false;
    bool skipOwner = false;
    std::array<float, 4> targetClear{};
    bool haveTarget = false;
};

struct Entry {
    ue3::Kept capture;
    bool held = false;
    float distanceM = -1.0f;
    Blank blank = Blank::None;
    Look game;
    bool wasEnabled = false;
    bool raisedRate = false;
    float originalRate = 0.0f;
};

std::vector<Entry> gEntries;
std::vector<Entry> gPass;
int gCursor = -1;
float gSinceScan = kRescanSeconds;
float gSinceCheck = 0.0f;
float gSinceSettings = kSettingsSeconds;
float gHoldM = kDefaultHoldM;
bool gReflections = kDefaultReflections != 0;
bool gSettingsRead = false;
unsigned gBlanked = 0;
void const* gWorld = nullptr;
unsigned gHolds = 0;
unsigned gReleases = 0;
unsigned gRateRaised = 0;
unsigned gRateFailed = 0;
bool gRateDisabled = false;
bool gHostOwnsVr = true;
BlankedPublisher gPublishBlanked = nullptr;
std::vector<vr::scene_capture::BlankedTarget> gPublishedBlanked;

ue3::Object* Target(ue3::Object* capture) {
    ue3::Object* const target = gTextureTarget.Read<ue3::Object*>(capture).value_or(nullptr);
    return target != nullptr && ue3::runtime::IsAlive(target) ? target : nullptr;
}

bool SameBlanked(vr::scene_capture::BlankedTarget const& a, vr::scene_capture::BlankedTarget const& b) {
    return a.target == b.target && a.resource == b.resource && a.width == b.width && a.height == b.height && a.alpha == b.alpha;
}

void PublishBlanked() {
    if (gPublishBlanked == nullptr) return;
    std::vector<vr::scene_capture::BlankedTarget> next;
    if (!gReflections) {
        for (Entry const& e : gEntries) {
            if (e.blank != Blank::Black) continue;
            ue3::Object* const c = e.capture.Live();
            ue3::Object* const t = c != nullptr ? Target(c) : nullptr;
            if (t == nullptr) continue;
            std::int32_t const w = gTargetSizeX.Read<std::int32_t>(t).value_or(0);
            std::int32_t const h = gTargetSizeY.Read<std::int32_t>(t).value_or(0);
            if (w <= 0 || h <= 0) continue;
            vr::scene_capture::BlankedTarget item;
            item.target = reinterpret_cast<std::uint64_t>(t);
            item.resource = gTextureResource.Read<std::uint64_t>(t).value_or(0);
            item.width = static_cast<std::uint32_t>(w);
            item.height = static_cast<std::uint32_t>(h);
            item.alpha = e.game.haveTarget ? e.game.targetClear[3] : 1.0f;
            next.push_back(item);
        }
    }
    if (next.size() == gPublishedBlanked.size() &&
        std::equal(next.begin(), next.end(), gPublishedBlanked.begin(), SameBlanked)) {
        return;
    }
    gPublishedBlanked = std::move(next);
    gPublishBlanked(gPublishedBlanked.data(), static_cast<std::uint32_t>(gPublishedBlanked.size()));
}

void ReadSettings() {
    std::wstring const path = engine::SettingsFile().wstring();
    if (path.empty()) return;
    float const before = gHoldM;
    gHoldM = static_cast<float>(static_cast<int>(
        vr::settings_file::Int(L"Performance", L"captureHoldM", static_cast<int>(kDefaultHoldM), path.c_str())));
    if (gHoldM < 0.0f) gHoldM = 0.0f;
    if (!gSettingsRead || before != gHoldM) {
        log::Info("capture hold: {} ([Performance] captureHoldM = {:.0f}; research/128)",
            gHoldM > 0.0f ? std::format("planar reflection captures farther than {:.0f} m from the player are off until within {:.0f} m",
                                gHoldM, gHoldM * kReleaseShare)
                          : std::string("off: the game's reflection captures render wherever the player is"),
            gHoldM);
    }
    bool const reflectionsBefore = gReflections;
    gReflections = vr::settings_file::Int(L"Performance", L"planarReflections", kDefaultReflections, path.c_str()) != 0;
    if (!gSettingsRead || reflectionsBefore != gReflections) {
        log::Info("capture hold: planar reflections {} ([Performance] planarReflections = {})",
            gReflections ? "the game's own" : "off: every reflection capture renders only black (its floor adds nothing)",
            gReflections ? 1 : 0);
    }
    gSettingsRead = true;
}

bool SetEnabled(ue3::Object* capture, bool on) {
    ue3::Function* const fn = gSetEnabled.Get();
    if (fn == nullptr) return false;
    ue3::Params p(ue3::runtime::Get(), fn);
    return p.SetBool("bEnable", on) && ue3::runtime::Call(capture, fn, p);
}

bool SetFrameRate(ue3::Object* capture, float rate) {
    ue3::Function* const fn = gSetFrameRate.Get();
    if (fn == nullptr) return false;
    ue3::Params p(ue3::runtime::Get(), fn);
    return p.Set("NewFrameRate", rate) && ue3::runtime::Call(capture, fn, p);
}

bool Reattach(ue3::Object* capture) {
    return SetFrameRate(capture, gFrameRate.Read<float>(capture).value_or(30.0f));
}

std::optional<Look> ReadLook(ue3::Object* capture) {
    std::uint32_t const* const color = gClearColor.In<std::uint32_t>(capture);
    float const* const distance = gViewDistance.In<float>(capture);
    float const* const maxUpdate = gMaxUpdateDist.In<float>(capture);
    std::optional<bool> const skipUsers = gSkipUsers.ReadBool(capture);
    std::optional<bool> const skipOwner = gSkipOwner.ReadBool(capture);
    if (color == nullptr || distance == nullptr || maxUpdate == nullptr || !skipUsers || !skipOwner) return std::nullopt;
    Look look{*color, *distance, *maxUpdate, *skipUsers, *skipOwner};
    if (ue3::Object* const target = Target(capture)) {
        if (auto const* const clear = gTargetClear.In<std::array<float, 4>>(target)) {
            look.targetClear = *clear;
            look.haveTarget = true;
        }
    }
    return look;
}

bool WriteLook(ue3::Object* capture, Look const& look) {
    auto* const color = gClearColor.In<std::uint32_t>(capture);
    auto* const distance = gViewDistance.In<float>(capture);
    auto* const maxUpdate = gMaxUpdateDist.In<float>(capture);
    if (color == nullptr || distance == nullptr || maxUpdate == nullptr) return false;
    *color = look.clearColor;
    write_journal::Wrote("PlanarReflections.clearColor", color, sizeof(*color));
    *distance = look.viewDistance;
    write_journal::Wrote("PlanarReflections.viewDistance", distance, sizeof(*distance));
    *maxUpdate = look.maxUpdateDist;
    write_journal::Wrote("PlanarReflections.maxUpdateDist", maxUpdate, sizeof(*maxUpdate));
    gSkipUsers.WriteBool(capture, look.skipUsers);
    gSkipOwner.WriteBool(capture, look.skipOwner);
    write_journal::Wrote("PlanarReflections.skips", capture, 0);
    if (look.haveTarget) {
        if (ue3::Object* const target = Target(capture)) {
            if (auto* const clear = gTargetClear.In<std::array<float, 4>>(target)) {
                *clear = look.targetClear;
                write_journal::Wrote("PlanarReflections.targetClear", clear, sizeof(*clear));
            }
        }
    }
    return true;
}

Look BlackLook(Look look) {
    look.clearColor &= 0xFF000000u;
    look.viewDistance = kBlankViewDistance;
    look.maxUpdateDist = 0.0f;
    look.targetClear = {0.0f, 0.0f, 0.0f, look.targetClear[3]};
    return look;
}

void BlankStep(Entry& e, ue3::Object* c) {
    if (e.blank != Blank::None) return;
    std::optional<Look> const game = ReadLook(c);
    if (!game) return;
    e.game = *game;
    e.wasEnabled = e.held || gEnabled.ReadBool(c).value_or(false);
    e.held = false;
    if (!WriteLook(c, BlackLook(e.game))) return;
    bool const attached = gEnabled.ReadBool(c).value_or(false) ? Reattach(c) : SetEnabled(c, true);
    if (!attached) {
        WriteLook(c, e.game);
        return;
    }
    e.blank = Blank::Black;
    ++gBlanked;
    log::Info("capture hold: {} renders black (planarReflections = 0)", ue3::runtime::Get().FullName(c));
}

void Unblank(Entry& e, ue3::Object* c) {
    if (e.blank == Blank::None) return;
    WriteLook(c, e.game);
    if (e.wasEnabled) {
        Reattach(c);
    } else {
        SetEnabled(c, false);
    }
    e.blank = Blank::None;
    log::Info("capture hold: {} has its reflection again", ue3::runtime::Get().FullName(c));
}

void RaiseFrameRates() {
    if (gRateDisabled || gSetFrameRate.Get() == nullptr) return;
    unsigned passRaised = 0, passFailed = 0;
    for (Entry& e : gEntries) {
        ue3::Object* const c = e.capture.Live();
        if (c == nullptr) continue;
        float const* const rate = gFrameRate.In<float>(c);
        if (rate == nullptr || *rate >= kHighFrameRate) continue;
        if (!e.raisedRate) {
            e.originalRate = *rate;
        }
        if (SetFrameRate(c, kHighFrameRate) && *rate >= kHighFrameRate) {
            e.raisedRate = true;
            ++passRaised;
        } else {
            ++passFailed;
        }
    }
    gRateRaised += passRaised;
    gRateFailed += passFailed;
    if (passFailed > 0 && passRaised == 0) {
        gRateDisabled = true;
        log::Warn("reflections: SetFrameRate had no effect on {} components; fix disabled", passFailed);
    }
}

int Slice(int begin, bool& done) {
    ue3::Reflection& r = ue3::runtime::Get();
    ue3::Class* const cls = gReflectClass.Get();
    int const count = r.ObjectCount();
    int const end = (std::min)(begin + kSliceObjects, count);
    done = end >= count;
    for (int i = begin; i < end && cls != nullptr; ++i) {
        ue3::Object* const o = r.ObjectAt(i);
        if (o == nullptr || r.ClassOf(o) != cls || (r.FlagsOf(o) & (kTemplateFlags | r.layout().pendingKillFlag)) != 0) {
            continue;
        }
        if (r.PathName(o).find("Default__") != std::string::npos) continue;
        gPass.push_back(Entry{ue3::Kept(o)});
    }
    return end;
}

void FinishPass() {
    for (Entry& found : gPass) {
        for (Entry const& old : gEntries) {
            if (old.capture.Raw() == found.capture.Raw() && old.capture.Live() != nullptr) {
                found = old;
                break;
            }
        }
    }
    gEntries.swap(gPass);
    gPass.clear();
    if (!gHostOwnsVr) {
        RaiseFrameRates();
    }
}

std::optional<float> ViewerDistanceM(ue3::Object* capture) {
    ue3::Object* const owner = gOwner.Read<ue3::Object*>(capture).value_or(nullptr);
    if (owner == nullptr || !ue3::runtime::IsAlive(owner)) return std::nullopt;
    std::optional<ue3::Vector> const at = player::Location(owner);
    if (!at) return std::nullopt;
    ue3::Object* const controller = player::Controller();
    std::optional<float> best;
    auto consider = [&](ue3::Vector const& v) {
        float const dx = at->x - v.x, dy = at->y - v.y, dz = at->z - v.z;
        float const m = std::sqrt(dx * dx + dy * dy + dz * dz) / 100.0f;
        best = best ? (std::min)(*best, m) : m;
    };
    if (controller != nullptr) {
        if (ue3::Object* const camera = player::Camera(controller)) {
            if (auto const pov = player::CameraPov(camera); pov && pov->location != nullptr) consider(*pov->location);
        }
        if (ue3::Object* const pawn = player::Pawn(controller)) {
            if (auto const p = player::Location(pawn)) consider(*p);
        }
    }
    return best;
}

void Check() {
    ue3::Reflection& r = ue3::runtime::Get();
    for (Entry& e : gEntries) {
        ue3::Object* const c = e.capture.Live();
        if (c == nullptr || e.blank != Blank::None) continue;
        std::optional<float> const d = ViewerDistanceM(c);
        if (!d) continue;
        e.distanceM = *d;
        if (!e.held && gHoldM > 0.0f && *d > gHoldM && gEnabled.ReadBool(c).value_or(false)) {
            if (SetEnabled(c, false)) {
                e.held = true;
                ++gHolds;
                log::Info("capture hold: {} off ({:.0f} m from the player, past {:.0f} m)", r.FullName(c), *d, gHoldM);
            }
        } else if (e.held && (gHoldM <= 0.0f || *d < gHoldM * kReleaseShare)) {
            if (SetEnabled(c, true)) {
                e.held = false;
                ++gReleases;
                log::Info("capture hold: {} on again ({:.0f} m from the player)", r.FullName(c), *d);
            }
        }
    }
}

void BlankAll() {
    for (Entry& e : gEntries) {
        ue3::Object* const c = e.capture.Live();
        if (c == nullptr) continue;
        if (!gReflections) {
            BlankStep(e, c);
        } else {
            Unblank(e, c);
        }
    }
}

} // namespace

bool TryStartup(bool hostOwnsVr) {
    gHostOwnsVr = hostOwnsVr;
    if (!ue3::runtime::Up()) {
        if (!hostOwnsVr) {
            log::Warn("reflections: off: our reflection layer is off (see the 'reflect:' log lines)");
        }
        return false;
    }
    if (!hostOwnsVr) {
        if (gSetFrameRate.Get() == nullptr) {
            return false;
        }
        log::Info("reflections: will raise planar reflection captures to every frame");
    }
    return true;
}

void Tick(float deltaSeconds, bool hostOwnsVr, BlankedPublisher publishBlanked) {
    gHostOwnsVr = hostOwnsVr;
    gPublishBlanked = publishBlanked;
    if (!ue3::runtime::Up()) return;
    gSinceSettings += deltaSeconds;
    if (gSinceSettings >= kSettingsSeconds) {
        gSinceSettings = 0.0f;
        ReadSettings();
    }
    void const* const world = engine::World();
    if (world != gWorld) {
        gWorld = world;
        gEntries.clear();
        gPass.clear();
        gCursor = -1;
        gSinceScan = kRescanSeconds;
        PublishBlanked();
    }
    if (world == nullptr) return;
    bool const anyHeld = std::any_of(gEntries.begin(), gEntries.end(), [](Entry const& e) { return e.held; });
    bool const anyBlank = std::any_of(gEntries.begin(), gEntries.end(), [](Entry const& e) { return e.blank != Blank::None; });
    bool const needRateRaise = !hostOwnsVr && !gRateDisabled;
    bool const needHoldOrBlank = hostOwnsVr && (gHoldM > 0.0f || !gReflections || anyHeld || anyBlank);
    if (!needRateRaise && !needHoldOrBlank) {
        if (hostOwnsVr) PublishBlanked();
        return;
    }
    if (gCursor < 0) {
        gSinceScan += deltaSeconds;
        if (gSinceScan >= kRescanSeconds) {
            gSinceScan = 0.0f;
            gCursor = 0;
            gPass.clear();
        }
    }
    if (gCursor >= 0) {
        bool done = false;
        gCursor = Slice(gCursor, done);
        if (done) {
            gCursor = -1;
            FinishPass();
        }
    }
    if (hostOwnsVr) {
        if (!gReflections || anyBlank) BlankAll();
        PublishBlanked();
        gSinceCheck += deltaSeconds;
        if (anyHeld || gSinceCheck >= kCheckSeconds) {
            gSinceCheck = 0.0f;
            Check();
        }
    }
}

std::string Status() {
    ue3::Reflection& r = ue3::runtime::Get();
    std::string out = std::format("capture hold: [Performance] captureHoldM = {:.0f}{}, planarReflections = {}; {} reflection captures; "
        "{} holds, {} releases, {} blanked",
        gHoldM, gHoldM > 0.0f ? "" : " (off)", gReflections ? 1 : 0, gEntries.size(), gHolds, gReleases, gBlanked);
    for (Entry const& e : gEntries) {
        ue3::Object* const c = e.capture.Live();
        if (c == nullptr) continue;
        char const* const state = e.blank == Blank::Black ? "black" :
                                  e.held ? "held off" :
                                  e.raisedRate ? "raised rate" : "untouched";
        out += std::format("\n  {}: {}, {:.0f} m, enabled {}", r.FullName(c), state, e.distanceM,
            gEnabled.ReadBool(c).value_or(false) ? 1 : 0);
    }
    return out;
}

void LogStats() {
    if (!gHostOwnsVr && (gRateRaised > 0 || gRateFailed > 0 || !gEntries.empty())) {
        log::Info("    reflections: {} reflection captures in the level; raised {}, failed {}{}",
            gEntries.size(), gRateRaised, gRateFailed, gRateDisabled ? " (fix disabled)" : "");
    }
    gRateRaised = gRateFailed = 0;
}

void ReleaseAll() {
    for (Entry& e : gEntries) {
        ue3::Object* const c = e.capture.Live();
        if (c == nullptr) continue;
        Unblank(e, c);
        if (e.held && SetEnabled(c, true)) {
            e.held = false;
            ++gReleases;
        }
        if (e.raisedRate) {
            (void)SetFrameRate(c, e.originalRate);
            e.raisedRate = false;
        }
    }
    PublishBlanked();
}

void Shutdown(bool exiting) {
    if (!exiting && ue3::runtime::Up()) {
        ReleaseAll();
    }
    if (!exiting && gPublishBlanked != nullptr && !gPublishedBlanked.empty()) {
        gPublishBlanked(nullptr, 0);
    }
    gPublishedBlanked.clear();
    gPublishBlanked = nullptr;
    gEntries.clear();
    gPass.clear();
    gCursor = -1;
    gSinceScan = kRescanSeconds;
    gSinceCheck = 0.0f;
    gSinceSettings = kSettingsSeconds;
    gHoldM = kDefaultHoldM;
    gReflections = kDefaultReflections != 0;
    gSettingsRead = false;
    gWorld = nullptr;
    gHolds = gReleases = gBlanked = 0;
    gRateRaised = gRateFailed = 0;
    gRateDisabled = false;
}

} // namespace mevr::game::planar_reflections
