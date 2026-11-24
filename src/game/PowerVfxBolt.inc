// SPDX-License-Identifier: MIT
// The power VFX's bolt feed (game/PowerVfx.hpp "The bolt"; research/86 section 10.7; core/vr/VfxBolt). Included in
// game/PowerVfx.cpp's anonymous namespace: it shares the drawn hand (DrawnLeftHand), the caster's clock (WorldSeconds,
// gTimeDilation) and the settings.

ue3::FieldRef gBoltHidden{"Engine.Actor", "bHidden", ue3::kEveryGame};

struct BoltRun {
    bool active = false;
    bool test = false;               // `mevr vfx bolt`: no power, straight ahead
    std::uint32_t serial = 0;
    kit::bolt::Kind kind = kit::bolt::Kind::Throw;
    float holdS = 0.0f;
    std::string power;
    ue3::Kept target;                // the locked actor (its centre followed each tick)
    engine::UnrealVector at{};       // the world point it was cast at (a place, or the target's chest then)
    engine::UnrealVector from{};     // where it leaves when no drawn hand is known (world)
    double clockS = 0.0;             // the caster's clock since the cast (game time times its dilation)
    double lastWorldS = -1.0;
    float releaseS = 0.30f;
    float speedMS = 40.0f;
    float impactS = -1.0f;
    float waitProjectileS = 0.0f;    // the sequels: the charge holds in the palm for the game's projectile this long
    ue3::Kept projectile;
    bool projectileSeen = false;
    bool projectileGone = false;
    engine::UnrealVector projectileLast{};
    double holdAt = -1.0;            // the test's held moment ...
    double holdUntilS = 0.0;         // ... until then (real time)
    std::uint32_t sent = 0;
    double lastSentClock = -1.0;
};
std::array<BoltRun, 2> gBoltRuns;
std::uint32_t gBoltSerial = 0;
std::uint64_t gBoltCasts = 0, gBoltStarted = 0, gBoltProjectiles = 0, gBoltNoKind = 0;
std::string gLastBolt = "none";

// What the left palm is now: the drawn hand's (wrist, along the fingers, a little out of the palm: where EvaluateHand puts its
// light), else the left controller's grip (+X out of the left palm), else `fallback` with the palm toward `toward`.
bool PalmNow(engine::TrackingFrame const& frame, XrVector3f fallback, XrVector3f toward, XrVector3f& centre, XrVector3f& out) {
    XrVector3f wrist{}, elbow{}, fingers{0.0f, 0.0f, -1.0f}, palm{0.0f, 1.0f, 0.0f};
    int const bones = DrawnLeftHand(frame, wrist, elbow, fingers, palm);
    if (bones == 2) {
        centre = {wrist.x + fingers.x * 0.075f + palm.x * 0.025f, wrist.y + fingers.y * 0.075f + palm.y * 0.025f,
                  wrist.z + fingers.z * 0.075f + palm.z * 0.025f};
        out = palm;
        return true;
    }
    vr::controllers::State const controllers = vr::controllers::Latest();
    if (controllers.active && controllers.left.gripValid) {
        XrQuaternionf const q = controllers.left.grip.orientation;
        XrVector3f const f = RotateBy(q, {0.0f, 0.0f, -1.0f});
        XrVector3f const p = RotateBy(q, {1.0f, 0.0f, 0.0f});
        XrVector3f const g = controllers.left.grip.position;
        centre = {g.x + f.x * 0.03f + p.x * 0.03f, g.y + f.y * 0.03f + p.y * 0.03f, g.z + f.z * 0.03f + p.z * 0.03f};
        out = p;
        return true;
    }
    if (bones == 1) {
        XrVector3f const d{wrist.x - elbow.x, wrist.y - elbow.y, wrist.z - elbow.z};
        float const l = std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
        if (l > 0.05f) {
            centre = {wrist.x + d.x / l * 0.08f, wrist.y + d.y / l * 0.08f, wrist.z + d.z / l * 0.08f};
            out = toward;
            return true;
        }
    }
    centre = fallback;
    out = toward;
    return true;
}

// The run's target now (world): the locked actor's centre while it lives, else where it was cast at.
engine::UnrealVector BoltTargetWorld(BoltRun& run) {
    if (ue3::Object* const actor = run.target.Live()) {
        if (auto const at = player::Location(actor)) {
            return {at->x, at->y, at->z};
        }
    }
    return run.at;
}

// Each game's projectile (FindProjectile): ME1 flies none (ours is it); the sequels' are looked for until seen.
ue3::Object* FindBoltProjectile(BoltRun const& run);

void SendBolt(Link const& link, BoltRun& run, bool active) {
    if (link.publishBolt == nullptr) {
        return;
    }
    kit::bolt::Event e;
    e.serial = run.serial;
    e.kind = static_cast<std::uint8_t>(run.kind);
    e.active = active ? 1 : 0;
    if (active) {
        std::optional<engine::TrackingFrame> const frame = view_anchor::Current();
        if (!frame) {
            return;  // no view this tick: the host's event goes stale and it draws nothing
        }
        engine::UnrealVector const target = BoltTargetWorld(run);
        e.target = engine::ToTracking(*frame, target);
        XrVector3f const fallback = engine::ToTracking(*frame, run.from);
        XrVector3f toward{e.target.x - fallback.x, e.target.y - fallback.y, e.target.z - fallback.z};
        float const tl = std::sqrt(toward.x * toward.x + toward.y * toward.y + toward.z * toward.z);
        toward = tl > 1e-4f ? XrVector3f{toward.x / tl, toward.y / tl, toward.z / tl} : XrVector3f{0.0f, 0.0f, -1.0f};
        PalmNow(*frame, fallback, toward, e.palm, e.palmOut);
        e.gameSeconds = static_cast<float>(run.clockS);
        e.running = run.clockS != run.lastSentClock ? 1 : 0;
        e.releaseS = run.releaseS;
        e.speedMS = run.speedMS;
        e.impactS = run.impactS;
        e.holdS = run.holdS;
        if (ue3::Object* const projectile = run.projectile.Live(); projectile != nullptr && !run.projectileGone) {
            if (auto const p = player::Location(projectile)) {
                e.haveProjectile = 1;
                e.projectile = engine::ToTracking(*frame, {p->x, p->y, p->z});
            }
        }
    }
    link.publishBolt(&e);
    ++run.sent;
    run.lastSentClock = run.clockS;
}

void EndBolt(Link const& link, BoltRun& run, char const* why) {
    if (!run.active) {
        return;
    }
    SendBolt(link, run, false);
    log::Info("power vfx: bolt {} ({}, {}) ended at {:.2f} s ({}; {} events{})", run.serial, run.power, kit::bolt::Name(run.kind), run.clockS,
        why, run.sent, run.projectileSeen ? std::format(", rode the game's projectile from {:.2f} s", run.releaseS) : std::string());
    run = {};
}

void TickBolts(Link const& link) {
    for (BoltRun& run : gBoltRuns) {
        if (!run.active) {
            continue;
        }
        double const now = NowS();
        if (run.holdAt >= 0.0) {
            if (now > run.holdUntilS) {
                EndBolt(link, run, "the held test's end");
                continue;
            }
            run.clockS = run.holdAt;
            SendBolt(link, run, true);
            run.lastSentClock = -1.0;  // held: the host keeps the moment ("running" stays 1 so it isn't frozen in a pause's look)
            continue;
        }
        ue3::Object* const pawn = player::Pawn(player::Controller());
        if (pawn == nullptr) {
            EndBolt(link, run, "no player pawn");
            continue;
        }
        // The caster's clock: the world's time (stopped by a pause) times the pawn's own dilation; real time where it can't be read.
        std::optional<double> const world = WorldSeconds(pawn);
        if (world && run.lastWorldS >= 0.0) {
            double const d = std::clamp(*world - run.lastWorldS, 0.0, 0.25);
            run.clockS += d * static_cast<double>(gTimeDilation.Read<float>(pawn).value_or(1.0f));
        } else if (!world) {
            run.clockS += 1.0 / 60.0;
        }
        if (world) {
            run.lastWorldS = *world;
        }
        // The sequels' projectile: looked for until seen, followed while it flies; its end is the hit.
        if (run.waitProjectileS > 0.0f && !run.projectileSeen) {
            if (ue3::Object* const found = FindBoltProjectile(run)) {
                run.projectile = ue3::Kept(found);
                run.projectileSeen = true;
                run.releaseS = static_cast<float>(run.clockS);
                ++gBoltProjectiles;
                log::Info("power vfx: bolt {} ({}): the game's projectile {} seen {:.2f} s after the cast", run.serial, run.power,
                    ClassNameOf(found), run.clockS);
            } else if (run.clockS < run.waitProjectileS) {
                run.releaseS = static_cast<float>(run.clockS) + 0.05f;  // still charging in the palm
            } else if (run.impactS < 0.0f && run.releaseS > static_cast<float>(run.clockS)) {
                run.releaseS = static_cast<float>(run.clockS);  // none came: ours flies alone from now
                log::Info("power vfx: bolt {} ({}): no projectile of the game's seen in {:.2f} s: ours flies alone", run.serial, run.power,
                    run.waitProjectileS);
            }
        } else if (run.projectileSeen && !run.projectileGone) {
            ue3::Object* const p = run.projectile.Live();
            bool hidden = false;
            if (p != nullptr) {
                if (auto const at = player::Location(p)) {
                    run.projectileLast = {at->x, at->y, at->z};
                }
                hidden = gBoltHidden.ReadBool(p).value_or(false);
            }
            if (p == nullptr || hidden) {
                run.projectileGone = true;
                run.impactS = static_cast<float>(run.clockS);
                if (run.target.Live() == nullptr) {
                    run.at = run.projectileLast;  // a place: the hit is where the projectile ended
                }
                log::Info("power vfx: bolt {} ({}): the game's projectile ended {:.2f} s after the cast (the hit)", run.serial, run.power,
                    run.clockS);
            }
        }
        kit::bolt::Event probe;
        probe.kind = static_cast<std::uint8_t>(run.kind);
        probe.releaseS = run.releaseS;
        probe.speedMS = run.speedMS;
        probe.impactS = run.impactS;
        probe.holdS = run.holdS;
        if (auto const frame = view_anchor::Current()) {
            probe.palm = engine::ToTracking(*frame, run.from);
            probe.target = engine::ToTracking(*frame, BoltTargetWorld(run));
        }
        if (run.clockS > static_cast<double>(kit::bolt::TimelineOf(probe).end) + 0.1 &&
            (run.waitProjectileS <= 0.0f || run.projectileGone || run.clockS > run.waitProjectileS + 3.0)) {
            EndBolt(link, run, "its end");
            continue;
        }
        if (run.clockS > 12.0) {
            EndBolt(link, run, "too long");
            continue;
        }
        SendBolt(link, run, true);
    }
}

BoltRun* NewBoltRun() {
    BoltRun* pick = nullptr;
    for (BoltRun& run : gBoltRuns) {
        if (!run.active) {
            pick = &run;
            break;
        }
    }
    if (pick == nullptr) {
        pick = gBoltRuns[0].clockS >= gBoltRuns[1].clockS ? &gBoltRuns[0] : &gBoltRuns[1];
    }
    *pick = {};
    pick->active = true;
    pick->serial = ++gBoltSerial;
    ++gBoltStarted;
    return pick;
}

// The game's projectile for a run: ME1 has none; the sequels' adapters below.
ue3::Object* FindBoltProjectile(BoltRun const&) {
    return nullptr;
}
