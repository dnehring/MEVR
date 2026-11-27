// SPDX-License-Identifier: MIT
// ME1's adapter of the one traversal system (research/81 section 3.4, D10 (a), T57; included by game/Traversal.cpp on LE1 only).
// ME1 has no ladders and no vault: its whole-body move is the mount and the fall (491 BioMountFallVolumes in 36 packages: Feros,
// the finale's climb, the uncharted worlds' bases, Ilos). A tap of A inside a volume runs SFXGameModeDefault.TryFallOrClimb,
// which acquires the pawn's behaviour's native active BioActiveMount (onto a ledge) or BioActiveFall (off one). The game owns the
// move entirely: its input (A, as today), the ledge, the animation, the end. This adapter only OBSERVES it, so that:
//   - traversal::Moving() / FloorMoving() say a move runs: the floor lock holds the pawn's floor through the move
//     (PawnSample::traversalMove, vr::floor_lock::MoveHold), the base body rides it (body_base::TraversalBody), and the features
//     that wait out a move (melee gestures, the physical crouch) wait;
//   - the cue shows "Climb up" or "Drop down" in front of Shepard while the game would take one (BioPawn.m_bNearMountLocation,
//     m_bBioFarFallAvailable out of the combat stance), on foot in VR with [Traversal] cue on;
//   - each move is logged with how long it took and how far it moved the pawn (`traversal LE1:`), for the [verify]s of research/81
//     section 5 (what a mount plays, how far it moves the pawn).
// No input is added and nothing is written into the game. [verify] in the game: the active is the behaviour's modal one
// (m_oCurrentModalActive, as BioPawnBehavior.CanPlayDeathAnimation reads BioActiveMount there), the cue's place.
namespace le1 {

ue3::FieldRef gBehavior{"SFXGame.BioPawn", "m_oBehavior", ue3::kEveryGame};
ue3::FieldRef gModalActive{"SFXGame.BioPawnBehavior", "m_oCurrentModalActive", ue3::kEveryGame};
// ME1 declares the mount's facts on Engine.Pawn: the flags, and where the native test found the ledge (m_vBioMountLocation).
ue3::FieldRef gNearMount{"Engine.Pawn", "m_bNearMountLocation", ue3::kEveryGame};
ue3::FieldRef gFarFall{"Engine.Pawn", "m_bBioFarFallAvailable", ue3::kEveryGame};
ue3::FieldRef gMountLocation{"Engine.Pawn", "m_vBioMountLocation", ue3::kEveryGame};
ue3::ClassRef gMountClass{"SFXGame.BioActiveMount", ue3::kEveryGame};
ue3::ClassRef gFallClass{"SFXGame.BioActiveFall", ue3::kEveryGame};

bool gStarted = false;
tv::Kind gKind = tv::Kind::None;     // the move running
tv::Kind gLastKind = tv::Kind::None;
double gBeganAt = 0.0, gEndedAt = -10.0;
double gStartZ = 0.0, gTopRise = 0.0;
ue3::Vector gStartAt{};
unsigned gMoves = 0;
std::string gLast;
std::string gNote = "LE1 traversal off";

double NowS() {
    return static_cast<double>(GetTickCount64()) * 0.001;
}

bool TryStartup() {
    if (gStarted) return true;
    if (!ue3::runtime::Up()) return false;
    bool const ok = gBehavior.Get() != nullptr && gModalActive.Get() != nullptr && gMountClass.Get() != nullptr && gFallClass.Get() != nullptr;
    if (!ok) {
        log::Warn("traversal LE1: the mount and fall can't be observed (BioPawn.m_oBehavior {}, BioPawnBehavior.m_oCurrentModalActive {}, "
                  "BioActiveMount {}, BioActiveFall {}): standing down",
            gBehavior.Get() ? "found" : "missing", gModalActive.Get() ? "found" : "missing", gMountClass.Get() ? "found" : "missing",
            gFallClass.Get() ? "found" : "missing");
        return false;
    }
    gStarted = true;
    gNote = "observing the mount and fall";
    log::Info("traversal LE1: observing the game's mount and fall (BioActiveMount, BioActiveFall) for the floor lock, the base body and "
              "the cue; nothing is asked of the game");
    return true;
}

ue3::Object* Live(ue3::Object* object) {
    return ue3::runtime::IsAlive(object) ? object : nullptr;
}

void Tick(Link const& link, tv::Settings const& settings) {
    tv::Cue cue;
    if (!gStarted || !ue3::runtime::Up()) {
        return;
    }
    ue3::Object* const pc = player::Controller();
    ue3::Object* const pawn = pc != nullptr ? Live(player::BioPawn(pc)) : nullptr;
    ue3::Object* const behavior = pawn != nullptr ? Live(gBehavior.Read<ue3::Object*>(pawn).value_or(nullptr)) : nullptr;
    ue3::Object* const active = behavior != nullptr ? Live(gModalActive.Read<ue3::Object*>(behavior).value_or(nullptr)) : nullptr;
    tv::Kind const kind = active == nullptr ? tv::Kind::None
        : ue3::IsA(active, gMountClass)     ? tv::Kind::MountUp
        : ue3::IsA(active, gFallClass)      ? tv::Kind::DropDown
                                            : tv::Kind::None;
    double const now = NowS();
    std::optional<ue3::Vector> const at = pawn != nullptr ? player::Location(pawn) : std::nullopt;
    if (kind != tv::Kind::None && gKind == tv::Kind::None) {
        gKind = kind;
        gBeganAt = now;
        gStartAt = at.value_or(ue3::Vector{});
        gStartZ = at ? at->z : 0.0;
        gTopRise = 0.0;
        gNote = std::string("the game's ") + tv::Name(kind) + " runs";
        log::Info("traversal LE1: the game's {} began ({}) at ({:.0f}, {:.0f}, {:.0f})", tv::Name(kind), ue3::runtime::FullName(active),
            gStartAt.x, gStartAt.y, gStartAt.z);
    }
    if (gKind != tv::Kind::None && at) {
        gTopRise = (std::max)(gTopRise, std::abs(static_cast<double>(at->z) - gStartZ));
    }
    if (gKind != tv::Kind::None && kind != gKind) {
        ++gMoves;
        double const dz = at ? (static_cast<double>(at->z) - gStartZ) / 100.0 : 0.0;
        double const flat = at ? std::hypot(static_cast<double>(at->x - gStartAt.x), static_cast<double>(at->y - gStartAt.y)) / 100.0 : 0.0;
        gLast = std::format("{} in {:.2f} s: {:+.2f} m up, {:.2f} m across (at most {:.2f} m from the start's height)", tv::Name(gKind),
            now - gBeganAt, dz, flat, gTopRise / 100.0);
        log::Info("traversal LE1: the game's {}", gLast);
        gLastKind = gKind;
        gKind = tv::Kind::None;
        gEndedAt = now;
        gNote = "observing the mount and fall";
    }
    // The cue: where A would climb or drop, ahead of Shepard at chest height.
    bool const nearMount = pawn != nullptr && gNearMount.ReadBool(pawn).value_or(false);
    bool const farFall = pawn != nullptr && gFarFall.ReadBool(pawn).value_or(false);
    bool const onFoot = pc != nullptr && player::GameMode(pc).value_or(255) == 0;
    if (settings.enabled && settings.cue && link.headTrackedView && !link.menuOpen && !link.authoredSeated && onFoot && gKind == tv::Kind::None &&
        (nearMount || farFall) && at) {
        std::optional<ue3::Rotator> const rotation = player::Rotation(pawn);
        auto const frame = view_anchor::Current();
        if (rotation && frame) {
            double const yaw = static_cast<double>(rotation->yaw) * 2.0 * 3.14159265358979 / 65536.0;
            double const ahead = nearMount ? 70.0 : 90.0;
            double const up = nearMount ? 60.0 : -40.0;
            engine::UnrealVector point{at->x + std::cos(yaw) * ahead, at->y + std::sin(yaw) * ahead, at->z + up};
            // The ledge the native test found, when it is set and near (within 3 m): the label just over it.
            if (nearMount) {
                if (auto const ledge = gMountLocation.Read<ue3::Vector>(pawn);
                    ledge && (ledge->x != 0.0f || ledge->y != 0.0f || ledge->z != 0.0f) &&
                    std::hypot(static_cast<double>(ledge->x - at->x), static_cast<double>(ledge->y - at->y)) < 300.0) {
                    point = {ledge->x, ledge->y, ledge->z + 30.0};
                }
            }
            cue.visible = true;
            cue.kind = nearMount ? tv::Kind::MountUp : tv::Kind::DropDown;
            cue.position = engine::ToTracking(*frame, point);
            cue.heightDeg = settings.cueHeightDeg;
            cue.serial = nearMount ? 1u : 2u;
        }
    }
    tv::Publish(cue);
    if (link.setCue != nullptr) {
        link.setCue(&cue);
    }
}

bool Moving() {
    return gKind != tv::Kind::None;
}

std::string StatusJson() {
    namespace json = vr::test_request;
    return std::format("{{\"adapter\":\"LE1\",\"started\":{},\"moving\":{},\"kind\":{},\"moves\":{},\"last\":{},\"lastKind\":{},\"note\":{}}}",
        gStarted ? "true" : "false", Moving() ? "true" : "false", json::JsonString(tv::Name(gKind)), gMoves, json::JsonString(gLast),
        json::JsonString(tv::Name(gLastKind)), json::JsonString(gNote));
}

void Shutdown(Link const& link) {
    if (gStarted && link.setCue != nullptr) {
        tv::Cue cue;
        link.setCue(&cue);
    }
    gStarted = false;
    gKind = gLastKind = tv::Kind::None;
    gMoves = 0;
    gLast.clear();
    gNote = "LE1 traversal off";
}

} // namespace le1
