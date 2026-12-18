// SPDX-License-Identifier: MIT
#include "game/Traversal.hpp"
#include "game/Le2Traversal.hpp"
#include "game/Le3Traversal.hpp"
#include "game/TraversalClimb.hpp"

#include "core/Ini.hpp"
#include "core/Log.hpp"
#include "core/WriteJournal.hpp"
#include "core/vr/HostView.hpp"
#include "core/vr/TestRequest.hpp"
#include "engine/CallFunction.hpp"
#include "engine/Engine.hpp"
#include "engine/ProcessEvent.hpp"
#include "engine/SettingsFile.hpp"
#include "engine/XrToUnreal.hpp"
#include "game/ArmIk.hpp"
#include "game/ConsoleRequest.hpp"
#include "game/Player.hpp"
#include "game/ViewAnchor.hpp"
#include "ue3/Handles.hpp"
#include "ue3/Params.hpp"
#include "ue3/Runtime.hpp"

#include <Windows.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <format>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

namespace mevr::game::traversal {
namespace {

namespace tv = vr::traversal;

tv::Settings gSettings;
std::optional<tv::View> gViewOverride;
std::optional<tv::Mask> gMaskOverride;
std::optional<bool> gCueOverride;
std::optional<bool> gTraceOverride;
std::optional<bool> gCommitOverride;
std::uint64_t gSettingsMs = 0;
std::string gSettingsText;
Link gLink;
bool gVignetteOwned = false;
bool gCuePublished = false;
bool gBackendStarted = false;
std::uint64_t gNextStartupRetryMs = 0;
void const* gLastRetryWorld = nullptr;
int gStartupRetriesThisWorld = 0;
constexpr int kMaxStartupRetriesPerWorld = 5;

void RefreshSettings() {
    std::uint64_t const now = GetTickCount64();
    if (gSettingsMs != 0 && now - gSettingsMs < 2000) {
        return;
    }
    gSettingsMs = now;
    ini::Loaded const loaded = vr::settings_file::Load(engine::SettingsFile());
    tv::Settings s;
    auto const number = [&](char const* key) { return ini::GetNumber(loaded.file, "Traversal", key); };
    if (auto const v = number("enabled")) s.enabled = *v != 0.0;
    if (auto const v = number("cue")) s.cue = *v != 0.0;
    if (auto const v = ini::Get(loaded.file, "Traversal", "view")) s.view = tv::ParseView(*v).value_or(s.view);
    if (auto const v = ini::Get(loaded.file, "Traversal", "mask")) s.mask = tv::ParseMask(*v).value_or(s.mask);
    if (auto const v = number("vignetteStrength")) s.vignetteStrength = static_cast<float>(std::clamp(*v, 0.0, 1.0));
    if (auto const v = number("blinkInS")) s.blinkInS = static_cast<float>(std::clamp(*v, 0.0, 1.0));
    if (auto const v = number("blinkHoldS")) s.blinkHoldS = static_cast<float>(std::clamp(*v, 0.0, 3.0));
    if (auto const v = number("blinkOutS")) s.blinkOutS = static_cast<float>(std::clamp(*v, 0.0, 1.0));
    if (auto const v = number("settleS")) s.settleS = static_cast<float>(std::clamp(*v, 0.0, 2.0));
    if (auto const v = number("levelTauS")) s.levelTauS = static_cast<float>(std::clamp(*v, 0.0, 0.5));
    if (auto const v = number("cueHeightDeg")) s.cueHeightDeg = static_cast<float>(std::clamp(*v, 0.5, 10.0));
    if (auto const v = number("cueRangeM")) s.cueRangeM = static_cast<float>(std::clamp(*v, 0.5, 10.0));
    if (auto const v = number("doubleTapS")) s.doubleTapS = static_cast<float>(std::clamp(*v, 0.15, 1.5));
    if (auto const v = number("reachM")) s.reachM = static_cast<float>(std::clamp(*v, 0.3, 5.0));
    if (auto const v = number("commit")) s.commit = *v != 0.0;
    if (auto const v = number("trace")) s.trace = *v != 0.0;
    if (auto const v = ini::Get(loaded.file, "Traversal", "facing")) s.headFacing = *v != "pawn";
    if (auto const v = number("holstered")) s.holstered = *v != 0.0;
    if (auto const v = number("stepTo")) s.stepTo = *v != 0.0;
    if (auto const v = number("stepReachM")) s.stepReachM = static_cast<float>(std::clamp(*v, 0.3, 3.0));
    if (auto const v = number("stepFacingDeg")) s.stepFacingDeg = static_cast<float>(std::clamp(*v, 10.0, 90.0));
    if (gViewOverride) s.view = *gViewOverride;
    if (gMaskOverride) s.mask = *gMaskOverride;
    if (gCueOverride) s.cue = *gCueOverride;
    if (gTraceOverride) s.trace = *gTraceOverride;
    if (gCommitOverride) s.commit = *gCommitOverride;
    std::string const text = std::format("enabled {}, commit {} (the double A, {:.2f} s), cue {}, view {}, mask {} (vignette {:.2f}, blink {:.2f}/{:.2f}/{:.2f} s), "
                                         "settle {:.2f} s, reach {:.1f} m, facing {}, holstered {}, step to the vault {} (within {:.1f} m, "
                                         "{:.0f} deg)",
        s.enabled ? 1 : 0, s.commit ? 1 : 0, s.doubleTapS, s.cue ? 1 : 0, tv::Name(s.view), tv::Name(s.mask), s.vignetteStrength, s.blinkInS,
        s.blinkHoldS, s.blinkOutS, s.settleS, s.reachM, s.headFacing ? "head" : "pawn", s.holstered ? 1 : 0, s.stepTo ? 1 : 0,
        s.stepReachM, s.stepFacingDeg);
    if (text != gSettingsText) {
        gSettingsText = text;
        log::Info("traversal: [Traversal] {}", text);
    }
    gSettings = s;
}

} // namespace

#if defined(MEVR_GAME_LE1)
#include "game/Le1Traversal.inc"
#endif

namespace {

// Thin per-game backend interface: Traversal.cpp owns settings, shared presentation (owned vignette + cue
// publishing), startup retries on late-loaded packages, and CLI settings parsing; each game supplies only its
// native admission/observation hooks.
struct ITraversalBackend {
    virtual ~ITraversalBackend() = default;
    virtual bool TryStartup(tv::Settings const& settings, std::string const& settingsText) = 0;
    virtual void Tick(Link const& link, tv::Settings const& settings, std::string const& settingsText) = 0;
    virtual bool Moving() = 0;
    virtual bool Stepping() = 0;
    virtual bool FloorMoving() = 0;
    virtual std::string StatusJson() = 0;
    virtual void LogStats() = 0;
    virtual std::string Command(std::string const& args, Link const& link) = 0;
    virtual void Shutdown(Link const& link) = 0;
};

#if defined(MEVR_GAME_LE1)
struct Le1Backend final : ITraversalBackend {
    bool TryStartup(tv::Settings const&, std::string const&) override { return le1::TryStartup(); }
    void Tick(Link const& link, tv::Settings const& settings, std::string const&) override { le1::Tick(link, settings); }
    bool Moving() override { return le1::Moving(); }
    bool Stepping() override { return false; }
    bool FloorMoving() override { return le1::Moving(); }
    std::string StatusJson() override { return le1::StatusJson(); }
    void LogStats() override { log::Info("    traversal: {}", le1::StatusJson()); }
    std::string Command(std::string const&, Link const&) override { return {}; }
    void Shutdown(Link const& link) override { le1::Shutdown(link); }
};
ITraversalBackend& Backend() { static Le1Backend b; return b; }
#elif defined(MEVR_GAME_LE2)
struct Le2Backend final : ITraversalBackend {
    bool TryStartup(tv::Settings const& settings, std::string const& settingsText) override {
        if (!ue3::runtime::Up()) {
            log::Warn("traversal: our reflection layer is off ({}): no vault", ue3::runtime::Status());
            return false;
        }
        return le2::TryStartup(settings, settingsText);
    }
    void Tick(Link const& link, tv::Settings const& settings, std::string const& settingsText) override {
        if (!le2::Started()) return;
        le2::Tick(link, settings, settingsText);
    }
    bool Moving() override { return le2::Moving(); }
    bool Stepping() override { return le2::Stepping(); }
    bool FloorMoving() override { return le2::Moving(); }
    std::string StatusJson() override { return le2::StatusJson(); }
    void LogStats() override { le2::LogStats(); }
    std::string Command(std::string const& args, Link const& link) override { return le2::Command(args, link); }
    void Shutdown(Link const&) override { le2::Shutdown(); }
};
ITraversalBackend& Backend() { static Le2Backend b; return b; }
#elif defined(MEVR_GAME_LE3)
struct Le3Backend final : ITraversalBackend {
    bool TryStartup(tv::Settings const&, std::string const&) override { return le3::TryStartup(); }
    void Tick(Link const& link, tv::Settings const& settings, std::string const&) override { le3::Tick(link, settings); }
    bool Moving() override { return le3::Moving(); }
    bool Stepping() override {
        return le3::Stepping() || (climb::Active() && climb::ReadSettings().climb != tv::Climb::Dip);
    }
    bool FloorMoving() override { return le3::FloorMoving(); }
    std::string StatusJson() override { return le3::StatusJson(); }
    void LogStats() override { log::Info("    traversal: {}", le3::StatusJson()); }
    std::string Command(std::string const& args, Link const& link) override { return le3::Command(args, link); }
    void Shutdown(Link const&) override { le3::Shutdown(); }
};
ITraversalBackend& Backend() { static Le3Backend b; return b; }
#else
struct NullBackend final : ITraversalBackend {
    bool TryStartup(tv::Settings const&, std::string const&) override { return false; }
    void Tick(Link const&, tv::Settings const&, std::string const&) override {}
    bool Moving() override { return false; }
    bool Stepping() override { return false; }
    bool FloorMoving() override { return false; }
    std::string StatusJson() override {
        return "{\"started\": false, \"settings\": \"\", \"slots\": 0, \"near\": null, \"moving\": false, \"moves\": 0, \"presses\": 0, "
               "\"doubleTaps\": 0, \"commits\": 0, \"commitsRefused\": 0, \"violations\": 0, \"last\": null}";
    }
    void LogStats() override {}
    std::string Command(std::string const&, Link const&) override { return {}; }
    void Shutdown(Link const&) override {}
};
ITraversalBackend& Backend() { static NullBackend b; return b; }
#endif

} // namespace

namespace shared {

void PublishVignette(Link const& link, bool active, float amount) {
    if (link.setVignette == nullptr) {
        gVignetteOwned = false;
        return;
    }
    if (active || amount > 0.0f) {
        link.setVignette(amount);
        gVignetteOwned = true;
    } else if (gVignetteOwned) {
        link.setVignette(0.0f);
        gVignetteOwned = false;
    }
}

void PublishCue(Link const& link, tv::Cue const& cue, bool alwaysSend) {
    tv::Publish(cue);
    bool const wanted = cue.visible || cue.blink > 0.0f;
    if (link.setCue != nullptr && (alwaysSend || wanted || gCuePublished)) {
        link.setCue(&cue);
        gCuePublished = wanted;
    }
}

void ResetPresentation(Link const& link) {
    if (gVignetteOwned && link.setVignette != nullptr) {
        link.setVignette(0.0f);
    }
    gVignetteOwned = false;
    if (gCuePublished && link.setCue != nullptr) {
        tv::Cue empty;
        link.setCue(&empty);
    }
    gCuePublished = false;
}

} // namespace shared

bool TryStartup() {
    RefreshSettings();
    gBackendStarted = Backend().TryStartup(gSettings, gSettingsText);
    return gBackendStarted;
}

bool Ready() {
    return gBackendStarted;
}

void Tick(float /*deltaSeconds*/, Link const& link) {
    gLink = link;
    RefreshSettings();
    if (!gBackendStarted && ue3::runtime::Up()) {
        void const* const world = engine::World();
        std::uint64_t const nowMs = GetTickCount64();
        if (world != gLastRetryWorld) {
            gLastRetryWorld = world;
            gStartupRetriesThisWorld = 0;
            gNextStartupRetryMs = 0;
        }
        if (gStartupRetriesThisWorld < kMaxStartupRetriesPerWorld && nowMs >= gNextStartupRetryMs) {
            ++gStartupRetriesThisWorld;
            gNextStartupRetryMs = nowMs + 1000;
            gBackendStarted = Backend().TryStartup(gSettings, gSettingsText);
        }
    }
    if (!gBackendStarted) {
        return;
    }
    Backend().Tick(link, gSettings, gSettingsText);
}

bool Moving() {
    return gBackendStarted && Backend().Moving();
}

bool Stepping() {
    return gBackendStarted && Backend().Stepping();
}

bool FloorMoving() {
    return gBackendStarted && Backend().FloorMoving();
}

std::string StatusJson() {
    return Backend().StatusJson();
}

void LogStats() {
    Backend().LogStats();
}

std::string Command(std::string const& args, Link const& freshLink) {
    gLink = freshLink;
    return Command(args);
}
std::string Command(std::string const& args) {
    std::istringstream words(args);
    std::string verb;
    words >> verb;
    verb = ini::Lower(verb);
    auto const onOff = [&](std::optional<bool>& target, char const* what) {
        std::string v;
        words >> v;
        v = ini::Lower(v);
        if (v == "on" || v == "1") target = true;
        else if (v == "off" || v == "0") target = false;
        else if (v == "auto" || v == "ini") target.reset();
        gSettingsMs = 0;
        return std::format("traversal: {} {}", what, target ? (*target ? "on" : "off") : "from the ini");
    };
    if (verb == "view") {
        std::string v;
        words >> v;
        gViewOverride = v == "ini" ? std::nullopt : tv::ParseView(v);
        gSettingsMs = 0;
        return std::format("traversal: view {}", gViewOverride ? tv::Name(*gViewOverride) : "from the ini");
    }
    if (verb == "mask") {
        std::string v;
        words >> v;
        gMaskOverride = v == "ini" ? std::nullopt : tv::ParseMask(v);
        gSettingsMs = 0;
        return std::format("traversal: mask {}", gMaskOverride ? tv::Name(*gMaskOverride) : "from the ini");
    }
    if (verb == "cue") return onOff(gCueOverride, "cue");
    if (verb == "trace") return onOff(gTraceOverride, "trace");
    if (verb == "commit") return onOff(gCommitOverride, "commit on the double A");
    if (std::string handled = Backend().Command(args, gLink); !handled.empty()) {
        return handled;
    }
    return "usage: mevr traversal status | slots | near | place <link> <slot> [backM] [sideM] [yawDeg] | go | try | pause <s> | "
           "view game|level|ini | mask none|vignette|blink|ini | cue on|off|ini | trace on|off | commit on|off|ini | "
           "climb [status | dip | paced | ride | use | ini | grab [left|right] | route [withinM]]";
}

void Shutdown() {
    Backend().Shutdown(gLink);
    shared::ResetPresentation(gLink);
    gBackendStarted = false;
    gNextStartupRetryMs = 0;
    gLastRetryWorld = nullptr;
    gStartupRetriesThisWorld = 0;
    gLink = {};
    gSettingsMs = 0;
    gSettingsText.clear();
}

} // namespace mevr::game::traversal
