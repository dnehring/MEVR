// SPDX-License-Identifier: MIT
#include "game/HandContact.hpp"

#include "core/Ini.hpp"
#include "core/Log.hpp"
#include "core/ik/ContactShapes.hpp"
#include "core/ik/HandContact.hpp"
#include "core/ik/Rigid.hpp"
#include "engine/BonePose.hpp"
#include "engine/GameAdapter.hpp"
#include "engine/SettingsFile.hpp"
#include "engine/Skeleton.hpp"
#include "engine/XrToUnreal.hpp"
#include "game/Player.hpp"
#include "game/TraversalClimb.hpp"
#include "ue3/Handles.hpp"
#include "ue3/Runtime.hpp"

#include <Windows.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace mevr::game::hand_contact {
namespace {

namespace hc = ik::hand_contact;

ue3::FieldRef gWorldInfo{"Engine.Actor", "WorldInfo", ue3::kEveryGame};
ue3::FieldRef gPawnList{"Engine.WorldInfo", "PawnList", ue3::kEveryGame};
ue3::FieldRef gNextPawn{"Engine.Pawn", "NextPawn", ue3::kEveryGame};
ue3::FieldRef gHidden{"Engine.Actor", "bHidden", ue3::kEveryGame};
ue3::FieldRef gOwner{"Engine.Actor", "Owner", ue3::kEveryGame};
ue3::FunctionRef gTrace{"Engine.Actor.Trace", ue3::kEveryGame};
ue3::ClassRef gPawnClass{"Engine.Pawn", ue3::kEveryGame};
ue3::FieldRef gHeadMesh{"SFXGame.BioPawn", engine::adapter::kBioPawnHeadMesh, ue3::kEveryGame};

constexpr char kBlock[] =
    "\n"
    "[HandContact]\n"
    "; Hand contact with other characters (research/73): Shepard's hand stops at a person's body (squadmates, NPCs, enemies)\n"
    "; and slides along it instead of passing through, while your controller goes on; the hand buzzes on contact. Nobody is\n"
    "; pushed. on = 0 turns it off. handRadiusM: the hand's size (metres); rangeM: how far from Shepard people are checked;\n"
    "; maxPeople: at most this many, nearest first; haptic = 0: no buzz.\n"
    "; The gun in your hand (section 5): gun = 1 stops the gun too at people and, with walls = 1, at walls and crates (your shots\n"
    "; come from the gun as drawn); otherHand = 1 stops your free hand at the gun; gunRadiusM: the gun's thickness (metres).\n"
    "; shapes = 1: a person's own model, not a tube per bone (research/104): MEVR Setup fits capsules just under each character's\n"
    "; skin from your game files (rig\\<GAME>\\contact-shapes.bin); a model it has none for keeps the bone capsules.\n"
    "on = 1\n"
    "shapes = 1\n"
    "handRadiusM = 0.045\n"
    "rangeM = 2.5\n"
    "maxPeople = 8\n"
    "haptic = 1\n"
    "gun = 1\n"
    "walls = 1\n"
    "otherHand = 1\n"
    "gunRadiusM = 0.025\n";

struct Settings {
    bool on = true;
    double handRadiusM = 0.045;
    double rangeM = 2.5;
    int maxPeople = 8;
    bool haptic = true;
    bool gun = true;
    bool walls = true;
    bool otherHand = true;
    double gunRadiusM = 0.025;
    bool shapes = true;
    bool operator==(Settings const&) const = default;
};
Settings gSettings;
std::optional<bool> gShapesOverride;  // `mevr contact shapes on|off`
std::optional<bool> gOverride;  // `mevr contact on|off`
std::optional<bool> gGunOverride;    // `mevr contact gun on|off`
std::optional<bool> gWallsOverride;  // `mevr contact walls on|off`
std::optional<bool> gOtherOverride;  // `mevr contact otherhand on|off`
std::uint64_t gSettingsAtMs = 0;
bool gTriedAppend = false;

void RefreshSettings() {
    std::uint64_t const now = GetTickCount64();
    if (gSettingsAtMs != 0 && now - gSettingsAtMs < 1000) {
        return;
    }
    gSettingsAtMs = now;
    std::filesystem::path const path = engine::SettingsFile();
    ini::Loaded const loaded = vr::settings_file::Load(path);
    if (loaded.exists && loaded.file.find("HandContact") == loaded.file.end() && !gTriedAppend) {
        gTriedAppend = true;
        // core/vr/SettingsFile Append: in the file's own encoding, one move; a per-game key to this game's section.
        if (std::string const error = vr::settings_file::Append(path, kBlock); error.empty()) {
            log::Info("hand contact: added the [HandContact] defaults to {}", ini::Utf8(path));
        } else {
            log::Warn("hand contact: couldn't add the [HandContact] defaults to {} ({}); they apply", ini::Utf8(path), error);
        }
    }
    Settings s;
    if (auto const v = ini::GetNumber(loaded.file, "HandContact", "on")) {
        s.on = *v != 0.0;
    }
    if (auto const v = ini::GetNumber(loaded.file, "HandContact", "handRadiusM")) {
        s.handRadiusM = std::clamp(*v, 0.01, 0.15);
    }
    if (auto const v = ini::GetNumber(loaded.file, "HandContact", "rangeM")) {
        s.rangeM = std::clamp(*v, 0.5, 10.0);
    }
    if (auto const v = ini::GetNumber(loaded.file, "HandContact", "maxPeople")) {
        s.maxPeople = static_cast<int>(std::clamp(*v, 1.0, 32.0));
    }
    if (auto const v = ini::GetNumber(loaded.file, "HandContact", "haptic")) {
        s.haptic = *v != 0.0;
    }
    if (auto const v = ini::GetNumber(loaded.file, "HandContact", "gun")) {
        s.gun = *v != 0.0;
    }
    if (auto const v = ini::GetNumber(loaded.file, "HandContact", "walls")) {
        s.walls = *v != 0.0;
    }
    if (auto const v = ini::GetNumber(loaded.file, "HandContact", "otherHand")) {
        s.otherHand = *v != 0.0;
    }
    if (auto const v = ini::GetNumber(loaded.file, "HandContact", "gunRadiusM")) {
        s.gunRadiusM = std::clamp(*v, 0.005, 0.08);
    }
    if (auto const v = ini::GetNumber(loaded.file, "HandContact", "shapes")) {
        s.shapes = *v != 0.0;
    }
    if (gShapesOverride) {
        s.shapes = *gShapesOverride;
    }
    if (gOverride) {
        s.on = *gOverride;
    }
    if (gGunOverride) {
        s.gun = *gGunOverride;
    }
    if (gWallsOverride) {
        s.walls = *gWallsOverride;
    }
    if (gOtherOverride) {
        s.otherHand = *gOtherOverride;
    }
    static bool logged = false;
    if (!logged || !(s == gSettings)) {
        logged = true;
        log::Info("hand contact: {} (hand {:.1f} cm, people within {:.1f} m, at most {}, buzz {}; the gun {}{}{}, {:.1f} cm thick)",
            s.on ? "on" : "off", s.handRadiusM * 100.0, s.rangeM, s.maxPeople, s.haptic ? "on" : "off",
            s.gun ? "stops at people" : "passes through", s.gun && s.walls ? " and walls" : "",
            s.gun && s.otherHand ? ", the free hand stops at it" : "", s.gunRadiusM * 100.0);
    }
    gSettings = s;
}

// The fitted shapes of every character mesh (research/104, tier A): MEVR Setup's %LOCALAPPDATA%\MEVR\rig\<GAME>\contact-shapes.bin,
// read once and again when its size or time change (checked every 20 s). A mesh with no record keeps its bone capsules.
std::shared_ptr<ik::contact_shapes::File> gShapesFile;
int gShapesEpoch = 0;  // a new file (or the setting changed): the per-asset bodies are looked up again
std::uint64_t gShapesCheckedMs = 0;
std::uintmax_t gShapesSize = 0;
std::filesystem::file_time_type gShapesTime{};
bool gShapesWasOn = false;

std::filesystem::path ShapesPath() {
    wchar_t local[MAX_PATH] = {};
    if (GetEnvironmentVariableW(L"LOCALAPPDATA", local, MAX_PATH) == 0) {
        return {};
    }
    return std::filesystem::path(local) / L"MEVR" / L"rig" / MEVR_GAME_NAME_W / L"contact-shapes.bin";
}

void RefreshShapesFile() {
    std::uint64_t const now = GetTickCount64();
    bool const on = gSettings.shapes;
    if (on != gShapesWasOn) {
        gShapesWasOn = on;
        ++gShapesEpoch;
        gShapesCheckedMs = 0;
        if (!on) {
            gShapesFile.reset();
            gShapesSize = 0;
        }
    }
    if (!on || (gShapesCheckedMs != 0 && now - gShapesCheckedMs < 20000)) {
        return;
    }
    gShapesCheckedMs = now;
    std::filesystem::path const path = ShapesPath();
    std::error_code ec;
    std::uintmax_t const size = path.empty() ? 0 : std::filesystem::file_size(path, ec);
    if (ec || size == 0) {
        if (gShapesFile) {
            log::Info("hand contact: the shapes file is gone: bone capsules");
            gShapesFile.reset();
            ++gShapesEpoch;
        }
        gShapesSize = 0;
        return;
    }
    auto const time = std::filesystem::last_write_time(path, ec);
    if (gShapesFile && size == gShapesSize && time == gShapesTime) {
        return;
    }
    gShapesSize = size;
    gShapesTime = time;
    std::ifstream in(path, std::ios::binary);
    std::string const bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    std::string why;
    std::uint64_t const started = GetTickCount64();
    auto parsed = ik::contact_shapes::File::Parse(bytes, &why);
    if (!parsed) {
        log::Warn("hand contact: {} is unreadable ({}): bone capsules (MEVR Setup's Repair builds it again)", ini::Utf8(path), why);
        gShapesFile.reset();
        ++gShapesEpoch;
        return;
    }
    gShapesFile = std::make_shared<ik::contact_shapes::File>(std::move(*parsed));
    ++gShapesEpoch;
    log::Info("hand contact: the fitted shapes of {} models ({} capsules, {} KB) read in {} ms from {}", gShapesFile->MeshCount(),
        gShapesFile->ShapeCount(), size / 1024, GetTickCount64() - started, ini::Utf8(path));
}

// A mesh asset's body parts (by its bone names) and, when the shapes file has the mesh, its fitted shapes bound to the live
// skeleton, kept per asset.
struct Body {
    int boneCount = -1;
    int epoch = -1;
    std::vector<hc::BonePart> parts;
    ik::contact_shapes::MeshShapes const* shapes = nullptr;  // in *gShapesFile, valid until the epoch moves
    std::vector<int> carrierBone;
    bool logged = false;
};
std::unordered_map<ue3::Object const*, Body> gBodies;
ue3::Object const* gBodiesWorld = nullptr;

Body const* BodyOf(ue3::Object* mesh) {
    ue3::Object const* const asset = player::SkeletalMesh(mesh);
    if (asset == nullptr) {
        return nullptr;
    }
    int const count = engine::skeleton::RefBoneCount(mesh);
    if (count <= 0) {
        return nullptr;
    }
    auto it = gBodies.find(asset);
    if (it != gBodies.end() && it->second.boneCount == count && it->second.epoch == gShapesEpoch) {
        return &it->second;
    }
    Body body;
    body.boneCount = count;
    body.epoch = gShapesEpoch;
    if (auto const skeleton = engine::skeleton::ReadRefSkeleton(mesh)) {
        body.parts = hc::PartsFor(skeleton->names, skeleton->parents);
        if (gShapesFile) {
            body.shapes = gShapesFile->Find(ue3::runtime::NameText(ue3::runtime::Get().NameOf(asset)), count);
            if (body.shapes != nullptr) {
                body.carrierBone = ik::contact_shapes::Bind(*body.shapes, skeleton->names);
                if (std::count_if(body.carrierBone.begin(), body.carrierBone.end(), [](int b) { return b >= 0; }) == 0) {
                    body.shapes = nullptr;  // none of its bones are on this skeleton: not this mesh
                    body.carrierBone.clear();
                }
            }
        }
    }
    it = gBodies.insert_or_assign(asset, std::move(body)).first;
    return &it->second;
}

// `first`, then `second`, as one affine (UE3's row layout: rows 0-2 the images of the axes, row 3 the origin).
ik::Affine Then(ik::Affine const& first, ik::Affine const& second) {
    ik::Affine out;
    for (int r = 0; r < 3; ++r) {
        ik::Vec3 const axis = ik::TransformDirection(second, {first.m[r][0], first.m[r][1], first.m[r][2]});
        out.m[r][0] = axis.x;
        out.m[r][1] = axis.y;
        out.m[r][2] = axis.z;
        out.m[r][3] = 0.0;
    }
    ik::Vec3 const origin = ik::TransformPoint(second, {first.m[3][0], first.m[3][1], first.m[3][2]});
    out.m[3][0] = origin.x;
    out.m[3][1] = origin.y;
    out.m[3][2] = origin.z;
    out.m[3][3] = 1.0;
    return out;
}

// The people found on the last fill (the console and the heartbeat).
struct Person {
    ue3::Object* pawn = nullptr;
    double distanceM = 0.0;
    int parts = 0;
    int capsules = 0;
    char tier = 'C';           // 'A': the fitted shapes of their own model; 'C': a capsule per bone by its name
    int shapeComponents = 0;   // tier A: the drawn components (body, head) whose shapes were placed
    bool hasBounds = false;    // tier A: where the placed capsules are in the WORLD, against the pawn's own place (the check that
    ik::Vec3 boundsMin;        // the transform chain from the bone frames to the request is right: `mevr contact people`)
    ik::Vec3 boundsMax;
};
std::vector<Person> gPeople;
std::optional<ik::Affine> gComponentToWorld;  // the last fill's: the writer's hand points (component space) in the world, for the console
int gLastCapsules = 0;
std::string gStatus = "not run yet";

// The heartbeat's period, per hand.
struct Period {
    int touches = 0;
    double deepestM = 0.0;
    double mostMovedM = 0.0;
    hc::Part part = hc::Part::None;
    int gunTouches = 0;   // of the touches, the gun's (the right hand's)
    int wallTouches = 0;  // ...and at a wall
    int onGun = 0;        // the free hand's touches of the gun (the left)
};
// The gun's part this tick and over the heartbeat's period.
struct GunState {
    std::string status = "not run yet";
    bool inRequest = false;  // this tick's request has the gun
    int traces = 0;          // this tick's
    int walls = 0;
};
GunState gGun;
// The reach lines of both hands (FillWorld) this tick.
struct WorldReach {
    std::string status = "not run yet";
    int lines = 0;
    std::array<int, 2> walls{0, 0};
};
WorldReach gWorldReach;
struct GunPeriod {
    int ticks = 0;         // ticks with the gun in the request
    int traces = 0;
    int armWalls = 0;      // walls the arm's trace found (the hand beyond a surface)
    int gunWalls = 0;      // ...the gun's trace found
    int insideStarts = 0;  // traces that began inside something (no wall from them)
    int pawnsPassed = 0;   // pawns a trace passed over (people are the capsules)
    int ownPassed = 0;     // the player's own things it passed over
};
GunPeriod gGunPeriod;
int gWallLogs = 0;  // the first walls met, by what (at most a few lines a session)
std::array<Period, 2> gPeriod;
std::array<bool, 2> gTouching{false, false};
std::array<std::uint64_t, 2> gLastPulseMs{0, 0};
std::uint64_t gTotalTouches = 0;
bool gContinuousOn[2] = {false, false};

double Distance(ue3::Vector a, ue3::Vector b) {
    return std::hypot(static_cast<double>(a.x - b.x), static_cast<double>(a.y - b.y), static_cast<double>(a.z - b.z));
}

} // namespace

void Fill(engine::bone_pose::Request& request, ue3::Object* playerPawn, ik::Affine const& worldToComponent, bool firstPerson) {
    RefreshSettings();
    RefreshShapesFile();
    request.contact = {};
    gPeople.clear();
    gLastCapsules = 0;
    if (!gSettings.on) {
        gStatus = gOverride ? "off (mevr contact off)" : "off ([HandContact] on = 0)";
        return;
    }
    if (!firstPerson) {
        gStatus = "standing by: the hands aren't first person";
        return;
    }
    if (playerPawn == nullptr || !ue3::runtime::Up()) {
        gStatus = "standing by: no player pawn";
        return;
    }
    std::optional<ue3::Vector> const at = player::Location(playerPawn);
    ue3::Object* const world = gWorldInfo.Read<ue3::Object*>(playerPawn).value_or(nullptr);
    if (!at || world == nullptr) {
        gStatus = "standing by: the player's place or world unreadable";
        return;
    }
    if (world != gBodiesWorld) {
        gBodies.clear();  // a new level: its assets may sit where freed ones were
        gBodiesWorld = world;
    }
    double const rangeUnits = gSettings.rangeM * engine::kUnitsPerMeter;
    std::vector<std::pair<double, ue3::Object*>> nearby;
    int guard = 0;
    for (ue3::Object* p = gPawnList.Read<ue3::Object*>(world).value_or(nullptr); p != nullptr && guard < 512;
         p = gNextPawn.Read<ue3::Object*>(p).value_or(nullptr), ++guard) {
        if (!ue3::runtime::Get().IsAlive(p)) {
            break;  // a level torn down under us leaves freed pawns in the list (CLAUDE.md, LivePawns)
        }
        if (p == playerPawn || !player::IsBioPawn(p) || gHidden.ReadBool(p).value_or(true)) {
            continue;
        }
        std::optional<ue3::Vector> const there = player::Location(p);
        if (!there) {
            continue;
        }
        double const d = Distance(*there, *at);
        if (d <= rangeUnits) {
            nearby.emplace_back(d, p);
        }
    }
    std::sort(nearby.begin(), nearby.end(), [](auto const& a, auto const& b) { return a.first < b.first; });
    if (nearby.size() > static_cast<std::size_t>(gSettings.maxPeople)) {
        nearby.resize(static_cast<std::size_t>(gSettings.maxPeople));
    }
    // World units to this request's component units (the player's mesh may be scaled).
    double const perWorld = ik::Length(ik::TransformDirection(worldToComponent, {1.0, 0.0, 0.0}));
    double const unitsPerMeterHere = engine::kUnitsPerMeter * (perWorld > 1e-6 && std::isfinite(perWorld) ? perWorld : 1.0);
    std::vector<ik::Vec3> positions;
    std::vector<ik::Transform> pose;
    // The fitted shapes of one drawn component (a person's body, their head), placed into the request: the bones within the
    // hand's reach of the player only (a fitted body is a few hundred capsules, the bone set a dozen). False when the component
    // has no fitted record or isn't posed.
    gComponentToWorld = ik::InverseAffine(worldToComponent);
    ik::Vec3 const playerAt = ik::TransformPoint(worldToComponent, {static_cast<double>(at->x), static_cast<double>(at->y), static_cast<double>(at->z)});
    double const reachUnits = (1.2 + gSettings.handRadiusM) * unitsPerMeterHere;
    auto placeShapes = [&](ue3::Object* component, Person& person) {
        Body const* const body = component != nullptr ? BodyOf(component) : nullptr;
        if (body == nullptr || body->shapes == nullptr) {
            return false;
        }
        std::span<engine::skeleton::BoneAtom> const bases = engine::skeleton::SpaceBases(component);
        if (static_cast<int>(bases.size()) != body->boneCount) {
            return false;
        }
        pose.resize(bases.size());
        for (std::size_t i = 0; i < bases.size(); ++i) {
            pose[i] = engine::skeleton::ToTransform(bases[i]);
        }
        ik::Affine const toRequest = Then(engine::skeleton::LocalToWorld(component), worldToComponent);
        double const scale = ik::Length(ik::TransformDirection(toRequest, {1.0, 0.0, 0.0}));
        if (!(scale > 1e-6) || !std::isfinite(scale)) {
            return false;
        }
        std::size_t const before = request.contact.capsules.size();
        person.capsules += static_cast<int>(
            ik::contact_shapes::Place(*body->shapes, body->carrierBone, pose, toRequest, scale, playerAt, reachUnits, request.contact.capsules));
        ++person.shapeComponents;
        if (auto const back = ik::InverseAffine(worldToComponent)) {
            for (std::size_t i = before; i < request.contact.capsules.size(); ++i) {
                for (ik::Vec3 const end : {request.contact.capsules[i].a, request.contact.capsules[i].b}) {
                    ik::Vec3 const w = ik::TransformPoint(*back, end);
                    person.boundsMin = person.hasBounds ? ik::Vec3{std::min(person.boundsMin.x, w.x), std::min(person.boundsMin.y, w.y), std::min(person.boundsMin.z, w.z)} : w;
                    person.boundsMax = person.hasBounds ? ik::Vec3{std::max(person.boundsMax.x, w.x), std::max(person.boundsMax.y, w.y), std::max(person.boundsMax.z, w.z)} : w;
                    person.hasBounds = true;
                }
            }
        }
        return true;
    };
    for (auto const& [distance, pawn] : nearby) {
        Person person;
        person.pawn = pawn;
        person.distanceM = distance / engine::kUnitsPerMeter;
        ue3::Object* const mesh = player::Mesh(pawn);
        // Tier A first: the fitted shapes of the body and the head.
        if (gShapesFile && placeShapes(mesh, person)) {
            person.tier = 'A';
            ue3::Object* const head = gHeadMesh.Read<ue3::Object*>(pawn).value_or(nullptr);
            if (head != nullptr && head != mesh && ue3::runtime::Get().IsAlive(head)) {
                placeShapes(head, person);
            }
            gPeople.push_back(person);
            continue;
        }
        Body const* const body = mesh != nullptr ? BodyOf(mesh) : nullptr;
        if (body == nullptr || body->parts.empty()) {
            gPeople.push_back(person);
            continue;
        }
        person.parts = static_cast<int>(body->parts.size());
        std::span<engine::skeleton::BoneAtom> const bases = engine::skeleton::SpaceBases(mesh);
        if (static_cast<int>(bases.size()) != body->boneCount) {
            gPeople.push_back(person);  // not posed yet
            continue;
        }
        ik::Affine const toWorld = engine::skeleton::LocalToWorld(mesh);
        positions.resize(bases.size());
        for (std::size_t i = 0; i < bases.size(); ++i) {
            ik::Vec3 const local{bases[i].tx, bases[i].ty, bases[i].tz};
            positions[i] = ik::TransformPoint(worldToComponent, ik::TransformPoint(toWorld, local));
        }
        for (hc::BonePart const& part : body->parts) {
            if (auto const capsule = hc::CapsuleOf(part, positions, unitsPerMeterHere)) {
                request.contact.capsules.push_back(*capsule);
                ++person.capsules;
            }
        }
        gPeople.push_back(person);
    }
    // The world's shaped colliders (research/81 section 3.3, D7 (a)): a ladder's rungs and rails near the player, so the drawn
    // hand stops on the ladder as on a person (the controller untouched).
    if constexpr (engine::adapter::kLadders) {
        for (traversal::climb::WorldSegment const& seg : traversal::climb::WorldSegments()) {
            ik::Vec3 const a = ik::TransformPoint(worldToComponent, {seg.a.x, seg.a.y, seg.a.z});
            ik::Vec3 const b = ik::TransformPoint(worldToComponent, {seg.b.x, seg.b.y, seg.b.z});
            if (auto const capsule = hc::WorldCapsule(seg.rail ? hc::Part::Rail : hc::Part::Rung, a, b, unitsPerMeterHere)) {
                request.contact.capsules.push_back(*capsule);
            }
        }
    }
    gLastCapsules = static_cast<int>(request.contact.capsules.size());
    request.contact.handRadius = gSettings.handRadiusM * unitsPerMeterHere;
    request.contact.enabled = !request.contact.capsules.empty();
    gStatus = request.contact.enabled ? std::format("on: {} people near, {} capsules", gPeople.size(), gLastCapsules)
                                      : std::format("on: nobody within {:.1f} m", gSettings.rangeM);
    if constexpr (engine::adapter::kLadders) {
        auto const rungs = std::count_if(request.contact.capsules.begin(), request.contact.capsules.end(),
            [](hc::Capsule const& c) { return c.part == hc::Part::Rung || c.part == hc::Part::Rail; });
        if (rungs > 0) {
            gStatus += std::format(" ({} of a ladder's rungs and rails)", rungs);
        }
    }
}

namespace {

ik::Vec3 V(ue3::Vector v) {
    return {static_cast<double>(v.x), static_cast<double>(v.y), static_cast<double>(v.z)};
}

ue3::Vector U(ik::Vec3 v) {
    return {static_cast<float>(v.x), static_cast<float>(v.y), static_cast<float>(v.z)};
}

struct WallHit {
    ik::Vec3 at;
    ik::Vec3 normal;
    ue3::Object* actor = nullptr;
};

// The first surface of the world on the line from `from` to `to` (world), as `tracer`'s Actor.Trace with actors sees it: a crate
// or a door counts, a pawn is passed over (people are the capsules), and so are the player's own things (what `tracer` owns: the
// gun, the holstered weapons). Nullopt for a clear line, or one that began inside something (it answers its start: no surface).
std::optional<WallHit> TraceWall(ue3::Object* tracer, ik::Vec3 from, ik::Vec3 to) {
    ue3::Function* const fn = gTrace.Get();
    double const length = ik::Length(to - from);
    if (fn == nullptr || tracer == nullptr || !(length > 0.5)) {
        return std::nullopt;
    }
    ik::Vec3 const dir = (to - from) * (1.0 / length);
    ik::Vec3 start = from;
    ue3::Class* const pawnClass = gPawnClass.Get();
    for (int attempt = 0; attempt < 3; ++attempt) {
        ue3::Params p(ue3::runtime::Get(), fn);
        if (!p.Valid()) {
            return std::nullopt;
        }
        p.Set("TraceStart", U(start));
        p.Set("TraceEnd", U(to));
        p.SetBool("bTraceActors", true);
        ++gGun.traces;
        ++gGunPeriod.traces;
        if (!ue3::runtime::Call(tracer, fn, p)) {
            return std::nullopt;
        }
        ue3::Object* const actor = p.Return<ue3::Object*>().value_or(nullptr);
        if (actor == nullptr) {
            return std::nullopt;
        }
        std::optional<ue3::Vector> const hit = p.Get<ue3::Vector>("HitLocation");
        std::optional<ue3::Vector> const normal = p.Get<ue3::Vector>("HitNormal");
        if (!hit || !normal) {
            return std::nullopt;
        }
        ik::Vec3 const at = V(*hit);
        bool const pawn = pawnClass != nullptr && ue3::runtime::Get().IsA(actor, pawnClass);
        bool const own = actor == tracer || gOwner.Read<ue3::Object*>(actor).value_or(nullptr) == tracer;
        if (pawn || own) {
            ++(pawn ? gGunPeriod.pawnsPassed : gGunPeriod.ownPassed);
            // On past it (2 units beyond where the line met it).
            ik::Vec3 const next = at + dir * 2.0;
            if (ik::Dot(to - next, dir) <= 0.5) {
                return std::nullopt;
            }
            start = next;
            continue;
        }
        if (ik::Length(at - start) < 0.5) {
            ++gGunPeriod.insideStarts;
            return std::nullopt;
        }
        ik::Vec3 n = V(*normal);
        double const nl = ik::Length(n);
        if (!(nl > 0.5)) {
            return std::nullopt;
        }
        n = n * (1.0 / nl);
        if (ik::Dot(n, dir) > 0.0) {
            n = n * -1.0;  // a surface seen from behind: out toward where the line came from
        }
        return WallHit{at, n, actor};
    }
    return std::nullopt;
}

void LogWall(char const* which, WallHit const& hit, double cm) {
    if (gWallLogs >= 6) {
        return;
    }
    ++gWallLogs;
    log::Info("hand contact: the {} met {} ({:.1f} cm in; normal {:.2f} {:.2f} {:.2f})", which, ue3::runtime::FullName(hit.actor), cm,
        hit.normal.x, hit.normal.y, hit.normal.z);
}

} // namespace

void NoGun(char const* why) {
    gGun.inRequest = false;
    gGun.traces = 0;
    gGun.walls = 0;
    gGun.status = why;
}

void FillGun(engine::bone_pose::Request& request, ue3::Object* playerPawn, HeldGun const& held, ik::Affine const& componentToWorld,
    ik::Affine const& worldToComponent, bool firstPerson) {
    RefreshSettings();
    gGun.inRequest = false;
    gGun.traces = 0;
    gGun.walls = 0;
    if (!gSettings.on || !gSettings.gun) {
        gGun.status = !gSettings.on ? "off (hand contact off)" : gGunOverride ? "off (mevr contact gun off)" : "off ([HandContact] gun = 0)";
        return;
    }
    if (!firstPerson || playerPawn == nullptr) {
        gGun.status = "standing by: not first person";
        return;
    }
    // The gun hand's goal: Shepard's right arm, or with the gun in the left hand (research/89, Request::mirror) his left one,
    // which then holds the rotation a right hand holding the gun there would have.
    engine::bone_pose::Arm const& arm = request.arms[request.mirror.enabled ? 0 : 1];
    if (arm.target != engine::bone_pose::Target::Component || !arm.hasRotation) {
        gGun.status = "standing by: the gun hand isn't aimed by its controller";
        return;
    }
    double const perWorld = ik::Length(ik::TransformDirection(worldToComponent, {1.0, 0.0, 0.0}));
    double const toComponent = perWorld > 1e-6 && std::isfinite(perWorld) ? perWorld : 1.0;
    double const unitsPerMeterHere = engine::kUnitsPerMeter * toComponent;
    double const radius = gSettings.gunRadiusM * unitsPerMeterHere;
    ik::Vec3 const barrel{held.barrel[0], held.barrel[1], held.barrel[2]};
    ik::Vec3 const muzzle{held.muzzle[0], held.muzzle[1], held.muzzle[2]};
    // Where the writer will put the gun before any contact: the goal with the sight's and the stance's shift (the kick aside).
    ik::Vec3 const wrist = arm.wrist + request.gunShift;
    std::optional<hc::Gun> const gun = hc::GunOnHand(wrist, arm.rotation, barrel, muzzle, held.handScale, radius, radius);
    if (!gun) {
        gGun.status = "standing by: the gun's grip doesn't put a muzzle ahead of the hand";
        return;
    }
    request.contact.gun = true;
    request.contact.gunBarrel = barrel;
    request.contact.gunMuzzle = muzzle;
    request.contact.gunRadius = radius;
    request.contact.otherHand = gSettings.otherHand;
    if (!(request.contact.handRadius > 0.0)) {
        request.contact.handRadius = gSettings.handRadiusM * unitsPerMeterHere;
    }
    request.contact.enabled = true;
    gGun.inRequest = true;
    ++gGunPeriod.ticks;
    if (!gSettings.walls) {
        gGun.status = gWallsOverride ? "on: people only (mevr contact walls off)" : "on: people only ([HandContact] walls = 0)";
        return;
    }
    // The walls: the arm's line from the shoulder to the hand, then the gun's from the hand along the bore past the muzzle (the
    // muzzle's rounded end). A surface on the arm's line holds off the palm and all of the gun; on the gun's, the gun from there on.
    ik::Vec3 const wristW = ik::TransformPoint(componentToWorld, wrist);
    ik::Vec3 const aW = ik::TransformPoint(componentToWorld, gun->a);
    ik::Vec3 const bW = ik::TransformPoint(componentToWorld, gun->b);
    ik::Vec3 const boreW = bW - aW;
    double const boreLength = ik::Length(boreW);
    auto const toComponentWall = [&](WallHit const& hit, bool palm, double gunFrom) {
        hc::Wall wall;
        wall.point = ik::TransformPoint(worldToComponent, hit.at);
        wall.normal = ik::Normalize(ik::TransformDirection(worldToComponent, hit.normal), {0.0, 0.0, 1.0});
        wall.palm = palm;
        wall.gunFrom = gunFrom;
        request.contact.walls.push_back(wall);
        ++gGun.walls;
    };
    bool armBlocked = false;
    if (held.shoulderValid) {
        ik::Vec3 const shoulderW = ik::TransformPoint(componentToWorld, {held.shoulder[0], held.shoulder[1], held.shoulder[2]});
        if (std::optional<WallHit> const hit = TraceWall(playerPawn, shoulderW, wristW)) {
            armBlocked = true;
            toComponentWall(*hit, true, 0.0);
            ++gGunPeriod.armWalls;
            LogWall("arm's line to the gun hand", *hit, ik::Length(wristW - hit->at) / engine::kUnitsPerMeter * 100.0);
        }
    }
    if (!armBlocked && boreLength > 1.0) {
        ik::Vec3 const end = bW + boreW * (gSettings.gunRadiusM * engine::kUnitsPerMeter / boreLength);
        if (std::optional<WallHit> const hit = TraceWall(playerPawn, wristW, end)) {
            double const along = std::clamp(ik::Dot(hit->at - aW, boreW) / (boreLength * boreLength), 0.0, 1.0);
            toComponentWall(*hit, false, along);
            ++gGunPeriod.gunWalls;
            LogWall("gun", *hit, ik::Length(end - hit->at) / engine::kUnitsPerMeter * 100.0);
        }
    }
    gGun.status = gGun.walls > 0 ? std::format("on: a wall in the gun's way ({} traces)", gGun.traces)
                                 : std::format("on: people and walls ({} traces, nothing in the way)", gGun.traces);
}

void FillWorld(engine::bone_pose::Request& request, ue3::Object* playerPawn, Shoulders const& shoulders, ik::Affine const& componentToWorld,
    ik::Affine const& worldToComponent, bool firstPerson) {
    RefreshSettings();
    gWorldReach = {};
    if (!gSettings.on || !gSettings.walls || !firstPerson || playerPawn == nullptr) {
        gWorldReach.status = !gSettings.on ? "off (hand contact off)" : !gSettings.walls ? "off (walls off)" : "standing by: not first person";
        return;
    }
    double const perWorld = ik::Length(ik::TransformDirection(worldToComponent, {1.0, 0.0, 0.0}));
    double const toComponent = perWorld > 1e-6 && std::isfinite(perWorld) ? perWorld : 1.0;
    double const unitsPerMeterHere = engine::kUnitsPerMeter * toComponent;
    if (!(request.contact.handRadius > 0.0)) {
        request.contact.handRadius = gSettings.handRadiusM * unitsPerMeterHere;
    }
    // From the shoulder through the wanted wrist and past it by the hand's radius and about a palm: what the hand is about to be in.
    double const beyondWorld = (gSettings.handRadiusM + 0.06) * engine::kUnitsPerMeter;
    for (int hand : {0, 1}) {
        if (hand == 1 && gGun.inRequest) {
            continue;  // the gun hand's arm line is FillGun's
        }
        int const bodyArm = request.mirror.enabled ? 1 - hand : hand;
        engine::bone_pose::Arm const& arm = request.arms[bodyArm];
        if (arm.target != engine::bone_pose::Target::Component || !shoulders.valid[bodyArm]) {
            continue;
        }
        ik::Vec3 const shoulderW = ik::TransformPoint(componentToWorld, {shoulders.at[bodyArm][0], shoulders.at[bodyArm][1], shoulders.at[bodyArm][2]});
        ik::Vec3 const wristW = ik::TransformPoint(componentToWorld, arm.wrist);
        double const reach = ik::Length(wristW - shoulderW);
        if (!(reach > 1.0) || !std::isfinite(reach)) {
            continue;
        }
        ik::Vec3 const endW = wristW + (wristW - shoulderW) * (beyondWorld / reach);
        ++gWorldReach.lines;
        if (std::optional<WallHit> const hit = TraceWall(playerPawn, shoulderW, endW)) {
            hc::Wall wall;
            wall.point = ik::TransformPoint(worldToComponent, hit->at);
            wall.normal = ik::Normalize(ik::TransformDirection(worldToComponent, hit->normal), {0.0, 0.0, 1.0});
            wall.palm = true;
            (hand == 0 ? request.contact.freeWalls : request.contact.walls).push_back(wall);
            request.contact.enabled = true;
            ++gWorldReach.walls[hand];
            LogWall(hand == 0 ? "the left hand's reach" : "the right hand's reach", *hit, ik::Length(endW - hit->at) / engine::kUnitsPerMeter * 100.0);
        }
    }
    gWorldReach.status = std::format("on: {} reach line(s), {} wall(s) on the left hand's and {} on the right's", gWorldReach.lines,
        gWorldReach.walls[0], gWorldReach.walls[1]);
}

void Tick(double /*deltaSeconds*/, Haptics const& haptics) {
    std::optional<engine::bone_pose::ContactSample> const sample = engine::bone_pose::LatestContact();
    std::uint64_t const now = GetTickCount64();
    for (int side : {0, 1}) {
        engine::bone_pose::ContactHand const hand = sample ? sample->hands[side] : engine::bone_pose::ContactHand{};
        bool const touching = hand.touching && gSettings.on;
        double const toMeters = hand.handRadius > 0.0 ? gSettings.handRadiusM / hand.handRadius : 0.0;
        if (touching) {
            Period& period = gPeriod[side];
            if (!gTouching[side]) {
                ++period.touches;
                ++gTotalTouches;
                period.gunTouches += hand.byGun ? 1 : 0;
                period.wallTouches += hand.part == hc::Part::Wall ? 1 : 0;
                period.onGun += hand.part == hc::Part::Gun ? 1 : 0;
            }
            period.deepestM = (std::max)(period.deepestM, hand.depth * toMeters);
            if (hand.moved * toMeters >= period.mostMovedM) {
                period.mostMovedM = hand.moved * toMeters;
                period.part = hand.part;
            }
        }
        if (gSettings.haptic) {
            double const amplitude = hc::PressAmplitude(hand.depth, hand.handRadius);
            if (touching && !gTouching[side]) {
                // The touch: a short click.
                if (haptics.pulseHz != nullptr) {
                    haptics.pulseHz(side, 0.025f, 0.55f, 180.0f);
                } else if (haptics.pulse != nullptr) {
                    haptics.pulse(side, 0.025f, 0.55f);
                }
                gLastPulseMs[side] = now;
            } else if (touching) {
                // Pressed: a hum, stronger the deeper the controller is in.
                if (haptics.continuous != nullptr) {
                    haptics.continuous(side, static_cast<float>(amplitude), 90.0f, 0.15f);
                    gContinuousOn[side] = true;
                } else if (haptics.pulse != nullptr && now - gLastPulseMs[side] >= 100) {
                    haptics.pulse(side, 0.04f, static_cast<float>(amplitude));
                    gLastPulseMs[side] = now;
                }
            } else if (gContinuousOn[side] && haptics.continuous != nullptr) {
                haptics.continuous(side, 0.0f, 90.0f, 0.0f);
                gContinuousOn[side] = false;
            }
        }
        gTouching[side] = touching;
    }
}

std::string Command(std::string const& args) {
    std::istringstream words(args);
    std::string verb;
    words >> verb;
    if (verb == "on" || verb == "off") {
        gOverride = verb == "on";
        gSettingsAtMs = 0;
        RefreshSettings();
        return std::format("hand contact {} (until auto or a reload)", verb);
    }
    if (verb == "auto") {
        gOverride.reset();
        gGunOverride.reset();
        gWallsOverride.reset();
        gOtherOverride.reset();
        gShapesOverride.reset();
        gSettingsAtMs = 0;
        RefreshSettings();
        return std::format("hand contact as [HandContact] says: {}, the gun {}, walls {}, the free hand at the gun {}, fitted shapes {}",
            gSettings.on ? "on" : "off", gSettings.gun ? "on" : "off", gSettings.walls ? "on" : "off", gSettings.otherHand ? "on" : "off",
            gSettings.shapes ? "on" : "off");
    }
    if (verb == "gun" || verb == "walls" || verb == "otherhand" || verb == "shapes") {
        std::string state;
        words >> state;
        std::optional<bool>& override = verb == "gun" ? gGunOverride : verb == "walls" ? gWallsOverride
            : verb == "shapes" ? gShapesOverride : gOtherOverride;
        if (state == "on" || state == "off") {
            override = state == "on";
        } else if (state == "auto") {
            override.reset();
        } else {
            return std::format("mevr contact {} on|off|auto", verb);
        }
        gSettingsAtMs = 0;
        RefreshSettings();
        return std::format("hand contact: {} {} ({})", verb, state, state == "auto" ? "as [HandContact] says" : "until auto or a reload");
    }
    if (verb.empty() || verb == "people" || verb == "status") {
        std::string out = "hand contact: " + gStatus + "\n  the gun: " + gGun.status + "\n  the world: " + gWorldReach.status;
        out += gShapesFile ? std::format("\n  fitted shapes: {} models, {} capsules in the file ({})", gShapesFile->MeshCount(),
                                 gShapesFile->ShapeCount(), gSettings.shapes ? "on" : "off")
                           : std::string(gSettings.shapes ? "\n  fitted shapes: no file (MEVR Setup builds contact-shapes.bin): bone capsules"
                                                          : "\n  fitted shapes: off: bone capsules");
        for (Person const& p : gPeople) {
            if (p.tier == 'A') {
                out += std::format("\n  {:#x} at {:.2f} m: tier A, the fitted shapes of {} component(s), {} capsules in reach",
                    reinterpret_cast<std::uintptr_t>(p.pawn), p.distanceM, p.shapeComponents, p.capsules);
                if (p.hasBounds) {
                    std::optional<ue3::Vector> const there = player::Location(p.pawn);
                    out += std::format("; their capsules span world x {:.0f}..{:.0f}, y {:.0f}..{:.0f}, z {:.0f}..{:.0f}; the pawn is at {}",
                        p.boundsMin.x, p.boundsMax.x, p.boundsMin.y, p.boundsMax.y, p.boundsMin.z, p.boundsMax.z,
                        there ? std::format("({:.0f}, {:.0f}, {:.0f})", there->x, there->y, there->z) : std::string("?"));
                }
            } else {
                out += std::format("\n  {:#x} at {:.2f} m: tier C, {} parts, {} capsules", reinterpret_cast<std::uintptr_t>(p.pawn), p.distanceM,
                    p.parts, p.capsules);
            }
        }
        if (auto const sample = engine::bone_pose::LatestContact()) {
            for (int side : {0, 1}) {
                auto const& h = sample->hands[side];
                double const toMeters = h.handRadius > 0.0 ? gSettings.handRadiusM / h.handRadius : 0.0;
                std::string where;
                if (h.hasPalm && gComponentToWorld) {
                    ik::Vec3 const w = ik::TransformPoint(*gComponentToWorld, h.palm);
                    where = std::format(" (palm at world {:.0f}, {:.0f}, {:.0f})", w.x, w.y, w.z);
                }
                out += std::format("\n  {} hand{}: {}", side == 0 ? "left" : "right", where,
                    h.touching ? std::format("{} the {} ({:.1f} cm in, the hand kept {:.1f} cm out)", h.byGun ? "its gun at" : "touching",
                                     hc::PartName(h.part), h.depth * toMeters * 100.0, h.moved * toMeters * 100.0)
                               : std::string("free"));
            }
            out += std::format("\n  the writer: {} capsules, {} walls, the gun {}", sample->capsules, sample->walls,
                sample->gun ? "on the right hand's goal" : "not in it");
        } else {
            out += "\n  the writer reported no contact step (arm IK not writing, or nobody nearby)";
        }
        return out;
    }
    return "mevr contact [on|off|auto|people | gun|walls|otherhand|shapes on|off|auto]";
}

std::array<double, 2> HeldOffM() {
    std::array<double, 2> out{};
    if (auto const sample = engine::bone_pose::LatestContact()) {
        for (int side : {0, 1}) {
            auto const& h = sample->hands[side];
            if (h.touching && h.handRadius > 0.0) out[side] = h.moved * gSettings.handRadiusM / h.handRadius;
        }
    }
    return out;
}

std::string StatusJson() {
    std::string out = std::format("{{\"on\": {}, \"status\": \"{}\", \"people\": {}, \"capsules\": {}, \"touching\": [{}, {}], \"touches\": {}",
        gSettings.on ? "true" : "false", gStatus, gPeople.size(), gLastCapsules, gTouching[0] ? "true" : "false",
        gTouching[1] ? "true" : "false", gTotalTouches);
    int tierA = 0, tierC = 0;
    for (Person const& p : gPeople) {
        (p.tier == 'A' ? tierA : tierC) += 1;
    }
    out += std::format(", \"shapes\": {{\"on\": {}, \"file\": {}, \"models\": {}, \"tierA\": {}, \"tierC\": {}}}", gSettings.shapes ? "true" : "false",
        gShapesFile ? "true" : "false", gShapesFile ? gShapesFile->MeshCount() : 0, tierA, tierC);
    out += std::format(", \"gun\": {{\"on\": {}, \"walls\": {}, \"otherHand\": {}, \"radiusM\": {:.3f}, \"inRequest\": {}, \"traces\": {}, "
                       "\"wallsFound\": {}, \"status\": \"{}\"}}",
        gSettings.gun ? "true" : "false", gSettings.walls ? "true" : "false", gSettings.otherHand ? "true" : "false", gSettings.gunRadiusM,
        gGun.inRequest ? "true" : "false", gGun.traces, gGun.walls, gGun.status);
    if (auto const sample = engine::bone_pose::LatestContact()) {
        out += std::format(", \"writer\": {{\"capsules\": {}, \"walls\": {}, \"gun\": {}}}", sample->capsules, sample->walls,
            sample->gun ? "true" : "false");
        out += ", \"hands\": [";
        for (int side : {0, 1}) {
            auto const& h = sample->hands[side];
            double const toMeters = h.handRadius > 0.0 ? gSettings.handRadiusM / h.handRadius : 0.0;
            out += std::format("{}{{\"touching\": {}, \"depthM\": {:.3f}, \"movedM\": {:.3f}, \"part\": \"{}\", \"byGun\": {}}}",
                side == 0 ? "" : ", ", h.touching ? "true" : "false", h.depth * toMeters, h.moved * toMeters, hc::PartName(h.part),
                h.byGun ? "true" : "false");
        }
        out += "]";
    }
    out += "}";
    return out;
}

void LogStats() {
    std::string hands;
    for (int side : {0, 1}) {
        Period const& p = gPeriod[side];
        hands += std::format("; {} hand {} touch(es)", side == 0 ? "left" : "right", p.touches);
        if (p.touches > 0) {
            hands += std::format(" (deepest {:.1f} cm, held off up to {:.1f} cm at the {}", p.deepestM * 100.0, p.mostMovedM * 100.0,
                hc::PartName(p.part));
            if (p.gunTouches > 0 || p.wallTouches > 0) {
                hands += std::format("; {} by the gun, {} at a wall", p.gunTouches, p.wallTouches);
            }
            if (p.onGun > 0) {
                hands += std::format("; {} on the gun", p.onGun);
            }
            hands += ")";
        }
    }
    GunPeriod const& g = gGunPeriod;
    std::string const gun = g.ticks > 0
        ? std::format("; the gun: in {} ticks, {} traces, walls on the arm's line {} and the gun's {}, {} began inside, {} pawns and {} of "
                      "the player's own passed over",
              g.ticks, g.traces, g.armWalls, g.gunWalls, g.insideStarts, g.pawnsPassed, g.ownPassed)
        : "; the gun: " + gGun.status;
    log::Info("    hand contact: {}{}{}", gStatus, hands, gun);
    gPeriod = {};
    gGunPeriod = {};
}

void Shutdown() {
    gBodies.clear();
    gBodiesWorld = nullptr;
    gPeople.clear();
    gShapesFile.reset();
}

} // namespace mevr::game::hand_contact
