// SPDX-License-Identifier: MIT
// One development capture per arm. Read at tick entry, before this frame's placement.
struct DirectorObserver {
    bool armed{}, world{};
    std::uint64_t start{}, next{};
    int frames{}, entry{-1};
    std::string scene;
} gObserver;

void EndObservation(char const* reason) {
    if (gObserver.frames)
        log::Info("director end: {} {}", gObserver.frames, reason);
    gObserver = {};
}

void ObserveDirector(ue3::Object* controller, bool conversationMode) {
    auto& o = gObserver;
    if (WorldWanted() != o.world || (!o.world && (gC.on || gM.on)) || gCutProbe != CutProbe::Off)
        return EndObservation("contaminated");
    if (!conversationMode) {
        if (o.frames) EndObservation(controller ? "exit" : "lost");
        return;
    }
    auto* const conversation = LiveConversation(controller);
    auto* const data = conversation ? ConversationData(conversation) : nullptr;
    if (!data || !gShepardPawn) {
        if (o.frames) EndObservation("lost");
        return;
    }
    auto const now = GetTickCount64();
    int const entry = gEntryNow.Read<std::int32_t>(conversation).value_or(-1);
    if (now < o.next && entry == o.entry) return;
    auto const name = ue3::runtime::FullName(data);
    if (!o.frames) {
        o.start = now;
        o.scene = name;
#if defined(MEVR_GAME_LE2)
        constexpr auto game = "LE2";
#else
        constexpr auto game = "LE3";
#endif
        log::Info("director observer: conversation 1 ({}) begins: {} {}", name, o.world ? "world" : "cinema", game);
        // Use the same last on-foot snapshot as the live placement decision. Never infer
        // starting positions from the later return or from the navigation destination.
        if (o.world && gFoot.valid) {
            std::string squad;
            for (auto const& m : gFootSquad) {
                if (!ue3::runtime::IsAlive(m.pawn)) continue;
                squad += std::format("{}{{\"tag\":\"{}\",\"at\":{},\"party\":{}}}", squad.empty() ? "" : ",",
                    JsonText(ActorTag(m.pawn)), P3(V(m.at)), PartyTag(LowerTag(m.pawn)));
            }
            log::Info("director foot: {{\"player\":{},\"eyes\":{},\"playerAgeMs\":{},\"ageMs\":{},\"squad\":[{}]}}",
                      P3(V(gFoot.pawn)), gFootPov.valid ? P3(V(gFootPov.location)) : "null",
                      now - gFoot.ms, now - gFootSquadMs, squad);
        }
    }
    if (name != o.scene || o.frames >= 6000) return EndObservation("interrupted");
    o.entry = entry;
    o.next = now + 100;
    auto id = [](ue3::Object* actor) { return actor ? ue3::runtime::Get().IndexOf(actor) : -1; };
    auto people = Speakers(conversation, ConversationPlayer(conversation));
    if (std::find(people.begin(), people.end(), gShepardPawn) == people.end()) people.push_back(gShepardPawn);
    std::string cast;
    for (auto* actor : people) {
        if (!actor || !ue3::runtime::IsAlive(actor) || (actor != gShepardPawn && !IsPerson(actor))) continue;
        auto const at = player::Location(actor);
        auto const rot = player::Rotation(actor);
        if (!at || !rot) continue;
        auto* const mesh = PersonMesh(actor);
        auto const [pelvis, head] = MotionBones(mesh);
        std::string hip = "null", skull = "null";
        if (mesh) {
            auto const bases = engine::skeleton::SpaceBases(mesh);
            auto bone = [&](int i) -> std::string {
                if (i < 0 || static_cast<std::size_t>(i) >= bases.size()) return "null";
                auto const& b = bases[static_cast<std::size_t>(i)];
                return P3({b.tx, b.ty, b.tz});
            };
            hip = bone(pelvis);
            skull = bone(head);
        }
        auto const pose = HeadPoseOf(actor);
        auto const look = actor == gShepardPawn ? LookNow{} : LookOf(actor);
        // Same head-bone axis as the stance audit. Preserve direction precision
        // in both modes. This is a proxy for the face, not the pupils.
        std::string forward = "null";
        if (pose) {
            auto const& v = pose->axis[kFaceAxis];
            if (std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z) && std::hypot(v.x,v.y,v.z)>0.0)
                forward = std::format("[{:.6f},{:.6f},{:.6f}]",v.x,v.y,v.z);
        }
        cast += std::format("{}{{\"id\":{},\"tag\":\"{}\",\"at\":{},\"yaw\":{:.3f},\"pelvis\":{},\"head\":{},"
            "\"worldHead\":{},\"hidden\":{},\"look\":{},\"aim\":{},\"faceForward\":{},\"lookRank\":{}}}", cast.empty() ? "" : ",", id(actor),
            actor == gShepardPawn ? "player" : JsonText(ActorTag(actor)), P3(V(*at)), YawDeg(*rot), hip, skull,
            pose ? P3(pose->at) : "null", gActorHiddenRead.ReadBool(actor).value_or(false), look.known ? id(look.target) : -1,
            look.aim ? P3(V(*look.aim)) : "null", forward, look.known ? std::to_string(look.rank) : "null");
    }
    auto* const camera = player::Camera(controller);
    auto const pov = camera ? player::CameraPov(camera) : std::nullopt;
    std::string view = "null";
    if (pov && pov->location && pov->rotation && pov->fov)
        view = std::format("{{\"at\":{},\"rotator\":[{},{},{}],\"fov\":{}}}", P3(V(*pov->location)),
            pov->rotation->pitch, pov->rotation->yaw, pov->rotation->roll, *pov->fov);
    bool const held = gC.on && gC.placed && !gC.skipped;
    // At tick entry these are the last drawn eyes. Never substitute camera
    // position or carry a previous conversation's player view into cinema.
    auto const eyes = o.world && held && gDrawnEyes ? P3(*gDrawnEyes) : "null";
    log::Info("director sample: {{\"frame\":{},\"ms\":{},\"entry\":{},\"held\":{},\"eyes\":{},\"source\":{},\"speaker\":{},"
        "\"listener\":{},\"owner\":{},\"camera\":{},\"people\":[{}]}}", o.frames++, now - o.start, entry,
        held, eyes, WorldWanted() && gSourceOn, id(gSpeakerNow.Read<ue3::Object*>(conversation).value_or(nullptr)),
        id(gListenerNow.Read<ue3::Object*>(conversation).value_or(nullptr)), id(gOwner.Read<ue3::Object*>(conversation).value_or(nullptr)), view, cast);
}
