// SPDX-License-Identifier: MIT
#include "game/HammerheadScope.hpp"

#if defined(MEVR_GAME_LE2)

#include "core/Log.hpp"
#include "core/vr/SettingsFile.hpp"
#include "core/vr/Controllers.hpp"
#include "core/vr/HammerheadScope.hpp"
#include "core/ik/Rigid.hpp"
#include "engine/Engine.hpp"
#include "engine/SettingsFile.hpp"
#include "engine/Skeleton.hpp"
#include "game/InputArbiter.hpp"
#include "game/Player.hpp"
#include "game/SceneCaptureRig.hpp"
#include "ue3/Handles.hpp"
#include "ue3/Params.hpp"
#include "ue3/Runtime.hpp"

#include <Windows.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <format>
#include <numbers>
#include <optional>
#include <sstream>

namespace mevr::game::hammerhead_scope {
namespace {

namespace rules = vr::hammerhead_scope;

// Every row in engine/ReflectCheck's CheckLe2HammerheadScope.
ue3::FieldRef gMesh{"Engine.Pawn", "Mesh", ue3::kEveryGame};
ue3::FieldRef gAttachments{"Engine.SkeletalMeshComponent", "Attachments", ue3::kEveryGame};
ue3::FieldRef gAttachedComponent{gAttachments, "Component"};
ue3::FieldRef gStaticMesh{"Engine.StaticMeshComponent", "StaticMesh", ue3::kEveryGame};
ue3::FieldRef gHiddenGame{"Engine.PrimitiveComponent", "HiddenGame", ue3::kEveryGame};
ue3::FieldRef gMaterials{"Engine.MeshComponent", "Materials", ue3::kEveryGame};
ue3::FieldRef gTextureParameters{"Engine.MaterialInstanceConstant", "TextureParameterValues", ue3::kEveryGame};
ue3::FieldRef gTextureParameterName{gTextureParameters, "ParameterName"};
ue3::ClassRef gMicClass{"Engine.MaterialInstanceConstant", ue3::kEveryGame};
ue3::FunctionRef gSetHidden{"Engine.PrimitiveComponent.SetHidden", ue3::kEveryGame};
ue3::FunctionRef gSetTexture{"Engine.MaterialInstanceConstant.SetTextureParameterValue", ue3::kEveryGame};

constexpr int kTargetWidth = 1536;    // the picture spans ~120 degrees of the view: about the headset's own density
constexpr float kDefaultLens = 350.0f;  // units ahead of the eye along the aim: clear of the nose

struct Parts {
    ue3::Kept pawn, chassis;
    std::array<ue3::Kept, rules::kRows> rows;
    ue3::Kept reticle, cabin, material;
    ue3::Name parameter{};
    bool complete = false;
};

struct State {
    std::optional<bool> override;  // `mevr hhscope on|off`, `auto` back to the setting
    std::optional<float> forced;   // `mevr hhscope zoom <field>`: a field without the click (tests)
    bool anyView = false;          // `mevr hhscope anyview`: run without the host's cockpit drawn (tests, the chase view)
    float lens = kDefaultLens;
    Parts parts;
    ue3::Object* lastPawn = nullptr;
    float field = 0.0f;    // the field held (0: no picture)
    float progress = 0.0f; // the sweep
    int rowsShown = 0;
    bool reticleShown = false;
    bool wasDown = false;
    capture_rig::Rig rig;
    bool textureSet = false;
    std::string why = "no vehicle";
    std::string loggedWhy;
} g;

bool Setting() {
    static bool const on = vr::settings_file::Int(L"Hammerhead", L"scope", 1, engine::SettingsFile().c_str()) != 0;
    return on;
}

bool Wanted() { return g.override.value_or(Setting()); }

void NoteWhy(std::string why) {
    g.why = std::move(why);
    if (g.why != g.loggedWhy) {
        g.loggedWhy = g.why;
        log::Info("hammerhead scope: {}", g.why);
    }
}

template <class F>
bool CallOn(ue3::Object* object, ue3::FunctionRef& function, F&& fill) {
    if (object == nullptr || function.Get() == nullptr) return false;
    ue3::Params p(ue3::runtime::Get(), function.Get());
    return fill(p) && ue3::runtime::Call(object, function.Get(), p);
}

void SetHidden(ue3::Kept const& kept, bool hidden) {
    ue3::Object* const component = kept.Live();
    if (component == nullptr || gHiddenGame.ReadBool(component).value_or(!hidden) == hidden) return;
    CallOn(component, gSetHidden, [&](ue3::Params& p) { return p.SetBool("NewHidden", hidden); });
}

bool Visible(ue3::Kept const& kept) {
    ue3::Object* const component = kept.Live();
    return component != nullptr && !gHiddenGame.ReadBool(component).value_or(true);
}

std::string MeshName(ue3::Object* component) {
    ue3::Object* const* const mesh = gStaticMesh.In<ue3::Object*>(component);
    return mesh != nullptr && *mesh != nullptr ? ue3::runtime::Get().NameText(*mesh) : std::string();
}

// The v056 parts on this vehicle's chassis: the rows by their mesh (HH56_Scope00 at the top), the reticle, a cabin part
// (whether the cockpit is drawn) and the rows' shared material instance with its texture parameter.
Parts Find(ue3::Object* pawn) {
    Parts parts;
    ue3::Object* const* const chassis = gMesh.In<ue3::Object*>(pawn);
    if (chassis == nullptr || *chassis == nullptr) return parts;
    auto const attached = gAttachments.ElementsOf(*chassis, 1024);
    if (!attached) return parts;
    ue3::Reflection& r = ue3::runtime::Get();
    int rows = 0;
    for (std::int32_t i = 0; i < attached->count; ++i) {
        ue3::Object* const* const slot = gAttachedComponent.In<ue3::Object*>(attached->At(i));
        ue3::Object* const component = slot != nullptr ? *slot : nullptr;
        if (component == nullptr) continue;
        std::string const name = r.NameText(component);
        if (name.starts_with("HH56Scope")) {
            std::string const mesh = MeshName(component);
            int row = -1;
            if (mesh.size() == 12 && mesh.starts_with("HH56_Scope")) std::from_chars(mesh.data() + 10, mesh.data() + 12, row);
            if (row < 0 || row >= rules::kRows || parts.rows[row]) return Parts{};
            parts.rows[row] = ue3::Kept(component);
            ++rows;
            if (!parts.material) {
                auto const materials = gMaterials.ElementsOf(component, 8);
                ue3::Object* const* const first = materials ? static_cast<ue3::Object* const*>(materials->At(0)) : nullptr;
                if (first != nullptr && *first != nullptr && r.IsA(*first, gMicClass.Get())) parts.material = ue3::Kept(*first);
            }
        } else if (name.starts_with("HH56Reticle")) {
            parts.reticle = ue3::Kept(component);
        } else if (!parts.cabin && name.starts_with("HH35Cabin")) {
            parts.cabin = ue3::Kept(component);
        }
    }
    if (rows != rules::kRows || !parts.reticle || !parts.cabin || !parts.material) return Parts{};
    auto const textures = gTextureParameters.ElementsOf(parts.material.Live(), 16);
    ue3::Name const* const parameter = textures && textures->count > 0 ? gTextureParameterName.In<ue3::Name>(textures->At(0)) : nullptr;
    if (parameter == nullptr) return Parts{};
    parts.parameter = *parameter;
    parts.pawn = ue3::Kept(pawn);
    parts.chassis = ue3::Kept(*chassis);
    parts.complete = true;
    return parts;
}

void ShowRows(int rows, bool reticle) {
    if (rows == g.rowsShown && reticle == g.reticleShown) return;
    for (int i = 0; i < rules::kRows; ++i) SetHidden(g.parts.rows[i], i >= rows);
    SetHidden(g.parts.reticle, !reticle);
    g.rowsShown = rows;
    g.reticleShown = reticle;
}

void Drop(char const* why) {
    if (g.parts.complete) {
        g.rowsShown = -1;
        ShowRows(0, false);
    }
    if (g.rig.Alive()) g.rig.Destroy(why);
    else g.rig.Forget();
    g.parts = {};
    g.textureSet = false;
    g.field = 0.0f;
    g.progress = 0.0f;
    g.rowsShown = 0;
    g.reticleShown = false;
}

ue3::Vector Forward(ue3::Rotator const& r) {
    constexpr double kUnit = std::numbers::pi / 32768.0;
    double const pitch = r.pitch * kUnit, yaw = r.yaw * kUnit;
    return {static_cast<float>(std::cos(pitch) * std::cos(yaw)), static_cast<float>(std::cos(pitch) * std::sin(yaw)),
        static_cast<float>(std::sin(pitch))};
}

bool EnsureCapture(ue3::Vector const& at) {
    if (g.rig.Alive()) return true;
    g.rig.Forget();
    g.textureSet = false;
    capture_rig::Options options;
    options.width = kTargetWidth;
    options.height = rules::TargetHeight(kTargetWidth);
    options.fovDeg = g.field > 0.0f ? g.field : rules::kFields.front();
    options.nearUnits = 20.0f;
    options.postProcess = false;  // the sequels' captures take no chain (engine::adapter::kCapturePostProcess)
    if (!g.rig.Create("hammerhead scope", options, at)) {
        NoteWhy(std::format("no capture: {}", g.rig.Failure()));
        return false;
    }
    return true;
}

bool SetTexture() {
    if (g.textureSet) return true;
    ue3::Object* const material = g.parts.material.Live();
    auto* const target = reinterpret_cast<ue3::Object*>(g.rig.Target());
    if (material == nullptr || target == nullptr) return false;
    g.textureSet = CallOn(material, gSetTexture, [&](ue3::Params& p) {
        return p.Set("ParameterName", g.parts.parameter) && p.Set("Value", target);
    });
    if (g.textureSet) log::Info("hammerhead scope: the picture's material shows the capture ({}x{})", g.rig.Width(), g.rig.Height());
    return g.textureSet;
}

} // namespace

bool OpticsAvailable() {
    return Wanted() && g.parts.complete && g.parts.chassis.Live() != nullptr && g.parts.material.Live() != nullptr &&
        (g.anyView || Visible(g.parts.cabin));
}

void Tick(float deltaSeconds) {
    bool const pressed = input_arbiter::Current().r3EdgeForVehicleOptics;
    g.wasDown = vr::controllers::Latest().active && vr::controllers::Latest().right.stickClick;

    ue3::Object* const controller = player::Controller();
    ue3::Object* const pawn = controller != nullptr ? player::Pawn(controller) : nullptr;
    if (!Wanted() || pawn == nullptr) {
        if (g.parts.complete || g.rig.Alive()) Drop(Wanted() ? "no pawn" : "off");
        g.lastPawn = pawn;
        NoteWhy(Wanted() ? "no pawn" : "off");
        return;
    }
    if (pawn != g.lastPawn || (g.parts.complete && g.parts.pawn.Live() != pawn)) {
        Drop("another pawn");
        g.lastPawn = pawn;
        g.parts = Find(pawn);
        NoteWhy(g.parts.complete ? "the v056 scope rows are on this vehicle" : "no scope rows on the pawn");
    }
    if (!g.parts.complete) return;
    if (g.parts.chassis.Live() == nullptr || g.parts.material.Live() == nullptr) {
        Drop("the vehicle went away");
        g.lastPawn = nullptr;
        return;
    }

    bool const cockpit = g.anyView || Visible(g.parts.cabin);
    if (!cockpit) {
        if (g.field > 0.0f || g.progress > 0.0f) {
            g.field = 0.0f;
            g.progress = 0.0f;
            ShowRows(0, false);
            if (g.rig.Alive()) g.rig.SetEnabled(false);
        }
        NoteWhy("the cockpit isn't drawn");
        return;
    }
    if (g.forced) {
        g.field = *g.forced;
    } else if (pressed) {
        g.field = rules::NextField(g.field);
        log::Info("hammerhead scope: R3: {}", g.field > 0.0f ? std::format("{:.0f} degrees", g.field) : std::string("off"));
    }

    rules::Shown const shown = rules::Advance(g.progress, g.field > 0.0f, deltaSeconds);
    ue3::Object* const row = g.parts.rows[0].Live();
    ik::Vec3 const eye = ik::TransformPoint(engine::skeleton::LocalToWorld(row), {0, 0, 0});
    ue3::Rotator const aim = player::Rotation(controller).value_or(ue3::Rotator{});
    ue3::Vector const forward = Forward(aim);
    ue3::Vector const lens{static_cast<float>(eye.x) + forward.x * g.lens, static_cast<float>(eye.y) + forward.y * g.lens,
        static_cast<float>(eye.z) + forward.z * g.lens};

    if (shown.capture) {
        if (!EnsureCapture(lens) || !SetTexture()) {
            ShowRows(0, false);
            return;
        }
        if (g.field > 0.0f) g.rig.SetFov(g.field);
        if (!g.rig.Enabled()) g.rig.SetEnabled(true);
        g.rig.Point(lens, ue3::Rotator{aim.pitch, aim.yaw, 0});
        g.rig.Tick();
        NoteWhy(std::format("picture at {:.0f} degrees", g.rig.FovDeg()));
    } else {
        if (g.rig.Alive() && g.rig.Enabled()) g.rig.SetEnabled(false);
        NoteWhy("see-through (R3 zooms)");
    }
    ShowRows(shown.rows, shown.reticle);
}

void Stop(bool exiting) {
    if (exiting) {
        g.rig.Forget();
        g.parts = {};
        return;
    }
    Drop("stopped");
    g.lastPawn = nullptr;
}

std::string Status() {
    return std::format("hhscope: {} | field {:.0f} rows {}/{} reticle {} capture {} ({} ticks) lens {:.0f}",
        g.why, g.field, g.rowsShown, rules::kRows, g.reticleShown ? "on" : "off",
        g.rig.Alive() ? (g.rig.Enabled() ? "on" : "parked") : "none", g.rig.EnabledTicks(), g.lens);
}

std::string Command(std::string_view args) {
    std::istringstream words{std::string(args)};
    std::string verb, value;
    words >> verb >> value;
    if (verb == "on" || verb == "off") {
        g.override = verb == "on";
    } else if (verb == "auto") {
        g.override.reset();
    } else if (verb == "anyview") {
        g.anyView = value != "off";
    } else if (verb == "zoom") {
        if (value.empty() || value == "auto") g.forced.reset();
        else if (value == "off") g.forced = 0.0f;
        else {
            float field = 0.0f;
            if (std::from_chars(value.data(), value.data() + value.size(), field).ec != std::errc{} || field < 1.0f || field > 90.0f)
                return "usage: mevr hhscope zoom [30|12|5|off|auto]";
            g.forced = field;
        }
    } else if (verb == "lens") {
        float units = 0.0f;
        if (std::from_chars(value.data(), value.data() + value.size(), units).ec != std::errc{} || units < 0.0f || units > 2000.0f)
            return "usage: mevr hhscope lens <units 0..2000>";
        g.lens = units;
    } else if (!verb.empty() && verb != "status") {
        return "usage: mevr hhscope [status|on|off|auto|anyview [off]|zoom [30|12|5|off|auto]|lens <units>]";
    }
    return Status();
}

} // namespace mevr::game::hammerhead_scope

#endif
