// SPDX-License-Identifier: MIT
// Offline tests for conversations in the world (research/59, core/vr/ConversationWorld): the setting's words, the conversation
// movie's subtitle and wheel bands on the HUD frame, the subtitle's place under a face, the place following the head bone's jumps, and
// the host's latest state.

#include "core/vr/ConversationWorld.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <limits>
#include <span>
#include <string_view>
#include <tuple>

namespace {

int gFailures = 0;

void Check(bool ok, char const* what, int line) {
    if (!ok) {
        std::printf("FAIL tests/ConversationWorldTests.cpp line %d: %s\n", line, what);
        ++gFailures;
    }
}
#define CHECK(expr) Check((expr), #expr, __LINE__)

namespace cw = mevr::vr::conversation_world;

bool Close(double a, double b, double tolerance = 1e-3) {
    return std::abs(a - b) <= tolerance;
}

void TestParseMode() {
    CHECK(cw::ParseMode("world", cw::Mode::Vr) == cw::Mode::World);
    CHECK(cw::ParseMode(" World ", cw::Mode::Vr) == cw::Mode::World);
    CHECK(cw::ParseMode("2", cw::Mode::Vr) == cw::Mode::World);
    CHECK(cw::ParseMode("1", cw::Mode::Vr) == cw::Mode::Screen);
    CHECK(cw::ParseMode("screen", cw::Mode::Vr) == cw::Mode::Screen);
    CHECK(cw::ParseMode("0", cw::Mode::Screen) == cw::Mode::Vr);
    CHECK(cw::ParseMode("vr", cw::Mode::Screen) == cw::Mode::Vr);
    CHECK(cw::ParseMode("", cw::Mode::Screen) == cw::Mode::Screen);        // missing: the fallback
    CHECK(cw::ParseMode("sideways", cw::Mode::Vr) == cw::Mode::Vr);        // unknown: the fallback
    CHECK(cw::ParseMode(nullptr, cw::Mode::World) == cw::Mode::World);
    CHECK(std::string_view(cw::Name(cw::Mode::World)) == "world");
}

void TestArrangement() {
    // From the player at the origin facing +X (yaw 0): in view within 60 degrees and 1.2 to 6 m (120 to 600 units).
    cw::Vec3 const player{0.0, 0.0, 100.0};
    CHECK(cw::InView(player, 0.0, {250.0, 0.0, 100.0}, 60.0, 120.0, 600.0));
    CHECK(cw::InView(player, 0.0, {200.0, 200.0, 100.0}, 60.0, 120.0, 600.0));     // 45 degrees left
    CHECK(!cw::InView(player, 0.0, {100.0, 300.0, 100.0}, 60.0, 120.0, 600.0));    // 72 degrees: out of the cone
    CHECK(!cw::InView(player, 0.0, {-250.0, 0.0, 100.0}, 60.0, 120.0, 600.0));     // behind
    CHECK(!cw::InView(player, 0.0, {80.0, 0.0, 100.0}, 60.0, 120.0, 600.0));       // too close
    CHECK(!cw::InView(player, 0.0, {700.0, 0.0, 100.0}, 60.0, 120.0, 600.0));      // too far
    CHECK(cw::InView(player, 170.0, {-250.0, 60.0, 100.0}, 60.0, 120.0, 600.0));   // the wrap at 180
    // Seats: around the owner's bearing (here +X), 25 degrees apart, right (negative yaw) then left, on a 2.5 m arc, facing the player.
    std::vector<cw::ArcSeat> const seats = cw::ArcSeats(player, {300.0, 0.0, 100.0}, 3, 250.0, 25.0, 60.0);
    CHECK(seats.size() == 3);
    CHECK(Close(std::hypot(seats[0].at.x, seats[0].at.y), 250.0, 1e-6) && seats[0].at.z == 100.0);
    CHECK(seats[0].at.y < 0.0 && seats[1].at.y > 0.0 && seats[2].at.y < seats[0].at.y);   // right, left, further right
    CHECK(Close(std::atan2(seats[0].at.y, seats[0].at.x) * 180.0 / 3.14159265358979323846, -25.0, 1e-6));
    CHECK(Close(std::atan2(seats[2].at.y, seats[2].at.x) * 180.0 / 3.14159265358979323846, -50.0, 1e-6));
    CHECK(Close(seats[0].yawDeg, 155.0, 1e-6));  // facing back toward the origin
    // Never beyond the view's half angle: the fifth seat would be 75 degrees, capped at 60.
    std::vector<cw::ArcSeat> const many = cw::ArcSeats(player, {300.0, 0.0, 100.0}, 5, 250.0, 25.0, 60.0);
    CHECK(Close(std::atan2(many[4].at.y, many[4].at.x) * 180.0 / 3.14159265358979323846, -60.0, 1e-6));
    CHECK(cw::ArcSeats(player, {300.0, 0.0, 100.0}, 0, 250.0, 25.0, 60.0).empty());
    // The group's middle (item 7): the player at the origin, the owner 3 m ahead, two seats either side at 2.5 m: the middle
    // lies ahead on +X, and the seats turn from the player toward it (inward, not back at the origin).
    std::vector<cw::ArcSeat> group = cw::ArcSeats(player, {300.0, 0.0, 100.0}, 2, 250.0, 25.0, 60.0);
    cw::Vec3 const middle = cw::GroupMiddle(player, {300.0, 0.0, 100.0}, group);
    CHECK(middle.x > 100.0 && std::abs(middle.y) < 1e-6 && middle.z == 100.0);
    cw::FaceToward(group, middle);
    CHECK(group[0].yawDeg > 90.0 && group[0].yawDeg < 155.0);    // the right seat faces back and inward, past the player's line
    CHECK(group[1].yawDeg < -90.0 && group[1].yawDeg > -155.0);  // the left seat, mirrored
    // The squad beside the player: facing +X, 1 m to each side and 0.3 m back, the second pair 2 m out; facing the middle.
    std::vector<cw::ArcSeat> const squad = cw::SquadSeats(player, 0.0, {200.0, 0.0, 100.0}, 3, 100.0, 30.0);
    CHECK(squad.size() == 3);
    CHECK(Close(squad[0].at.x, -30.0, 1e-6) && Close(squad[0].at.y, -100.0, 1e-6) && squad[0].at.z == 100.0);
    CHECK(Close(squad[1].at.x, -30.0, 1e-6) && Close(squad[1].at.y, 100.0, 1e-6));
    CHECK(Close(squad[2].at.y, -200.0, 1e-6));
    CHECK(squad[0].yawDeg > 0.0 && squad[0].yawDeg < 90.0);      // toward the middle ahead, turned in
    CHECK(cw::SquadSeats(player, 0.0, {200.0, 0.0, 100.0}, 0, 100.0, 30.0).empty());
    // Who talks to whom (item 7, "Seats for the pairs"): each pair once, both ways counted, a line to oneself or to an open end
    // (a reply's -3) left out, the most talkative first and ties in the order met.
    std::vector<cw::TalkPair> const talk = cw::CountPairs({{-1, -2}, {-1, -2}, {0, 1}, {1, 0}, {0, 0}, {0, -3}, {2, -2}});
    CHECK(talk.size() == 3);
    CHECK(talk[0].a == -2 && talk[0].b == -1 && talk[0].lines == 2);
    CHECK(talk[1].a == 0 && talk[1].b == 1 && talk[1].lines == 2);
    CHECK(talk[2].a == -2 && talk[2].b == 2 && talk[2].lines == 1);
    // Three to seat on the arc (seat 0 right, seat 1 left, seat 2 further right), facing the group's middle. Members: the player
    // (its look not counted), the owner 3 m ahead facing it, then A, B and C to seat.
    std::vector<cw::ArcSeat> arc = cw::ArcSeats(player, {300.0, 0.0, 100.0}, 3, 250.0, 25.0, 60.0);
    cw::FaceToward(arc, cw::GroupMiddle(player, {300.0, 0.0, 100.0}, arc));
    std::vector<cw::GroupMember> const members{{player, 0.0, false}, {{300.0, 0.0, 100.0}, 180.0, true}, {}, {}, {}};
    std::vector<int> const toSeat{2, 3, 4};
    // No pairs among them: the seat order stands.
    CHECK((cw::SeatsForPairs(members, toSeat, arc, {}, 60.0) == std::vector<int>{0, 1, 2}));
    // A and C talk ten lines: in the seat order they sit side by side on the right, both facing the middle, and A would turn
    // 110 degrees to look at C; across the arc (A left, C further right) each turns under 5.
    std::vector<cw::TalkPair> const ac{{2, 4, 10}};
    std::vector<int> const chosen = cw::SeatsForPairs(members, toSeat, arc, ac, 60.0);
    CHECK((chosen == std::vector<int>{1, 0, 2}));
    double const before = cw::PairLookCost(members, toSeat, arc, {0, 1, 2}, ac, 60.0);
    double const after = cw::PairLookCost(members, toSeat, arc, chosen, ac, 60.0);
    CHECK(before > 2500.0 && after < 100.0);
    // The player's own look never counts: A looking at the player from seat 0 turns about 32 degrees, the player's turn is free.
    double const atPlayer = cw::PairLookCost(members, toSeat, arc, {0, 1, 2}, {{0, 2, 1}}, 60.0);
    CHECK(atPlayer > 25.0 && atPlayer < 40.0);
    // Fewer seats than people: the last has none.
    CHECK((cw::SeatsForPairs(members, toSeat, {arc[0], arc[1]}, ac, 60.0) == std::vector<int>{0, 1, -1}));
    // Seven to seat is still searched in every order (the pair across instead of side by side); eight keep the seat order even
    // with a cheaper one there (the Codex review, 2026-11-11: the bound was not pinned).
    auto const crowd = [&](int n) {
        std::vector<cw::ArcSeat> seats = cw::ArcSeats(player, {300.0, 0.0, 100.0}, n, 250.0, 25.0, 90.0);
        cw::FaceToward(seats, cw::GroupMiddle(player, {300.0, 0.0, 100.0}, seats));
        std::vector<cw::GroupMember> people{{player, 0.0, false}, {{300.0, 0.0, 100.0}, 180.0, true}};
        std::vector<int> seated, order;
        for (int i = 0; i < n; ++i) {
            seated.push_back(static_cast<int>(people.size()));
            order.push_back(i);
            people.push_back({});
        }
        std::vector<cw::TalkPair> const pair{{seated[0], seated[2], 10}};  // seats 0 and 2: both on the right, side by side
        std::vector<int> const chosen = cw::SeatsForPairs(people, seated, seats, pair, 60.0);
        return std::tuple{chosen, order, cw::PairLookCost(people, seated, seats, chosen, pair, 60.0),
            cw::PairLookCost(people, seated, seats, order, pair, 60.0)};
    };
    auto const [seven, sevenOrder, sevenCost, sevenOrderCost] = crowd(7);
    CHECK(seven != sevenOrder && sevenCost < sevenOrderCost);
    auto const [eight, eightOrder, eightCost, eightOrderCost] = crowd(8);
    CHECK(eight == eightOrder && eightCost == eightOrderCost);
}

void TestSetPieces() {
    // The scan's framed conversations go to the 3D screen in the world mode, by the game's full name or its short forms.
    CHECK(cw::IsSetPiece("BioConversation nor20_ilos_open_d.nor20_ilos_open_dlg"));
    CHECK(cw::IsSetPiece("end90_saren_D.end90_saren_dlg"));
    CHECK(cw::IsSetPiece("JUG70_Sovereign_dlg"));
    CHECK(cw::IsSetPiece("sta60_scenicview"));
    CHECK(cw::IsSetPiece("nor20_ilos_open_d"));
    // Framed for their cameras alone and seen in first person with a place for the player (research/69): in the world.
    CHECK(!cw::IsSetPiece("sta90_council_saren"));
    CHECK(!cw::IsSetPiece("BioConversation nor10_comm_room_d.nor10_comm_room_dlg"));
    CHECK(!cw::IsSetPiece("nor10_captain") && !cw::IsSetPiece("nor20_ilos_approach") && !cw::IsSetPiece("los10_trig_door00"));
    CHECK(!cw::IsSetPiece("sta60_wrex_at_fists"));
    // Kirrahe's camp plays in first person since 2026-11-11, staged (the owner's wish).
    CHECK(!cw::IsSetPiece("jug20_sal_captainkirrahe_dlg") && cw::IsStagedScene("jug20_sal_captainkirrahe_dlg"));
    // The dancer's seat at Chora's Den: in first person, seated (the owner, 2026-11-16), no longer on the 3D screen.
    CHECK(!cw::IsSetPiece("BioConversation sta60_stripperseat_D.sta60_stripperseat_dlg"));
    CHECK(cw::IsSeatedScene("BioConversation sta60_stripperseat_D.sta60_stripperseat_dlg") && cw::IsSeatedScene("STA60_StripperSeat"));
    CHECK(!cw::IsSeatedScene("sta60_scenicview") && !cw::IsSeatedScene("jug20_sal_captainkirrahe") && !cw::IsSeatedScene(""));
    // The sequels' presence table (generated): the docking officer's radio talk on ME3 and the Illusive Man's call on ME2 have no
    // place for the player; Tali's reintroduction on Freedom's Progress and Samara's starter do; ME1 is never asked this way.
    CHECK(cw::NoPlaceForPlayer("BioConversation tempsf_citadel_docking_v_D.tempsf_citadel_docking_v_dlg", 3));
    CHECK(cw::NoPlaceForPlayer("pronor_illusive_c_d.pronor_illusive_c_dlg", 2));
    CHECK(!cw::NoPlaceForPlayer("profre_tali_intro_d.profre_tali_intro_d_dlg", 2));
    CHECK(!cw::NoPlaceForPlayer("normw_starter_h.normw_starter_h_dlg", 2));
    CHECK(!cw::NoPlaceForPlayer("pronor_illusive_c_d.pronor_illusive_c_dlg", 3) && !cw::NoPlaceForPlayer("pronor_illusive_c", 1));
    // The scenes where someone acts on him (generated from the census's other-actor kind, research/76 section 9): Kaidan's romance
    // on ME1, the Asari interrogation on ME2, holding Tali's hand in ME3's engineering; per game, by the conversation's key or the
    // matinee's package and path. Tali's reintroduction (the sequels' fixture) and Kasumi's good drink (a scene action) are not.
    CHECK(cw::OthersActOnPlayer("BioConversation cha00_humanmale_kaidan_D.cha00_humanmale_kaidan_dlg", 1));
    CHECK(!cw::OthersActOnPlayer("cha00_humanmale_kaidan", 2) && !cw::OthersActOnPlayer("", 1) && !cw::OthersActOnPlayer("x", 4));
    CHECK(cw::OthersActOnPlayer("citasl_interrogation_d_D.citasl_interrogation_d_dlg", 2));
    CHECK(!cw::OthersActOnPlayer("profre_tali_intro_d.profre_tali_intro_d_dlg", 2));
    // By line (the owner, 2026-12-02: first person until that line): Ashley's squad chat on ME1 has four, her entries 357 and 361
    // and Shepard's replies 471 and 474 (the census's 2P_Attraction lines); any other node stays in the world, and the conversation
    // is not whole. ME2's wake-up on Arrival has a line whose node the census could not find: whole, as before.
    std::string_view const ashley = "BioConversation cha00_humanfemale_ashley_D.cha00_humanfemale_ashley_dlg";
    CHECK(cw::OthersActOnPlayer(ashley, 1) && !cw::ActedOnWhole(ashley, 1));
    CHECK(cw::ActedOnLineAt(ashley, 1, 357, -1) && cw::ActedOnLineAt(ashley, 1, 361, -1));
    CHECK(cw::ActedOnLineAt(ashley, 1, -1, 471) && cw::ActedOnLineAt(ashley, 1, 12, 474));
    CHECK(!cw::ActedOnLineAt(ashley, 1, 356, -1) && !cw::ActedOnLineAt(ashley, 1, -1, 357) && !cw::ActedOnLineAt(ashley, 1, 471, -1));
    CHECK(!cw::ActedOnLineAt(ashley, 1, -1, -1) && !cw::ActedOnLineAt(ashley, 2, 357, -1) && !cw::ActedOnLineAt("cha00_humanfemale_ashley", 1, 0, 0));
    CHECK(cw::ActedOnWhole("arvlvl3_wakeup_c", 2) && !cw::ActedOnWhole("arvlvl3_wakeup_c", 3) && !cw::ActedOnWhole("", 1));
    CHECK(!cw::ActedOnWhole("profre_tali_intro_d", 2) && !cw::ActedOnLineAt("profre_tali_intro_d", 2, 0, 0));
    CHECK(cw::MatineeActsOnPlayer("SeqAct_Interp BioD_Nor_405Engineering.TheWorld.PersistentLevel.Main_Sequence.Tali.SeqAct_Interp_43", 3));
    CHECK(cw::MatineeActsOnPlayer("biod_nor_405engineering.theworld.persistentlevel.main_sequence.tali.seqact_interp_43", 3));
    CHECK(!cw::MatineeActsOnPlayer("BioD_Nor_405Engineering.TheWorld.PersistentLevel.Main_Sequence.Tali.SeqAct_Interp_43", 2));
    CHECK(!cw::MatineeActsOnPlayer("XBioD_Nor_405Engineering.TheWorld.PersistentLevel.Main_Sequence.Tali.SeqAct_Interp_43", 3));
    CHECK(!cw::MatineeActsOnPlayer("BioD_Nor_405Engineering.TheWorld.PersistentLevel.Main_Sequence.Tali.SeqAct_Interp_430", 3));
    CHECK(!cw::MatineeActsOnPlayer("SeqAct_Interp BioD_Nor_280Kasumi.TheWorld.PersistentLevel.Main_Sequence.Drinks.SeqAct_Interp_3", 2));
    CHECK(cw::MatineeActsOnPlayer("SeqAct_Interp BioD_Nor_280Kasumi.TheWorld.PersistentLevel.Main_Sequence.Drinks.SeqAct_Interp_0", 2));
    CHECK(!cw::NoPlaceForPlayer("", 2));
    // The run-time presence rules at the opening (ME1's two, the owner's rule (a) of 2026-11-20 for the sequels).
    {
        cw::PresenceFacts f;
        f.ownerUnits = 180.0;
        f.others = 1;
        CHECK(cw::PresenceAtOpening(f, 1500.0) == cw::Presence::Here);
        f.othersHidden = 1;  // Khalisah's interview: its one speaker hidden 1.8 m ahead
        CHECK(cw::PresenceAtOpening(f, 1500.0) == cw::Presence::OthersHidden);
        f.others = 3;
        f.othersHidden = 2;  // one of three shown: a place for the player
        CHECK(cw::PresenceAtOpening(f, 1500.0) == cw::Presence::Here);
        f.othersHidden = 3;
        CHECK(cw::PresenceAtOpening(f, 1500.0) == cw::Presence::OthersHidden);
        f = {};  // nobody found but Shepard (a terminal, a hologram that isn't a person): not "everyone hidden"
        CHECK(cw::PresenceAtOpening(f, 1500.0) == cw::Presence::Here);
        // The owner far off with a clear line (lane FIX2: ME2's video call `profre_illusive_d`, the Illusive Man 284 m away across a
        // void): in sight by the trace, out of sight past the sight range; a stage across a hall (20 m) stays in sight.
        f.others = 2;
        f.ownerUnits = 28410.0;
        f.ownerInSight = true;
        CHECK(cw::PresenceAtOpening(f, 1500.0) == cw::Presence::Here);
        CHECK(cw::PresenceAtOpening(f, 1500.0, 4000.0) == cw::Presence::ShepardAbsent);
        f.ownerUnits = 2000.0;
        CHECK(cw::PresenceAtOpening(f, 1500.0, 4000.0) == cw::Presence::Here);
        f.ownerInSight = false;
        CHECK(cw::PresenceAtOpening(f, 1500.0, 4000.0) == cw::Presence::ShepardAbsent);
        f.ownerUnits = 1200.0;  // nearer than worldAbsentM: a place for the player, seen or not
        CHECK(cw::PresenceAtOpening(f, 1500.0, 4000.0) == cw::Presence::Here);
        f = {};
        f.shepardHidden = true;  // ME1's first rule wins over the others
        f.others = 1;
        f.othersHidden = 1;
        CHECK(cw::PresenceAtOpening(f, 1500.0) == cw::Presence::ShepardHidden);
        f = {};
        f.ownerUnits = 1600.0;
        f.ownerInSight = false;
        f.others = 1;
        CHECK(cw::PresenceAtOpening(f, 1500.0) == cw::Presence::ShepardAbsent);
        CHECK(cw::PresenceAtOpening(f, 0.0) == cw::Presence::Here);  // worldAbsentM 0: that rule off
        f.ownerInSight = true;  // far but in sight: ME1 keeps it in the world
        CHECK(cw::PresenceAtOpening(f, 1500.0) == cw::Presence::Here);
        CHECK(std::string(cw::Name(cw::Presence::OthersHidden)).find("hidden") != std::string::npos);
        // A conversation of the presence table left to the presence rules (worldNoPlace = presence, 2026-12-04): overheard only
        // with one of its people shown near and in sight.
        f = {};
        f.ownerUnits = 300.0;
        f.others = 2;
        CHECK(!cw::OverheardHere(f, 1500.0, 4000.0));  // nobody measured
        f.nearestShownUnits = 400.0;
        CHECK(!cw::OverheardHere(f, 1500.0, 4000.0));  // near, no clear line (a wall, another room)
        f.nearestShownInSight = true;
        CHECK(cw::OverheardHere(f, 1500.0, 4000.0));
        CHECK(!cw::OverheardHere(f, 0.0, 4000.0));     // worldAbsentM 0: no distance to judge by, the screen
        f.nearestShownUnits = 2500.0;                  // in sight but past worldAbsentM (a hologram across a hall)
        CHECK(!cw::OverheardHere(f, 1500.0, 4000.0));
        f.nearestShownUnits = 400.0;
        f.othersHidden = 2;                            // everyone hidden: the presence rules' screen wins
        CHECK(!cw::OverheardHere(f, 1500.0, 4000.0));
        f = {};                                        // voices only (ME2's Omega gang log, EDI): heard where the player stands
        CHECK(cw::OverheardHere(f, 1500.0, 4000.0));
        f.shepardHidden = true;                        // but not with his pawn hidden by the script
        CHECK(!cw::OverheardHere(f, 1500.0, 4000.0));
    }
    // A cutscene with no track for Shepard watched where the player stands (worldWatch, 2026-12-04).
    CHECK(cw::WatchCutscene(true, false, false));
    CHECK(!cw::WatchCutscene(false, false, false));  // the key off: the 3D screen, as before
    CHECK(!cw::WatchCutscene(true, true, false));    // Shepard hidden: no place for the player
    CHECK(!cw::WatchCutscene(true, false, true));    // someone acts on him: the screen
    CHECK(cw::IsStagedScene("sta90_council_saren") && cw::IsStagedScene("sta90_council_spectre_induction"));
    // The council shown as the walk with Anderson begins (research/69 item 36): by the moment's move track, its own matinee only.
    {
        auto const* e = cw::ShownEarlyFor("InterpTrackInstMove BIOA_STA70_02captain_DSG.TheWorld.PersistentLevel.Main_Sequence.SarenCouncil."
                                          "SeqAct_Interp_0.InterpGroupInst_53.InterpTrackInstMove_13");
        CHECK(e != nullptr && e->level == "BIOA_STA70_02council_DSG");
        CHECK(e != nullptr && cw::ShownEarlyTag(*e, "sta90_ambassador") && cw::ShownEarlyTag(*e, "STA90_Turian_Councilor"));
        CHECK(e != nullptr && !cw::ShownEarlyTag(*e, "sta90_saren") && !cw::ShownEarlyTag(*e, "sta90_captain") && !cw::ShownEarlyTag(*e, ""));
        CHECK(cw::ShownEarlyFor("InterpTrackInstMove BIOA_STA70_02captain_DSG.TheWorld.PersistentLevel.Main_Sequence.SarenCouncil."
                                "SeqAct_Interp_01.InterpGroupInst_1.InterpTrackInstMove_2") == nullptr);
        CHECK(cw::ShownEarlyFor("InterpTrackInstMove BIOA_STA70_02council_DSG.TheWorld.PersistentLevel.Main_Sequence.SarenCouncil."
                                "SeqAct_Interp_0.InterpGroupInst_1.InterpTrackInstMove_2") == nullptr);
        CHECK(cw::ShownEarlyFor("") == nullptr && cw::ShownEarlyFor("?") == nullptr);
    }
    // The curated walks (the owner, 2026-11-16): everywhere else the game's fade to black moves the player; the walk with Anderson
    // to the Council is walked on to Shepard. By its matinee, whole; more by worldCuratedWalks (a path's part or a conversation key).
    {
        std::string_view const walk = "InterpTrackInstMove BIOA_STA70_02captain_DSG.TheWorld.PersistentLevel.Main_Sequence.SarenCouncil."
                                      "SeqAct_Interp_0.InterpGroupInst_53.InterpTrackInstMove_13";
        CHECK(cw::IsCuratedWalk(walk));
        CHECK(!cw::IsCuratedWalk("InterpTrackInstMove BIOA_STA70_02captain_DSG.TheWorld.PersistentLevel.Main_Sequence.SarenCouncil."
                                 "SeqAct_Interp_01.InterpGroupInst_1.InterpTrackInstMove_2"));
        CHECK(!cw::IsCuratedWalk("InterpTrackInstMove BIOA_NOR10_DSG.TheWorld.PersistentLevel.Main_Sequence.Elevator.SeqAct_Interp_2."
                                 "InterpGroupInst_1.InterpTrackInstMove_1"));
        CHECK(!cw::IsCuratedWalk("") && !cw::IsCuratedWalk("", "sta70"));
        CHECK(!cw::IsCuratedWalk("BioConversation sta70_garrus_D.sta70_garrus_dlg"));
        CHECK(cw::IsCuratedWalk("BioConversation sta70_garrus_D.sta70_garrus_dlg", " nor10_comm_room , STA70_GARRUS"));
        CHECK(cw::IsCuratedWalk("InterpTrackInstMove BIOA_NOR10_DSG.TheWorld.PersistentLevel.Main_Sequence.Elevator.SeqAct_Interp_2.x",
            "Elevator.SeqAct_Interp_2"));
        CHECK(!cw::IsCuratedWalk("BioConversation sta70_garrus_D.sta70_garrus_dlg", ",, ,"));
    }
    CHECK(!cw::IsSetPiece("BioConversation nor20_medbay_d.nor20_medbay_dlg"));  // the medical bay stays in the world
    CHECK(cw::IsSetPiece("end90_council_alive_dlg"));                           // Shepard walked by the game
    CHECK(!cw::IsSetPiece("BioConversation jug20_sal_captainkirrahe_D.jug20_sal_captainkirrahe_dlg"));  // staged, in first person
    CHECK(!cw::IsSetPiece("end90_saren2_dlg"));                                 // an NPC's walk: in the world, to check
    CHECK(!cw::IsSetPiece("nor10_captain_extra"));
    CHECK(!cw::IsSetPiece(""));
}

void TestRomanceRide() {
    // The romance ride (the owner, 2026-12-02): ME1's three romance conversations, the love scenes' cutscenes and stand-ins only.
    CHECK(cw::IsRomanceConversation("cha00_humanfemale_ashley", 1) && cw::IsRomanceConversation("cha00_asari_liara_dlg", 1));
    CHECK(cw::IsRomanceConversation("CHA00_HumanMale_Kaidan", 1));
    CHECK(cw::IsRomanceConversation("cha00_humanfemale_ashley_d.cha00_humanfemale_ashley_dlg", 1));  // the game's full name
    CHECK(cw::IsRomanceConversation("BioConversation cha00_asari_liara_d.cha00_asari_liara_dlg", 1));
    CHECK(!cw::IsRomanceConversation("cha00_humanfemale_ashley", 2) && !cw::IsRomanceConversation("nor10_comm_room", 1));
    CHECK(cw::IsRomanceMatinee("SeqAct_Interp BIOA_NOR10_09ashley_DS2.TheWorld.PersistentLevel.Main_Sequence.LoveSceneAshley."
                               "ANIMCUTSCENE_ROM_03_X_Finale.SeqAct_Interp_1", 1));
    CHECK(!cw::IsRomanceMatinee("SeqAct_Interp BIOA_NOR10_09ashley_DS2.TheWorld.PersistentLevel.Main_Sequence.SeqAct_Interp_1", 1));
    CHECK(!cw::IsRomanceMatinee("ANIMCUTSCENE_ROM_02_Leadin", 3));
    CHECK(cw::IsRideStandIn("Human_Male_Naked", 1) && cw::IsRideStandIn("human_female_naked", 1));
    CHECK(!cw::IsRideStandIn("hench_humanFemale_nkd", 1) && !cw::IsRideStandIn("Human_Male_Naked", 2));
    // The eye: 10 ahead along the facing (+Y at 90 degrees), 6 up.
    cw::Vec3 const eye = cw::RideEye({100.0, 200.0, 50.0}, 90.0, 10.0, 6.0);
    CHECK(Close(eye.x, 100.0, 1e-9) && Close(eye.y, 210.0, 1e-9) && Close(eye.z, 56.0, 1e-9));
    // The yaw frame and back.
    cw::Vec3 const local = cw::ToYawFrame({0.0, 30.0, 170.0}, 90.0);
    CHECK(Close(local.x, 30.0, 1e-9) && Close(local.y, 0.0, 1e-9) && Close(local.z, 170.0, 1e-9));
    cw::Vec3 const back = cw::FromYawFrame(local, 90.0);
    CHECK(Close(back.x, 0.0, 1e-9) && Close(back.y, 30.0, 1e-9));
    // The held place puts the eyes on the ride's eye: eyes 30 ahead and 170 up of the hold in its frame, facing +X then +Y.
    cw::Vec3 const hold = cw::RideHold({500.0, 500.0, 200.0}, {30.0, 0.0, 170.0}, 0.0);
    CHECK(Close(hold.x, 470.0, 1e-9) && Close(hold.y, 500.0, 1e-9) && Close(hold.z, 30.0, 1e-9));
    cw::Vec3 const turned = cw::RideHold({500.0, 500.0, 200.0}, {30.0, 0.0, 170.0}, 90.0);
    CHECK(Close(turned.x, 500.0, 1e-9) && Close(turned.y, 470.0, 1e-9));
    // The facing from the face: level (+Y), a little down (still +Y), lying on his back (straight up: none), nothing.
    CHECK(cw::RideFaceYawDeg({0.0, 1.0, 0.0}).has_value() && Close(*cw::RideFaceYawDeg({0.0, 1.0, 0.0}), 90.0, 1e-9));
    CHECK(cw::RideFaceYawDeg({0.0, 1.0, -0.5}).has_value() && Close(*cw::RideFaceYawDeg({0.0, 1.0, -0.5}), 90.0, 1e-9));
    CHECK(!cw::RideFaceYawDeg({0.1, 0.0, 1.0}).has_value() && !cw::RideFaceYawDeg({0.0, 0.0, 0.0}).has_value());
    // The eye along the face: lying on his back, 10 in front of the face is above the head bone, not beside it.
    cw::Vec3 const lying = cw::RideEyeAlong({100.0, 200.0, 50.0}, {0.0, 0.0, 2.0}, 10.0, 0.0);
    CHECK(Close(lying.x, 100.0, 1e-9) && Close(lying.y, 200.0, 1e-9) && Close(lying.z, 60.0, 1e-9));
    cw::Vec3 const none = cw::RideEyeAlong({100.0, 200.0, 50.0}, {0.0, 0.0, 0.0}, 10.0, 0.0);
    CHECK(Close(none.x, 100.0, 1e-9) && Close(none.z, 50.0, 1e-9));
}

void TestStepPlayer() {
    // Walking during a conversation: the stick along the head's yaw, inside the leash.
    cw::Vec3 const anchor{0.0, 0.0, 100.0};
    cw::Vec3 const start{100.0, 0.0, 100.0};
    // Forward on the stick with the head along +Y: the step goes +Y at speed * dt.
    cw::PlayerStep s = cw::StepPlayer(start, anchor, 300.0, 0.0, 1.0, 90.0, 140.0, 0.1);
    CHECK(s.moved && !s.atLeash);
    CHECK(Close(s.place.x, 100.0, 1e-6) && Close(s.place.y, 14.0, 1e-6) && Close(s.place.z, 100.0));
    // Right on the stick with the head along +X: +Y.
    s = cw::StepPlayer(start, anchor, 300.0, 1.0, 0.0, 0.0, 140.0, 0.1);
    CHECK(s.moved && Close(s.place.x, 100.0, 1e-6) && Close(s.place.y, 14.0, 1e-6));
    // The dead zone and no time: no move.
    CHECK(!cw::StepPlayer(start, anchor, 300.0, 0.1, 0.05, 0.0, 140.0, 0.1).moved);
    CHECK(!cw::StepPlayer(start, anchor, 300.0, 0.0, 1.0, 0.0, 140.0, 0.0).moved);
    // Half deflection past the dead zone walks slower than full.
    cw::PlayerStep const half = cw::StepPlayer(start, anchor, 300.0, 0.0, 0.575, 0.0, 140.0, 0.1);
    CHECK(half.moved && Close(half.place.x - start.x, 7.0, 1e-6));
    // At the leash, pushing outward slides along the circle and stays at the radius.
    cw::Vec3 const edge{300.0, 0.0, 100.0};
    s = cw::StepPlayer(edge, anchor, 300.0, 0.0, 1.0, 0.0, 140.0, 0.1);  // straight out along +X
    CHECK(!s.moved && s.atLeash);
    s = cw::StepPlayer(edge, anchor, 300.0, 1.0, 1.0, 0.0, 140.0, 0.1);  // out and to the right: slides
    CHECK(s.moved && s.atLeash && Close(std::hypot(s.place.x, s.place.y), 300.0, 1e-6) && s.place.y > 0.0);
    // Outside already: a step nearer is taken, a step away is not.
    cw::Vec3 const outside{400.0, 0.0, 100.0};
    cw::PlayerStep const nearer = cw::StepPlayer(outside, anchor, 300.0, 0.0, -1.0, 0.0, 140.0, 0.1);
    CHECK(nearer.moved && !nearer.atLeash && Close(nearer.place.x, 386.0, 1e-6));  // as it is, no snap onto the circle
    CHECK(!cw::StepPlayer(outside, anchor, 300.0, 0.0, 1.0, 0.0, 140.0, 0.1).moved);
    // No leash: free.
    CHECK(cw::StepPlayer(outside, anchor, 0.0, 0.0, 1.0, 0.0, 140.0, 0.1).moved);
    // The boundary reaches the conversation's people: Ashley at the door 690 units off, 120 short of her; nobody outside keeps
    // the leash; past the cap it stops at the cap; no leash stays none.
    std::vector<cw::Vec3> const ashley{{690.0, 0.0, 100.0}};
    CHECK(Close(cw::LeashReaching(400.0, anchor, ashley, 120.0, 1200.0), 570.0, 1e-6));
    std::vector<cw::Vec3> const near{{200.0, 0.0, 100.0}};
    CHECK(Close(cw::LeashReaching(400.0, anchor, near, 120.0, 1200.0), 400.0, 1e-6));
    std::vector<cw::Vec3> const far{{3000.0, 0.0, 100.0}};
    CHECK(Close(cw::LeashReaching(400.0, anchor, far, 120.0, 1200.0), 1200.0, 1e-6));
    CHECK(Close(cw::LeashReaching(0.0, anchor, ashley, 120.0, 1200.0), 0.0, 1e-6));
}

void TestKeepClear() {
    // People in the way of the walk: a step that would end within the clearance of someone is pushed out to it.
    cw::Vec3 const person{200.0, 0.0, 100.0};
    std::vector<cw::Vec3> const people{person};
    // Far enough: the step stands.
    cw::ClearStep c = cw::KeepClear({100.0, 0.0, 100.0}, {114.0, 0.0, 100.0}, people, 70.0);
    CHECK(c.moved && !c.held && Close(c.place.x, 114.0, 1e-6));
    // Straight at them from outside: the step ends at the clearance.
    c = cw::KeepClear({120.0, 0.0, 100.0}, {134.0, 0.0, 100.0}, people, 70.0);
    CHECK(c.moved && c.held && Close(c.place.x, 130.0, 1e-6) && Close(c.place.y, 0.0, 1e-6));
    // From the clearance itself, toward them and to the side: slides around them at the clearance.
    c = cw::KeepClear({130.0, 0.0, 100.0}, {140.0, 10.0, 100.0}, people, 70.0);
    CHECK(c.moved && c.held && Close(std::hypot(c.place.x - 200.0, c.place.y), 70.0, 1e-6) && c.place.y > 0.0);
    // Already inside (they walked up): a step away is taken as it is, a step nearer is refused.
    c = cw::KeepClear({160.0, 0.0, 100.0}, {146.0, 0.0, 100.0}, people, 70.0);
    CHECK(c.moved && c.held && Close(c.place.x, 146.0, 1e-6));
    c = cw::KeepClear({160.0, 0.0, 100.0}, {174.0, 0.0, 100.0}, people, 70.0);
    CHECK(!c.moved && c.held && Close(c.place.x, 160.0, 1e-6));
    // ... and a step nearer and to the side slides round them at the distance they stand (a squadmate at the clearance's edge).
    c = cw::KeepClear({160.0, 0.0, 100.0}, {166.0, 10.0, 100.0}, people, 70.0);
    CHECK(c.moved && c.held && Close(std::hypot(c.place.x - 200.0, c.place.y), 40.0, 1e-6) && c.place.y > 5.0);
    // No clearance: free.
    CHECK(cw::KeepClear({120.0, 0.0, 100.0}, {134.0, 0.0, 100.0}, people, 0.0).moved);
    // Two people closer together than two clearances: no way between them, the step is held where it started.
    std::vector<cw::Vec3> const two{{200.0, 0.0, 100.0}, {200.0, 100.0, 100.0}};
    c = cw::KeepClear({120.0, 50.0, 100.0}, {170.0, 50.0, 100.0}, two, 70.0);
    CHECK(c.held && !c.moved && Close(c.place.x, 120.0, 1e-6));
    // Two people with room between them: the step passes.
    std::vector<cw::Vec3> const apart{{200.0, 0.0, 100.0}, {200.0, 200.0, 100.0}};
    c = cw::KeepClear({120.0, 100.0, 100.0}, {170.0, 100.0, 100.0}, apart, 70.0);
    CHECK(c.moved && !c.held && Close(c.place.x, 170.0, 1e-6));
}

void TestSceneRules() {
    // A newcomer during a flowed scene (research/69 item 1).
    using R = cw::NewcomerRule;
    cw::NewcomerFacts scene;  // another scene of the level, started by an action
    scene.sceneOurs = true;
    scene.hasStartAction = true;
    CHECK(cw::DecideNewcomer(scene, R::Hold) == R::Hold);
    CHECK(cw::DecideNewcomer(scene, R::Refuse) == R::Refuse);
    CHECK(cw::DecideNewcomer(scene, R::Through) == R::Through);
    cw::NewcomerFacts bark = scene;  // a bystander's line: refused as the game would, never held
    bark.gameBark = true;
    CHECK(cw::DecideNewcomer(bark, R::Hold) == R::Refuse);
    CHECK(cw::DecideNewcomer(bark, R::Refuse) == R::Refuse);
    CHECK(cw::DecideNewcomer(bark, R::Through) == R::Through);
    cw::NewcomerFacts byCode = scene;  // nothing to fire again: holding would lose it
    byCode.hasStartAction = false;
    CHECK(cw::DecideNewcomer(byCode, R::Hold) == R::Through);
    cw::NewcomerFacts notOurs = scene;  // the game's own ambient conversation: the game's behaviour
    notOurs.sceneOurs = false;
    CHECK(cw::DecideNewcomer(notOurs, R::Hold) == R::Through);
    cw::NewcomerFacts same = scene;
    same.same = true;
    CHECK(cw::DecideNewcomer(same, R::Hold) == R::Through);
    CHECK(cw::ParseNewcomerRule(" Hold ", R::Through) == R::Hold && cw::ParseNewcomerRule("refuse", R::Hold) == R::Refuse);
    CHECK(cw::ParseNewcomerRule("through", R::Hold) == R::Through && cw::ParseNewcomerRule("?", R::Hold) == R::Hold);
    CHECK(std::string(cw::Name(R::Hold)) == "hold");
    // The opening of a staged conversation: a cut only when the composition is another one.
    {
        using O = cw::Opening;
        using OR = cw::OpeningRule;
        cw::OpeningFacts near;  // the player walked up to someone and used him: the mark is a step away
        near.known = true;
        near.markUnits = 90.0;
        near.sightToMark = true;
        CHECK(cw::DecideOpening(near, OR::Auto) == O::Stay);
        CHECK(cw::DecideOpening(near, OR::Accept) == O::Cut);  // the old way, by the setting
        cw::OpeningFacts hall = near;  // the council: the podium 24 m on, 3 m up the stairs, in sight
        hall.markUnits = 2400.0;
        hall.riseUnits = 290.0;
        CHECK(cw::DecideOpening(hall, OR::Auto) == O::WalkIn);
        CHECK(cw::DecideOpening(hall, OR::Keep) == O::Stay);
        cw::OpeningFacts guarded = hall;  // Veetor's building: the guard stops the walk at a trigger's edge on the way
        guarded.wayGuarded = true;
        CHECK(cw::DecideOpening(guarded, OR::Auto) == O::Cut);
        cw::OpeningFacts elsewhere = hall;  // behind a wall, on another deck, too far, or nowhere to stand
        elsewhere.sightToMark = false;
        CHECK(cw::DecideOpening(elsewhere, OR::Auto) == O::Cut);
        elsewhere = hall;
        elsewhere.riseUnits = 900.0;
        CHECK(cw::DecideOpening(elsewhere, OR::Auto) == O::Cut);
        elsewhere = hall;
        elsewhere.markUnits = 9000.0;
        CHECK(cw::DecideOpening(elsewhere, OR::Auto) == O::Cut);
        // Under the game's own fade to black a walk-in becomes a cut (the hearing's end: Shepard 12.5 m on to Anderson and Udina,
        // in sight; the owner, 2026-11-13), a mark where the player stands stays.
        cw::OpeningFacts faded = hall;
        faded.markUnits = 1250.0;
        faded.riseUnits = -60.0;
        faded.coveredByBlack = true;
        CHECK(cw::DecideOpening(faded, OR::Auto) == O::Cut);
        faded.coveredByBlack = false;
        CHECK(cw::DecideOpening(faded, OR::Auto) == O::WalkIn);
        cw::OpeningFacts nearFaded = near;
        nearFaded.coveredByBlack = true;
        CHECK(cw::DecideOpening(nearFaded, OR::Auto) == O::Stay);
        // ME3's elevator (proear_elevator_v, 2026-12-04): the scene parks Shepard 51 m down a shaft, 39 m from everyone, over no
        // floor: the player stays. A floor there, or someone near, and it is a place again; unknown people keep the old rule.
        cw::OpeningFacts parked = hall;
        parked.markUnits = 4128.0;
        parked.riseUnits = -5128.0;
        parked.sightToMark = false;
        parked.floorAtMark = false;
        parked.peopleNearMark = 0;
        CHECK(cw::DecideOpening(parked, OR::Auto) == O::Stay);
        parked.peopleNearMark = -1;
        CHECK(cw::DecideOpening(parked, OR::Auto) == O::Cut);
        parked.peopleNearMark = 2;
        CHECK(cw::DecideOpening(parked, OR::Auto) == O::Cut);
        // The same hall's short steps: no floor a trace meets, the scene's people there, in sight: a walk-in (people stand on
        // something), not a dip every few metres (8 dips in 65 s, 2026-12-04).
        cw::OpeningFacts step = parked;
        step.markUnits = 324.0;
        step.riseUnits = 0.0;
        step.sightToMark = true;
        step.peopleNearMark = 8;
        CHECK(cw::DecideOpening(step, OR::Auto) == O::WalkIn);
        step.peopleNearMark = -1;  // unknown people and no floor: as before, a dip
        CHECK(cw::DecideOpening(step, OR::Auto) == O::Cut);
        parked.peopleNearMark = 0;
        parked.floorAtMark = true;
        CHECK(cw::DecideOpening(parked, OR::Auto) == O::Cut);
        CHECK(cw::DecideOpening(parked, OR::Accept) == O::Cut);  // the setting's old way still cuts
        // The wanted place at rest: a track asking every tick at one point rests; a walk (5 units a tick) never does until it stops.
        cw::WantRest rest;
        std::uint64_t restMs = 0;
        for (int tick = 0; tick <= 40; ++tick) restMs = cw::StepWantRest(rest, cw::Vec3{100.0, 200.0, 15522.0}, 1000u + tick * 33u);
        CHECK(restMs == 1320);
        CHECK(cw::StepWantRest(rest, cw::Vec3{110.0, 200.0, 15522.0}, 2400) == 1400);  // within 25 units: the same place
        CHECK(cw::StepWantRest(rest, cw::Vec3{100.0, 200.0, 10394.0}, 2433) == 0);     // straight down the shaft: moved
        cw::WantRest walk;
        std::uint64_t walkMs = 0;
        for (int tick = 0; tick <= 60; ++tick) walkMs = cw::StepWantRest(walk, cw::Vec3{tick * 5.0, 0.0, 0.0}, tick * 33u);
        CHECK(walkMs < 200);
        for (int tick = 61; tick <= 100; ++tick) walkMs = cw::StepWantRest(walk, cw::Vec3{300.0, 0.0, 0.0}, tick * 33u);
        CHECK(walkMs >= 1000);
        // A placement the game repeats every tick (a walk's last step onto its goal): undone once, accepted when it comes back.
        cw::Insistence snap;
        cw::Vec3 const goal{100.0, 200.0, 0.0};
        CHECK(!cw::Insists(snap, goal, 33.0));
        CHECK(cw::Insists(snap, cw::Vec3{101.0, 200.0, 0.0}, 33.0));
        cw::Insistence slow;  // with a limit of three: twice no, then yes
        cw::InsistLimits three;
        three.ticks = 3;
        CHECK(!cw::Insists(slow, goal, 33.0, three));
        CHECK(!cw::Insists(slow, goal, 33.0, three));
        CHECK(cw::Insists(slow, goal, 33.0, three));
        // Somewhere else each tick, or a calm tick in between: the count starts again.
        cw::Insistence wander;
        CHECK(!cw::Insists(wander, goal, 40.0));
        CHECK(!cw::Insists(wander, cw::Vec3{160.0, 200.0, 0.0}, 40.0));
        CHECK(!cw::Insists(wander, cw::Vec3{220.0, 200.0, 0.0}, 40.0));
        cw::Insistence calmed;
        CHECK(!cw::Insists(calmed, goal, 33.0));
        cw::Calm(calmed);
        CHECK(!cw::Insists(calmed, goal, 33.0));
        // A walk-in nobody walks: guided after the wait, taken back by the stick, given up when blocked.
        {
            using G = cw::Guide;
            cw::GuideState g;
            CHECK(cw::StepGuide(g, false, false, false, 0.1, 5.0) == G::Wait);  // no mark wanted
            for (int i = 0; i < 39; ++i) {
                CHECK(cw::StepGuide(g, true, false, false, 0.125, 5.0) == G::Wait);  // 4.875 s of waiting (eighths: exact sums)
            }
            CHECK(cw::StepGuide(g, true, false, false, 0.125, 5.0) == G::Walk);
            CHECK(cw::StepGuide(g, true, false, true, 0.1, 5.0) == G::Walk);
            CHECK(cw::StepGuide(g, true, true, true, 0.1, 5.0) == G::Wait);    // the stick: his own walk
            CHECK(cw::StepGuide(g, true, false, true, 0.1, 5.0) == G::Wait);   // and the wait starts again
            cw::GuideState blocked;
            CHECK(cw::StepGuide(blocked, true, false, false, 0.1, 0.0) == G::Walk);  // no wait: at once
            for (int i = 0; i < 16; ++i) {
                CHECK(cw::StepGuide(blocked, true, false, false, 0.125, 0.0) == G::Walk);  // 2 s against a wall
            }
            CHECK(cw::StepGuide(blocked, true, false, false, 0.125, 0.0) == G::GaveUp);
            CHECK(cw::StepGuide(blocked, true, false, true, 0.1, 0.0) == G::GaveUp);  // for this conversation
            CHECK(cw::StepGuide(blocked, true, true, false, 0.1, 0.0) == G::Wait);    // until he walks himself
            cw::GuideState never;
            for (int i = 0; i < 200; ++i) {
                CHECK(cw::StepGuide(never, true, false, false, 0.1, -1.0) == G::Wait);
            }
            cw::GuideState there;  // arrived: the state starts over
            CHECK(cw::StepGuide(there, true, false, false, 0.1, 0.0) == G::Walk);
            CHECK(cw::StepGuide(there, false, false, true, 0.1, 0.0) == G::Wait);
            CHECK(!there.guiding && there.idleS == 0.0);
        }
        // Who turns: the body stays while the look-at chain covers the target, and re-faces only so far as it must.
        {
            cw::AttentionState a;
            cw::AttentionLimits const lim;  // comfort 60, settle 25, dwell 1 s
            // A speaker 40 degrees to the side: the head's business, for as long as it lasts.
            for (int i = 0; i < 80; ++i) {
                cw::AttentionStep const s = cw::StepAttention(a, 10.0, 50.0, 0.125, lim);
                CHECK(!s.turning && !s.began);
            }
            CHECK(a.outsideS == 0.0);
            // A glance past the comfort cone that ends in time: nothing.
            for (int i = 0; i < 7; ++i) {
                CHECK(!cw::StepAttention(a, 0.0, 100.0, 0.125, lim).turning);  // 0.875 s
            }
            CHECK(!cw::StepAttention(a, 0.0, 30.0, 0.125, lim).turning);
            CHECK(a.outsideS == 0.0);
            // Held past the dwell: the body turns, only until the target is 25 degrees off, on the side it came from.
            cw::AttentionStep began;
            for (int i = 0; i < 8; ++i) {
                began = cw::StepAttention(a, 0.0, 100.0, 0.125, lim);
            }
            CHECK(began.began && began.turning && std::abs(began.goalYawDeg - 75.0) < 1e-9 && std::abs(began.offDeg - 100.0) < 1e-9);
            CHECK(!cw::StepAttention(a, 40.0, 100.0, 0.125, lim).began);        // on its way: one beginning
            CHECK(cw::StepAttention(a, 40.0, 100.0, 0.125, lim).turning);
            CHECK(!cw::StepAttention(a, 75.0, 100.0, 0.125, lim).turning);      // arrived
            CHECK(!a.turning && a.outsideS == 0.0);
            // Across the wrap: a target at -170 from a body at 150 is 40 degrees to its left: inside.
            cw::AttentionState w;
            CHECK(!cw::StepAttention(w, 150.0, -170.0, 5.0, lim).turning);
            // ... and one at -100 is 110 to its left: the body turns left, to 25 short of it.
            cw::AttentionStep const left = cw::StepAttention(w, 150.0, -100.0, 5.0, lim);
            CHECK(left.began && std::abs(left.goalYawDeg - (-125.0)) < 1e-9 && left.offDeg > 0.0);
            cw::AttentionState r;
            cw::AttentionStep const right = cw::StepAttention(r, -150.0, 100.0, 5.0, lim);
            CHECK(right.began && std::abs(right.goalYawDeg - 125.0) < 1e-9 && right.offDeg < 0.0);
            // Nobody to look at: the state starts over.
            CHECK(!cw::StepAttention(w, 150.0, std::nullopt, 0.1, lim).turning && !w.turning);
            // The turn nothing animates: capped, slower near the goal, never past it.
            CHECK(std::abs(cw::TurnStepDeg(90.0, 0.1, 120.0) - 12.0) < 1e-9);    // the cap
            CHECK(std::abs(cw::TurnStepDeg(-30.0, 0.1, 120.0) + 6.0) < 1e-9);    // 60 deg/s at 30 off
            CHECK(std::abs(cw::TurnStepDeg(2.0, 0.1, 120.0) - 2.0) < 1e-9);      // the floor (24 deg/s) ends it
            CHECK(cw::TurnStepDeg(0.0, 0.1, 120.0) == 0.0);
            using T = cw::TurnRule;
            CHECK(cw::ParseTurnRule("Look", T::Always) == T::Look && cw::ParseTurnRule(" always ", T::Look) == T::Always);
            CHECK(cw::ParseTurnRule("off", T::Look) == T::Off && cw::ParseTurnRule("sideways", T::Look) == T::Look);
            CHECK(cw::ParseTurnRule("roles", T::Look) == T::Roles);
        }
        // Who attends to whom, by their part in the line (the Spectre ceremony: Udina speaks to the player; Anderson stands
        // in front of Udina with his back to him, the councillors face them from across the chamber).
        {
            using Part = cw::Role;
            std::uint64_t const udina = 0x1000, player = 0x2000, anderson = 0x3000, tevos = 0x4000;
            CHECK(cw::RoleOf(udina, udina, player) == Part::Speaker && cw::RoleOf(player, udina, player) == Part::Addressed);
            CHECK(cw::RoleOf(anderson, udina, player) == Part::Bystander && cw::RoleOf(udina, udina, udina) == Part::Speaker);
            CHECK(cw::RoleOf(0, 0, 0) == Part::Bystander);
            CHECK(cw::PartnerOf(udina, udina, player) == player && cw::PartnerOf(player, udina, player) == udina);
            CHECK(cw::PartnerOf(anderson, udina, player) == udina && cw::PartnerOf(udina, udina, 0) == 0);
            CHECK(cw::PartnerOf(udina, udina, udina) == 0 && cw::PartnerOf(anderson, 0, player) == 0);
            cw::RoleLimits const lim;  // glance 70, kept to 85
            // The speaker 78 degrees off the one he speaks to: he looks, and his body may turn (StepAttention decides).
            cw::RoleState s;
            cw::RoleAttention const speaks = cw::AttendAs(s, Part::Speaker, udina, 78.0, true, lim);
            CHECK(speaks.look && speaks.bodyMayTurn && std::abs(speaks.delayS - 0.15) < 1e-9);
            // Anderson, 147 degrees off Udina: heard, not looked at; the body never turns.
            cw::RoleState a;
            cw::RoleAttention const hears = cw::AttendAs(a, Part::Bystander, anderson, -147.0, true, lim);
            CHECK(!hears.look && !hears.bodyMayTurn);
            // A councillor, 12 degrees off him across the chamber: a glance, later than the pair, never the body.
            cw::RoleState c;
            cw::RoleAttention const glance = cw::AttendAs(c, Part::Bystander, tevos, 12.0, true, lim);
            CHECK(glance.look && !glance.bodyMayTurn && glance.delayS >= 0.45 && glance.delayS <= 1.05 + 1e-9);
            // Not in unison: another bystander's glance begins at another moment; the same one's at the same.
            CHECK(cw::AttendAs(c, Part::Bystander, tevos, 12.0, true, lim).delayS == glance.delayS);
            cw::RoleState c2;
            CHECK(cw::AttendAs(c2, Part::Bystander, anderson, 12.0, true, lim).delayS != glance.delayS);
            // The glance is kept until the speaker is past 85 degrees, and taken again only within 70.
            CHECK(cw::AttendAs(c, Part::Bystander, tevos, 80.0, true, lim).look);
            CHECK(!cw::AttendAs(c, Part::Bystander, tevos, 90.0, true, lim).look);
            CHECK(!cw::AttendAs(c, Part::Bystander, tevos, 80.0, true, lim).look);
            CHECK(cw::AttendAs(c, Part::Bystander, tevos, -60.0, true, lim).look);
            // One of the pair whose body cannot turn for it (the other is not the player, or far): the look only within
            // 120 degrees; the ceremony's first line, Udina with the player 8 m behind him (176 degrees): no look.
            cw::RoleState u;
            cw::RoleAttention const behind = cw::AttendAs(u, Part::Speaker, udina, 176.0, false, lim);
            CHECK(!behind.look && !behind.bodyMayTurn);
            CHECK(cw::AttendAs(u, Part::Speaker, udina, 100.0, false, lim).look);
            CHECK(cw::AttendAs(u, Part::Speaker, udina, 176.0, true, lim).look);  // near him: the body turns and the head leads
            // Nobody to attend to.
            CHECK(!cw::AttendAs(c, Part::Bystander, tevos, std::nullopt, true, lim).look && !c.glancing);
            CHECK(!cw::AttendAs(s, Part::Speaker, udina, std::nullopt, true, lim).look);
            // The look-at chain's reach as the game's code has it: the humanoid definition's strengths leave the head 33
            // degrees short of a target 79 off the body (measured: 21 to 36), more than the eyes' 25; with 0.4 of the rest
            // added to each link (the pair's heads) 9 short.
            cw::LookLink const chain[] = {{0.125, 50.0}, {0.25, 50.0}, {0.55, 50.0}};
            CHECK(std::abs(cw::HeadShortDeg(79.0, chain) - 32.75) < 0.01);
            CHECK(cw::HeadShortDeg(70.0, chain) < 25.0 && cw::HeadShortDeg(75.0, chain) > 25.0);  // the eyes cover it up to 71
            CHECK(std::abs(cw::StrongerLink(0.55, 0.4) - 0.73) < 1e-9 && cw::StrongerLink(1.0, 0.4) == 1.0 && cw::StrongerLink(0.25, 0.0) == 0.25);
            cw::LookLink const direct[] = {{cw::StrongerLink(0.125, 0.4), 50.0}, {cw::StrongerLink(0.25, 0.4), 50.0}, {cw::StrongerLink(0.55, 0.4), 50.0}};
            CHECK(cw::HeadShortDeg(79.0, direct) < 10.0);
            CHECK(cw::HeadShortDeg(-79.0, chain) == cw::HeadShortDeg(79.0, chain));
            cw::LookLink const stiff[] = {{1.0, 10.0}};
            CHECK(std::abs(cw::HeadShortDeg(40.0, stiff) - 30.0) < 1e-9);  // a link never turns past its limit
        }
        // Where a voice comes from: near speakers from their heads, far ones left to the game's centred mix.
        {
            cw::VoiceLimits const lim;  // placed within 8 m (kept to 10); full level within 2 m, 3 dB a doubling, at most 6
            cw::Vec3 const ear{0.0, 0.0, 170.0};
            // Anderson, 1.8 m to the right: placed at his head, at the game's level.
            cw::VoiceState anderson;
            cw::VoiceAt const beside = cw::PlaceVoice(anderson, ear, {0.0, 180.0, 170.0}, lim);
            CHECK(beside.placed && std::abs(beside.at.y - 180.0) < 1e-9 && std::abs(beside.at.x) < 1e-9 && std::abs(beside.distanceUnits - 180.0) < 1e-9);
            CHECK(beside.gain == 1.0);
            // Someone 4 m ahead: 3 dB quieter; 8 m: 6 dB; never more.
            cw::VoiceState far4;
            cw::VoiceAt const ahead = cw::PlaceVoice(far4, ear, {400.0, 0.0, 170.0}, lim);
            CHECK(ahead.placed && std::abs(ahead.at.x - 400.0) < 1e-9 && std::abs(20.0 * std::log10(ahead.gain) + 3.0) < 1e-6);
            CHECK(std::abs(20.0 * std::log10(cw::PlaceVoice(far4, ear, {800.0, 0.0, 170.0}, lim).gain) + 6.0) < 1e-6);
            cw::VoiceLimits wide = lim;
            wide.withinUnits = wide.keepUnits = 5000.0;
            cw::VoiceState far30;
            CHECK(std::abs(20.0 * std::log10(cw::PlaceVoice(far30, ear, {3000.0, 0.0, 170.0}, wide).gain) + 6.0) < 1e-6);
            wide.falloffDb = 0.0;
            CHECK(cw::PlaceVoice(far30, ear, {3000.0, 0.0, 170.0}, wide).gain == 1.0);
            // A councillor, 17 m away: the game's own mix (the intercom).
            cw::VoiceState council;
            CHECK(!cw::PlaceVoice(council, ear, {1700.0, 100.0, 270.0}, lim).placed);
            // A step back mid-line changes nothing: placed at 7.5 m stays placed at 9.5, lets go past 10, comes back within 8.
            cw::VoiceState walker;
            CHECK(cw::PlaceVoice(walker, ear, {750.0, 0.0, 170.0}, lim).placed);
            CHECK(cw::PlaceVoice(walker, ear, {950.0, 0.0, 170.0}, lim).placed);
            CHECK(!cw::PlaceVoice(walker, ear, {1050.0, 0.0, 170.0}, lim).placed);
            CHECK(!cw::PlaceVoice(walker, ear, {900.0, 0.0, 170.0}, lim).placed);
            CHECK(cw::PlaceVoice(walker, ear, {790.0, 0.0, 170.0}, lim).placed);
            // At the listener's own place, and a place that is no number.
            cw::VoiceState onTheSpot;
            CHECK(cw::PlaceVoice(onTheSpot, ear, ear, lim).placed);
            CHECK(!cw::PlaceVoice(onTheSpot, ear, {std::nan(""), 0.0, 0.0}, lim).placed && !onTheSpot.placed);
        }
        // The wheel's stick is not the walk's until it has been let go.
        {
            cw::StickLatch latch;
            CHECK(cw::StickWalks(latch, false, 0.9));            // no wheel yet: a walk-in walked with the stick held
            CHECK(!cw::StickWalks(latch, true, 0.9));            // the wheel is up: the stick is the wheel's
            CHECK(!cw::StickWalks(latch, false, 0.9));           // the reply picked, the stick still out: no walk
            CHECK(!cw::StickWalks(latch, false, 0.4));
            CHECK(!cw::StickWalks(latch, false, 0.1) && !latch.held);  // let go
            CHECK(cw::StickWalks(latch, false, 0.9));            // pushed again: a walk
            cw::StickLatch centred;
            CHECK(!cw::StickWalks(centred, true, 0.0));
            CHECK(!cw::StickWalks(centred, false, 0.0));         // closed with the stick at rest: free from the next tick
            CHECK(cw::StickWalks(centred, false, 0.9));
        }
        // What a script's black screen covered: someone gone, moved at once or new in the player's view.
        {
            cw::Seen const anderson{1, {100.0, 0.0, 0.0}};
            cw::Seen const udina{2, {400.0, 50.0, 0.0}};
            cw::Seen const before[] = {anderson, udina};
            cw::Seen const stepped[] = {udina, {1, {130.0, 20.0, 0.0}}};                 // a step: nothing
            CHECK(cw::CoveredChanges(before, stepped).Total() == 0);
            cw::Seen const gone[] = {udina};                                           // switched off on the stairs
            CHECK(cw::CoveredChanges(before, gone).gone == 1 && cw::CoveredChanges(before, gone).Total() == 1);
            cw::Seen const moved[] = {{1, {100.0, 900.0, 0.0}}, udina};               // teleported in plain sight
            CHECK(cw::CoveredChanges(before, moved).moved == 1);
            cw::Seen const more[] = {anderson, udina, {3, {0.0, 0.0, 0.0}}};          // someone put into the view
            CHECK(cw::CoveredChanges(before, more).appeared == 1 && cw::CoveredChanges(before, more).gone == 0);
            CHECK(cw::CoveredChanges({}, {}).Total() == 0);
            // How near the change is: the Council appearing 20 m ahead is far, someone put beside the player is near.
            cw::Vec3 const eye{0.0, 0.0, 0.0};
            CHECK(std::isinf(cw::NearestChange(before, stepped, eye)));
            cw::Seen const council[] = {anderson, udina, {7, {2000.0, 0.0, 0.0}}, {8, {2100.0, 100.0, 0.0}}};
            CHECK(std::fabs(cw::NearestChange(before, council, eye) - 2000.0) < 1e-9);
            CHECK(std::fabs(cw::NearestChange(before, more, eye)) < 1e-9);
            CHECK(std::fabs(cw::NearestChange(before, gone, eye) - std::hypot(100.0, 0.0)) < 150.0);  // Anderson, from where he stood
            CHECK(cw::NearestChange(before, moved, eye) <= std::hypot(100.0, 900.0));
        }
        // The guided walk follows the way Shepard went, not the straight line to him.
        {
            // Along +X for 4 m, then a corner and 4 m along +Y, a point every half metre.
            std::vector<cw::Vec3> trail;
            for (int i = 0; i <= 8; ++i) trail.push_back({i * 50.0, 0.0, 0.0});
            for (int i = 1; i <= 8; ++i) trail.push_back({400.0, i * 50.0, 0.0});
            auto const first = cw::TrailTarget(trail, cw::Vec3{0.0, 0.0, 0.0});
            CHECK(first && first->x == 150.0 && first->y == 0.0);                      // 1.5 m ahead along the trail
            auto const corner = cw::TrailTarget(trail, cw::Vec3{330.0, 20.0, 0.0});    // near the corner: round it, not across
            CHECK(corner && corner->x == 400.0 && corner->y == 100.0);
            auto const off = cw::TrailTarget(trail, cw::Vec3{200.0, -120.0, 0.0});     // off the trail: its nearest part, ahead
            CHECK(off && off->x == 350.0 && off->y == 0.0);
            CHECK(!cw::TrailTarget(trail, cw::Vec3{400.0, 330.0, 0.0}));               // the end is near: the pawn himself
            CHECK(!cw::TrailTarget({}, cw::Vec3{0.0, 0.0, 0.0}));
        }
        // How a walk-in is walked: the body by default, the view when the pawn must not be moved.
        {
            using W = cw::WalkInWay;
            using WR = cw::WalkInRule;
            CHECK(cw::DecideWalkIn({}, WR::Auto) == W::Body);
            CHECK(cw::DecideWalkIn({true, false}, WR::Auto) == W::View);   // a moment's walk was on its way (the council)
            CHECK(cw::DecideWalkIn({false, true}, WR::Auto) == W::View);   // the mark stands inside a trigger
            CHECK(cw::DecideWalkIn({true, true}, WR::Body) == W::Body);    // by the setting
            CHECK(cw::DecideWalkIn({}, WR::View) == W::View);
            CHECK(cw::DecideWalkIn({false, false, true}, WR::Auto) == W::View);  // put back refused: the view walks, no cut
            CHECK(cw::DecideWalkIn({false, false, true}, WR::Body) == W::Body);  // the setting's body walk (the caller cuts)
            CHECK(cw::ParseWalkInRule("View", WR::Auto) == WR::View);
            CHECK(cw::ParseWalkInRule(" body ", WR::Auto) == WR::Body);
            CHECK(cw::ParseWalkInRule("auto", WR::Body) == WR::Auto);
            CHECK(cw::ParseWalkInRule("sideways", WR::Body) == WR::Body);
            CHECK(std::string_view(cw::Name(W::View)) == "view" && std::string_view(cw::Name(W::Body)) == "body");
        }
        // A stage mark metres away is never accepted this way, however often the game asks.
        cw::Insistence mark;
        for (int i = 0; i < 10; ++i) {
            CHECK(!cw::Insists(mark, goal, 450.0));
        }
        elsewhere = hall;
        elsewhere.floorAtMark = false;
        CHECK(cw::DecideOpening(elsewhere, OR::Auto) == O::Cut);
        cw::OpeningFacts rearranged = near;  // the stage put the people he was looking at somewhere else
        rearranged.peopleMovedUnits = 500.0;
        CHECK(cw::DecideOpening(rearranged, OR::Auto) == O::Cut);
        cw::OpeningFacts noBody = near;
        noBody.shepardHidden = true;
        CHECK(cw::DecideOpening(noBody, OR::Auto) == O::Cut);
        cw::OpeningFacts unknown = near;  // no place on foot to stay at (the conversation followed a cutscene)
        unknown.known = false;
        CHECK(cw::DecideOpening(unknown, OR::Auto) == O::Cut);
        CHECK(cw::DecideOpening(unknown, OR::Keep) == O::Stay);
        CHECK(cw::ParseOpeningRule(" Auto ", OR::Accept) == OR::Auto && cw::ParseOpeningRule("keep", OR::Accept) == OR::Keep);
        CHECK(cw::ParseOpeningRule("?", OR::Accept) == OR::Accept && std::string(cw::Name(OR::Auto)) == "auto");
        CHECK(std::string(cw::Name(O::WalkIn)) == "walk in" && std::string(cw::Name(O::Cut)) == "cut");
    }
    // The held starts: first come, first fired, once free; a start held twice counts; old ones are dropped.
    std::vector<cw::HeldStart> held;
    CHECK(cw::HoldStart(held, 11, 1000) && cw::HoldStart(held, 22, 1500));
    CHECK(!cw::HoldStart(held, 11, 1600) && held.size() == 2 && held[0].times == 2);
    CHECK(!cw::HoldStart(held, 0, 1600));
    CHECK(!cw::ReleaseStart(held, false, 2000, 60000));          // the scene still plays
    auto first = cw::ReleaseStart(held, true, 2000, 60000);
    CHECK(first && *first == 11 && held.size() == 1);
    std::vector<std::uint64_t> expired;
    CHECK(!cw::ReleaseStart(held, true, 90000, 60000, &expired));  // 22 waited too long: dropped, not fired
    CHECK(expired.size() == 1 && expired[0] == 22 && held.empty());
    for (std::uint64_t id = 1; id <= 8; ++id) CHECK(cw::HoldStart(held, id, 0));
    CHECK(!cw::HoldStart(held, 9, 0));  // eight at most
}

void TestFlowEntries() {
    // The scan's chain starts (research/59 "Flowing conversations"): Garrus arguing with the Executor is the conversation's
    // first two entries; Udina's arrival lines; the key in any of the name's forms.
    CHECK(cw::ConversationKey("BioConversation sta70_garrus_D.sta70_garrus_dlg") == "sta70_garrus");
    CHECK(cw::ConversationKey("STA70_Garrus_dlg") == "sta70_garrus");
    CHECK(cw::ConversationKey("sta70_garrus") == "sta70_garrus");
    std::span<int const> const garrus = cw::FlowEntries("BioConversation sta70_garrus_D.sta70_garrus_dlg");
    CHECK(garrus.size() == 2 && garrus[0] == 0 && garrus[1] == 1);
    std::span<int const> const udina = cw::FlowEntries("sta20_human_ambassador_enter_dlg");
    CHECK(udina.size() == 9 && udina[0] == 35 && udina[8] == 94);
    CHECK(cw::FlowEntries("sta60_wrex_at_fists_dlg").empty());   // a set piece: on the 3D screen, never barks
    CHECK(cw::FlowEntries("sp110_distress_call_dlg").empty());   // a transmission: its hologram needs the stage
    CHECK(cw::FlowEntries("nor10_backgrounds_dlg").empty());     // narration under the character creation
    CHECK(cw::FlowEntries("sta60_quarian_dlg").empty());         // a wheel from its first line
    CHECK(cw::FlowEntries("sta30_krogan_cutscene_dlg").empty()); // its chain start sits behind an unconditional start: never plays
    CHECK(cw::FlowEntries("").empty());
    // A chain that applies plot effects after its first line stays a conversation (research/69 item 1): as barks it could be
    // cut short (distance, another conversation starting) and lose them.
    CHECK(cw::FlowEntries("war50_krogan_dlg").empty());
    CHECK(cw::FlowEntries("jug20_wrex_dlg").empty());
    CHECK(cw::FlowEntries("war40_juliannabaynham_dlg").empty());
    std::span<int const> const olar = cw::FlowEntries("ice60_trig12_olar_execution_dlg");  // played as barks on the fake headset
    CHECK(olar.size() == 2 && olar[0] == 0 && olar[1] == 1);
    // Every table row is a non-set-piece with entries in order.
    for (char const* name : {"sta30_chellik", "ice50_trig22_juleth_ambush", "nor10_joker", "jug80_saren", "pro20_powell"}) {
        std::span<int const> const e = cw::FlowEntries(name);
        CHECK(!e.empty() && !cw::IsSetPiece(name));
        for (std::size_t i = 1; i < e.size(); ++i) {
            CHECK(e[i] > e[i - 1]);
        }
    }
}

void TestCrops() {
    // The HUD frame of the PS VR2's eye: 2344 x 2392, the 1280 x 720 stage across its width, centred top to bottom.
    std::uint32_t const w = 2344;
    std::uint32_t const h = 2392;
    double const scale = w / 1280.0;
    double const top = (h - 720.0 * scale) / 2.0;  // 537 px
    CHECK(Close(top, 536.75, 0.01));
    auto const wheel = cw::DefaultWheelCrop(w, h);
    CHECK(wheel.Valid());
    // The wheel measured at frame y 1620..1780 (its rows) inside the band.
    CHECK(wheel.y * h < 1620.0 && (wheel.y + wheel.height) * h > 1780.0);
    // Centred on the movie's authored x (639.7 of 1280), within a stage pixel.
    CHECK(Close((wheel.x + wheel.width * 0.5) * 1280.0, 640.0, 1.0));
    auto const sub = cw::DefaultSubtitleCrop(w, h);
    CHECK(sub.Valid());
    // A one-row line measured at frame y 1569 inside the band; the band ends where the wheel's begins.
    CHECK(sub.y * h < 1569.0 && (sub.y + sub.height) * h > 1569.0);
    CHECK(Close(sub.y + sub.height, wheel.y, 1e-4));
    CHECK(Close(sub.x, 80.0 / 1280.0) && Close(sub.width, 1120.0 / 1280.0));
    // A frame exactly 16:9 puts the stage on the whole frame: the bands at their stage places.
    auto const sub169 = cw::DefaultSubtitleCrop(1280, 720);
    CHECK(Close(sub169.y * 720.0, 480.0, 0.01) && Close(sub169.height * 720.0, 106.0, 0.01));
    // No frame: nothing.
    CHECK(!cw::DefaultSubtitleCrop(0, 0).Valid());
    // A frame wider than 16:9 (the stage taller than the frame): the band clipped to the frame, never negative.
    auto const wide = cw::DefaultWheelCrop(2000, 500);
    CHECK(wide.y >= 0.0f && wide.y + wide.height <= 1.0001f);
    // The replies' whole text (the owner's run, 2026-11-11): "The Council won't help us." ended past stage x 970, and a reply of
    // about 45 characters reaches 540 px from the centre on either side.
    CHECK(wheel.x * 1280.0 <= 100.5 && (wheel.x + wheel.width) * 1280.0 >= 1179.5);
    CHECK((wheel.x + wheel.width) * 1280.0 > 975.0);
    // The quad keeps the text's size: [Cinematics] wheelWidthM is the ring's 620 stage px, so this band is 1080/620 of it.
    CHECK(Close(cw::WheelQuadWidth(0.40f, wheel.width), 0.40 * 1080.0 / 620.0, 1e-4));
    CHECK(Close(cw::WheelQuadWidth(0.40f, 620.0f / 1280.0f), 0.40, 1e-5));
    CHECK(cw::WheelQuadWidth(0.40f, 0.0f) == 0.0f && cw::WheelQuadWidth(0.0f, wheel.width) == 0.0f);
}

void TestSubtitlePoint() {
    // A face 2 m ahead (-Z), at eye height; the line 0.22 m under it, moved 0.15 m toward the eyes.
    XrVector3f const face{0.0f, 1.6f, -2.0f};
    XrVector3f const eyes{0.0f, 1.7f, 0.0f};
    XrVector3f out{};
    CHECK(cw::SubtitlePoint(face, eyes, 0.22f, 0.15f, out));
    CHECK(Close(out.x, 0.0) && Close(out.y, 1.38) && Close(out.z, -1.85));
    // Toward the eyes at most half the way: a face 0.2 m away takes 0.1 m.
    XrVector3f const closeFace{0.2f, 1.6f, 0.0f};
    CHECK(cw::SubtitlePoint(closeFace, eyes, 0.2f, 0.5f, out));
    CHECK(Close(out.x, 0.1) && Close(out.y, 1.4));
    // Straight above or below the eyes (no level line to them): no place.
    CHECK(!cw::SubtitlePoint({0.0f, 0.5f, 0.0f}, eyes, 0.2f, 0.1f, out));
    // A negative drop is none.
    CHECK(cw::SubtitlePoint(face, eyes, -1.0f, 0.0f, out) && Close(out.y, 1.6));
}

void TestFollowHead() {
    cw::Vec3 const place{100.0, 200.0, 160.0};
    cw::Vec3 const anchor{95.0, 190.0, 130.0};
    // A gesture's 15 units: the place stays.
    cw::Follow const still = cw::FollowHead(place, anchor, {105.0, 195.0, 135.0}, 40.0);
    CHECK(!still.jumped && Close(still.place.x, 100.0) && Close(still.anchor.x, 95.0));
    // The stage puts Shepard 2.25 m along -Y: the place moves with him, the new head is the anchor.
    cw::Follow const moved = cw::FollowHead(place, anchor, {95.0, -35.0, 130.0}, 40.0);
    CHECK(moved.jumped && Close(moved.place.x, 100.0) && Close(moved.place.y, -25.0) && Close(moved.place.z, 160.0));
    CHECK(Close(moved.anchor.y, -35.0));
    // Exactly at the threshold: no jump.
    CHECK(!cw::FollowHead(place, anchor, {135.0, 190.0, 130.0}, 40.0).jumped);

    // Settled: a jump there and back within a tick (the mesh catching up with a pawn put back) isn't followed...
    cw::FollowState s{place, anchor, 0};
    CHECK(!cw::FollowHeadSettled(s, {95.0, -35.0, 130.0}, 40.0, 3));
    CHECK(!cw::FollowHeadSettled(s, {95.0, 190.0, 130.0}, 40.0, 3));
    CHECK(s.away == 0 && Close(s.place.y, 200.0));
    // ... a lasting one is, on its third tick, by the head's place then.
    CHECK(!cw::FollowHeadSettled(s, {95.0, -35.0, 130.0}, 40.0, 3));
    CHECK(!cw::FollowHeadSettled(s, {95.0, -35.0, 130.0}, 40.0, 3));
    CHECK(cw::FollowHeadSettled(s, {95.0, -36.0, 130.0}, 40.0, 3));
    CHECK(Close(s.place.y, -26.0) && Close(s.anchor.y, -36.0) && s.away == 0);
    // settle 0 or 1: at once.
    cw::FollowState now{place, anchor, 0};
    CHECK(cw::FollowHeadSettled(now, {95.0, -35.0, 130.0}, 40.0, 0));

    // What the head bone may do to the player's place (research/69 "The hearing that went third person").
    constexpr double kStay = 600.0;
    // The council's hearing: the view walks to a hidden Shepard; his unposed mesh "jumps" 21.5 m: not followed.
    CHECK(cw::HeadFollowFor(false, true, true, 2151.0, kStay) == cw::HeadFollow::Anchor);
    CHECK(cw::HeadFollowFor(false, true, false, 2151.0, kStay) == cw::HeadFollow::Anchor);  // whatever the opening
    // His mesh catching up after he was moved or shown again: never.
    CHECK(cw::HeadFollowFor(true, false, false, 2151.0, kStay) == cw::HeadFollow::Anchor);
    // After an opening without a cut: his own moves under 6 m are his, a scripted entrance past it is followed.
    CHECK(cw::HeadFollowFor(false, false, true, 88.0, kStay) == cw::HeadFollow::Anchor);
    CHECK(cw::HeadFollowFor(false, false, true, 600.0, kStay) == cw::HeadFollow::Follow);
    // After a cut: every move is offered to the follower (it takes only lasting ones past its threshold).
    CHECK(cw::HeadFollowFor(false, false, false, 88.0, kStay) == cw::HeadFollow::Follow);
}

// The formation (the owner, 2026-11-22, item 4 of their headset notes: "we need to all be forming a type of triangle, octagon,
// square, where we can all see each other in view ... instead of lines"; research/69 item 46).
void TestFormation() {
    cw::CircleSettings const s;
    auto const join = [&](cw::ConversationCircle& c, std::vector<cw::Vec3> const& from) {
        std::vector<cw::Vec3> at;
        for (std::size_t i = 0; i < from.size(); ++i) {
            cw::CircleSpot const spot = cw::JoinCircle(c, static_cast<int>(i) + 1, from[i], i == 0, s);
            CHECK(!spot.tooFar);
            at.push_back(spot.at);
        }
        return at;
    };
    auto const withPlayer = [](cw::Vec3 const& player, std::vector<cw::Vec3> at) {
        at.insert(at.begin(), player);
        return at;
    };
    cw::Vec3 const player{0.0, 0.0, 0.0};
    // Lines are lines, a triangle is none.
    CHECK(!cw::SeeEachOther({{0.0, 0.0, 0.0}, {150.0, 0.0, 0.0}, {300.0, 0.0, 0.0}}, 20.0));
    CHECK(cw::SeeEachOther({{0.0, 0.0, 0.0}, {300.0, 0.0, 0.0}, {150.0, 150.0, 0.0}}, 20.0));
    // Three in a line (the owner 3 m ahead, Kaidan between: Ashley's introduction) become a triangle with the player, who stays.
    {
        std::vector<cw::Vec3> const from{{300.0, 0.0, 0.0}, {150.0, 10.0, 0.0}};
        cw::ConversationCircle c = cw::MakeFormation(player, from[0], {from[1]}, 3, s);
        CHECK(c.formation && c.places.size() == 1 && Close(c.radius, 150.0));
        std::vector<cw::Vec3> const at = join(c, from);
        CHECK(Close(at[0].x, 300.0) && Close(at[0].y, 0.0));         // the owner stays
        CHECK(Close(at[1].x, 150.0, 1.0) && Close(at[1].y, 150.0, 1.0));  // the third at the triangle's apex, on its own side (+Y)
        CHECK(cw::SeeEachOther(withPlayer(player, at), cw::FormationLineDeg(3, s)));
    }
    // ... and one standing behind the owner, or right beside the player shoulder to shoulder, too.
    for (cw::Vec3 const third : {cw::Vec3{450.0, -15.0, 0.0}, cw::Vec3{20.0, -60.0, 0.0}}) {
        std::vector<cw::Vec3> const from{{300.0, 0.0, 0.0}, third};
        cw::ConversationCircle c = cw::MakeFormation(player, from[0], {from[1]}, 3, s);
        std::vector<cw::Vec3> const at = join(c, from);
        CHECK(at[1].y < -100.0);  // its own side (-Y), off the line
        CHECK(cw::SeeEachOther(withPlayer(player, at), cw::FormationLineDeg(3, s)));
    }
    // Someone in talking range who already makes a triangle stays where it stands.
    {
        std::vector<cw::Vec3> const from{{300.0, 0.0, 0.0}, {170.0, 190.0, 0.0}};
        cw::ConversationCircle c = cw::MakeFormation(player, from[0], {from[1]}, 3, s);
        std::vector<cw::Vec3> const at = join(c, from);
        CHECK(Close(at[1].x, 170.0) && Close(at[1].y, 190.0));
    }
    // Four: a square, the player across from the owner, one on each side (both stood on the same side: shared out evenly).
    {
        std::vector<cw::Vec3> const from{{300.0, 0.0, 0.0}, {100.0, 5.0, 0.0}, {200.0, 8.0, 0.0}};
        cw::ConversationCircle c = cw::MakeFormation(player, from[0], {from[1], from[2]}, 4, s);
        CHECK(c.places.size() == 2);
        std::vector<cw::Vec3> const at = join(c, from);
        CHECK((at[1].y > 100.0 && at[2].y < -100.0) || (at[1].y < -100.0 && at[2].y > 100.0));
        CHECK(cw::SeeEachOther(withPlayer(player, at), cw::FormationLineDeg(4, s)));
    }
    // Five in a line become a circle, nobody crossing (each takes the free place nearest its bearing), and nobody's place behind
    // another's from the player's view.
    {
        std::vector<cw::Vec3> const from{{300.0, 0.0, 0.0}, {100.0, 0.0, 0.0}, {200.0, 0.0, 0.0}, {450.0, 0.0, 0.0}};
        cw::ConversationCircle c = cw::MakeFormation(player, from[0], {from[1], from[2], from[3]}, 5, s);
        CHECK(c.places.size() == 3);
        std::vector<cw::Vec3> const at = join(c, from);
        std::vector<cw::Vec3> const all = withPlayer(player, at);
        CHECK(cw::SeeEachOther(all, cw::FormationLineDeg(5, s)));
        for (std::size_t i = 1; i < all.size(); ++i) {
            CHECK(Close(std::hypot(all[i].x - c.centre.x, all[i].y - c.centre.y), c.radius, 1.0));  // all on the ring
            for (std::size_t j = i + 1; j < all.size(); ++j) {
                double const bi = std::atan2(all[i].y, all[i].x) * 57.29577951308232;
                double const bj = std::atan2(all[j].y, all[j].x) * 57.29577951308232;
                CHECK(std::abs(std::remainder(bi - bj, 360.0)) >= cw::FormationLineDeg(5, s));  // nobody behind another
            }
        }
    }
    // Eight: a ring of eight, the owner close (1.2 m): the ring the circle's for eight, its centre on the side the people stand.
    {
        std::vector<cw::Vec3> from{{120.0, 0.0, 0.0}};
        for (int i = 0; i < 6; ++i) {
            from.push_back({40.0 * i, 40.0 + 30.0 * i, 0.0});
        }
        std::vector<cw::Vec3> const others(from.begin() + 1, from.end());
        cw::ConversationCircle c = cw::MakeFormation(player, from[0], others, 8, s);
        CHECK(c.places.size() == 6 && Close(c.radius, cw::CircleRadius(8, s)) && c.centre.y > 0.0);
        std::vector<cw::Vec3> const at = join(c, from);
        CHECK(cw::SeeEachOther(withPlayer(player, at), cw::FormationLineDeg(8, s)));
    }
    // The owner on the player: MakeCircle's circle.
    CHECK(!cw::MakeFormation(player, {5.0, 0.0, 0.0}, {}, 3, s).formation);
    // Ashley's introduction (2026-11-22): the owner 6 m ahead, two squadmates following 4 m behind the player, one each side. By
    // the least walking in all (FreePlaces, AssignSpots, JoinCirclePlace) each takes the place on its own side: nobody crosses.
    {
        std::vector<cw::Vec3> const squad{{-390.0, 130.0, 0.0}, {-390.0, -130.0, 0.0}};
        cw::ConversationCircle c = cw::MakeFormation(player, {600.0, 0.0, 0.0}, squad, 4, s);
        cw::JoinCircle(c, 1, {600.0, 0.0, 0.0}, true, s);
        std::vector<int> const free = cw::FreePlaces(c);
        CHECK(free.size() == 2);
        std::vector<cw::FormationSpot> spots;
        for (int const p : free) {
            spots.push_back({cw::FormationPlace(c, c.places[static_cast<std::size_t>(p)], 0.0), 0.0, 0.0});
        }
        std::vector<int> const pick = cw::AssignSpots(squad, spots);
        CHECK(pick.size() == 2);
        if (pick.size() == 2) {
            cw::CircleSpot const left = cw::JoinCirclePlace(c, 2, squad[0], free[static_cast<std::size_t>(pick[0])], s);
            cw::CircleSpot const right = cw::JoinCirclePlace(c, 3, squad[1], free[static_cast<std::size_t>(pick[1])], s);
            CHECK(left.walk && left.at.y > 200.0 && right.walk && right.at.y < -200.0);
            std::vector<cw::Vec3> all{player, {600.0, 0.0, 0.0}, left.at, right.at};
            CHECK(cw::SeeEachOther(all, cw::FormationLineDeg(4, s)));
        }
    }
    // More spots than people: the two nearest of three.
    {
        std::vector<cw::FormationSpot> const three{{{0.0, 500.0, 0.0}, 0.0, 0.0}, {{100.0, 0.0, 0.0}, 0.0, 0.0}, {{-100.0, 0.0, 0.0}, 0.0, 0.0}};
        std::vector<int> const pick = cw::AssignSpots({{110.0, 10.0, 0.0}, {-90.0, -10.0, 0.0}}, three);
        CHECK(pick.size() == 2 && pick[0] == 1 && pick[1] == 2);
    }
}

// The conversational circle (research/69 "The conversational circle", the owner's design, 2026-11-11).
void TestCircle() {
    cw::CircleSettings const s;
    // The radius: a person's share of the rim each, within bounds.
    CHECK(Close(cw::CircleRadius(2, s), 75.0));
    CHECK(Close(cw::CircleRadius(6, s), 6.0 * 110.0 / (2.0 * 3.14159265358979323846), 1e-6));
    CHECK(Close(cw::CircleRadius(40, s), 220.0));
    // The one the player talks to stays put however far (the owner: the player walked up to it), unless the setting says else.
    cw::ConversationCircle ownerStays = cw::MakeCircle({0.0, 0.0, 0.0}, {400.0, 0.0, 0.0}, 2, s);
    cw::CircleSpot const put = cw::JoinCircle(ownerStays, 1, {400.0, 0.0, 10.0}, true, s);
    CHECK(!put.walk && !put.tooFar && Close(put.at.x, 400.0) && ownerStays.members.size() == 1);
    // With ownerAlwaysStays off: two people, the one spoken to 4 m along +X, too far: it walks up, opposite the player.
    cw::CircleSettings walks = s;
    walks.ownerAlwaysStays = false;
    cw::ConversationCircle two = cw::MakeCircle({0.0, 0.0, 0.0}, {400.0, 0.0, 0.0}, 2, walks);
    CHECK(two.made && Close(two.centre.x, 75.0) && Close(two.centre.y, 0.0) && Close(std::abs(two.playerDeg), 180.0));
    cw::CircleSpot const owner = cw::JoinCircle(two, 1, {400.0, 0.0, 10.0}, true, walks);
    CHECK(owner.walk && Close(owner.at.x, 150.0) && Close(owner.at.y, 0.0) && Close(owner.at.z, 10.0));
    CHECK(Close(owner.walkUnits, 250.0) && Close(std::abs(owner.faceYawDeg), 180.0));  // faces the centre, toward the player
    // Joining twice changes nothing.
    CHECK(cw::JoinCircle(two, 1, {150.0, 0.0, 10.0}, true, walks).already);
    // Someone else already within talking range (3.5 m) joins where it stands.
    cw::CircleSpot const inRange = cw::JoinCircle(ownerStays, 2, {100.0, 250.0, 0.0}, false, s);
    CHECK(!inRange.walk && Close(inRange.at.y, 250.0));
    // The one spoken to, already within 2.5 m: it stays where it is.
    cw::ConversationCircle near = cw::MakeCircle({0.0, 0.0, 0.0}, {180.0, 40.0, 0.0}, 2, s);
    cw::CircleSpot const stays = cw::JoinCircle(near, 1, {180.0, 40.0, 0.0}, true, s);
    CHECK(!stays.walk && !stays.tooFar && Close(stays.at.x, 180.0) && near.members.size() == 1);
    // Four people: places every 90 degrees from the player's. The owner (in front) holds the opposite one; a squadmate standing
    // off to the left (+Y) takes the left place, one to the right the right place: nobody crosses the circle.
    cw::ConversationCircle four = cw::MakeCircle({0.0, 0.0, 0.0}, {200.0, 0.0, 0.0}, 4, s);
    cw::JoinCircle(four, 1, {200.0, 0.0, 0.0}, true, s);
    cw::CircleSpot const left = cw::JoinCircle(four, 2, {-100.0, 500.0, 0.0}, false, s);
    CHECK(left.walk && Close(left.at.x, four.centre.x, 1e-6) && left.at.y > 0.0 && Close(left.at.y, four.radius, 1e-6));
    cw::CircleSpot const right = cw::JoinCircle(four, 3, {50.0, -420.0, 0.0}, false, s);
    CHECK(right.walk && right.at.y < 0.0 && Close(right.at.y, -four.radius, 1e-6));
    // A fifth, beyond the places the circle was made for: a free place a gap from everyone, never on another's.
    cw::CircleSpot const extra = cw::JoinCircle(four, 4, {300.0, 300.0, 0.0}, false, s);
    for (auto const& m : four.members) {
        if (m.id != 4) {
            CHECK(std::abs(std::remainder(extra.angleDeg - m.angleDeg, 360.0)) > 1.0);
        }
    }
    // Someone a step from its place joins where it stands; someone across the level stays out.
    cw::ConversationCircle three = cw::MakeCircle({0.0, 0.0, 0.0}, {150.0, 0.0, 0.0}, 3, s);
    cw::JoinCircle(three, 1, {150.0, 0.0, 0.0}, true, s);
    cw::Vec3 const place{three.centre.x + three.radius * std::cos(60.0 * 3.14159265358979323846 / 180.0),
        three.centre.y + three.radius * std::sin(60.0 * 3.14159265358979323846 / 180.0), 0.0};
    cw::CircleSpot const close = cw::JoinCircle(three, 2, {place.x + 20.0, place.y, 0.0}, false, s);
    CHECK(!close.walk && !close.tooFar && Close(close.at.x, place.x + 20.0));
    cw::CircleSpot const far = cw::JoinCircle(three, 3, {5000.0, 0.0, 0.0}, false, s);
    CHECK(far.tooFar && !far.walk && three.members.size() == 2);
    // Re-gathering (off by default: the player has a boundary instead): only once the player has walked off past 2.5 m and
    // stood still 2 s.
    cw::RegatherState rsOff;
    for (int i = 0; i < 40; ++i) {
        CHECK(!cw::ShouldRegather(rsOff, two, {300.0, 0.0, 0.0}, 0.1, s));
    }
    cw::CircleSettings follows = s;
    follows.regather = true;
    cw::RegatherState rs;
    CHECK(!cw::ShouldRegather(rs, two, {0.0, 0.0, 0.0}, 0.1, follows));
    for (int i = 0; i < 40; ++i) {
        CHECK(!cw::ShouldRegather(rs, two, {0.0, 0.0, 0.0}, 0.1, follows));  // still, but where it formed
    }
    CHECK(!cw::ShouldRegather(rs, two, {300.0, 0.0, 0.0}, 0.1, follows));     // walking away
    bool regathered = false;
    for (int i = 0; i < 25 && !regathered; ++i) {
        regathered = cw::ShouldRegather(rs, two, {300.0, 0.0, 0.0}, 0.1, follows);
    }
    CHECK(regathered && rs.stillFor >= 2.0);
    // Who speaks soon: entry 0 (the owner, -1, to the player) -> reply 0 -> entry 1 (Ashley, index 1, to Kaidan, index 2)
    // -> reply 1 -> entry 2 (Kaidan to the player); entry 0 -> reply 2 -> entry 3 (Wrex, index 3).
    cw::DialogGraph g;
    g.entries = {{-1, -2, {0, 2}}, {1, 2, {1}}, {2, -2, {}}, {3, -1, {}}};
    g.replyEntries = {{1}, {2}, {3}};
    std::vector<cw::Upcoming> const soon2 = cw::UpcomingPeople(g, 0, 2);
    CHECK(soon2.size() == 4);  // Ashley, Kaidan, Wrex and the owner (spoken to by Wrex), two lines away
    CHECK(soon2.size() == 4 && soon2[0].linesAway == 2);
    std::vector<cw::Upcoming> const soon4 = cw::UpcomingPeople(g, 0, 4);
    auto const kaidan = std::find_if(soon4.begin(), soon4.end(), [](cw::Upcoming const& u) { return u.index == 2; });
    CHECK(kaidan != soon4.end() && kaidan->linesAway == 2);  // spoken to two lines away (before speaking four lines away)
    CHECK(cw::UpcomingPeople(g, 0, 1).empty());                // the next line is the player's reply
    CHECK(cw::UpcomingPeople(g, 99, 4).empty() && cw::UpcomingPeople(g, 0, 0).empty());
    CHECK(cw::PlayerSoon(g, 0, 1));                            // a reply next
    CHECK(!cw::PlayerSoon(g, 3, 4));                           // Wrex to the owner, then nothing
    CHECK(cw::PlayerSoon(g, 2, 0));                            // Kaidan speaks to the player now
    // The squad's relaxed formation: the player at the origin looking along +X at someone 3 m away; two squadmates, one each
    // side about 1.7 m out and a little behind, facing about toward the one spoken to, setting off at different moments.
    std::vector<cw::FormationSpot> const squad = cw::SquadFormation({0.0, 0.0, 0.0}, {300.0, 0.0, 0.0}, 2, 170.0, 50.0, 7u);
    CHECK(squad.size() == 2);
    if (squad.size() == 2) {
        CHECK(squad[0].at.y > 120.0 && squad[1].at.y < -120.0);           // right (+Y) and left
        CHECK(squad[0].at.x < 0.0 && squad[1].at.x < 0.0 && squad[0].at.x > -100.0);  // a little behind
        CHECK(std::abs(squad[0].at.y + squad[1].at.y) > 0.1);             // not mirror images
        CHECK(squad[0].delaySeconds >= 0.5 && squad[1].delaySeconds > squad[0].delaySeconds + 0.4);
        CHECK(std::abs(std::remainder(squad[0].faceYawDeg - std::atan2(-squad[0].at.y, 300.0 - squad[0].at.x) * 57.29577951308232, 360.0)) <= 8.5);
    }
    // The same seed, the same formation; another seed, another.
    CHECK(Close(cw::SquadFormation({0.0, 0.0, 0.0}, {300.0, 0.0, 0.0}, 2, 170.0, 50.0, 7u)[0].at.x, squad[0].at.x));
    CHECK(!Close(cw::SquadFormation({0.0, 0.0, 0.0}, {300.0, 0.0, 0.0}, 2, 170.0, 50.0, 8u)[0].at.x, squad[0].at.x));
    // Each squadmate takes the spot on its own side: one standing behind-left and one behind-right of the player keep their sides
    // (Khalisah's interview, 2026-11-12: by index they swapped, crossing behind the player).
    if (squad.size() == 2) {
        std::vector<int> const sides = cw::AssignSpots({{-110.0, -60.0, 0.0}, {-110.0, 60.0, 0.0}}, squad);
        CHECK(sides.size() == 2 && sides[0] == 1 && sides[1] == 0);  // the one on the left (-Y) takes the left spot
        std::vector<int> const kept = cw::AssignSpots({{-50.0, 160.0, 0.0}, {-50.0, -160.0, 0.0}}, squad);
        CHECK(kept.size() == 2 && kept[0] == 0 && kept[1] == 1);
    }
    // The squad's step-up (Tali's re-introduction, ME2 2026-12-03): the player at the origin, the focus 3 m along +X; Jacob 161 deg
    // and Miranda 146 deg round step up past 120; one at the shoulder (90) and the formation's own spots (about 106) do not, so a
    // squadmate the step-up walked never asks again.
    {
        cw::Vec3 const me{0.0, 0.0, 0.0}, focus{300.0, 0.0, 0.0};
        auto const at = [](double deg, double m) {
            return cw::Vec3{std::cos(deg / 57.29577951308232) * m * 100.0, std::sin(deg / 57.29577951308232) * m * 100.0, 0.0};
        };
        CHECK(cw::SquadStepsUp(me, focus, at(-161.0, 1.3), 120.0));
        CHECK(cw::SquadStepsUp(me, focus, at(146.0, 1.1), 120.0));
        CHECK(!cw::SquadStepsUp(me, focus, at(90.0, 1.5), 120.0));
        CHECK(std::abs(cw::OffFocusDeg(me, focus, at(-161.0, 1.3)) - 161.0) < 0.01);
        for (cw::FormationSpot const& spot : cw::SquadFormation(me, focus, 2, 170.0, 50.0, 7u)) {  // a squad is two in every game
            CHECK(!cw::SquadStepsUp(me, focus, spot.at, 120.0));
        }
        CHECK(!cw::SquadStepsUp(me, focus, me, 120.0));  // on the player's own place: no bearing, no step
    }
    CHECK(cw::AssignSpots({}, squad).empty());
    // Walkers set off one after another.
    CHECK(cw::StaggerSeconds(0, s) == 0.0 && Close(cw::StaggerSeconds(2, s), 1.2));
    // The scenes whose authored places matter: Kirrahe's camp, and any named in [Cinematics] worldStaged.
    CHECK(cw::IsStagedScene("BioConversation jug20_sal_captainkirrahe_D.jug20_sal_captainkirrahe_dlg"));
    CHECK(!cw::IsStagedScene("sta20_avina_keeper_dlg"));
    CHECK(cw::IsStagedScene("sta20_avina_keeper_dlg", " nor10_comm_room , sta20_avina_keeper"));
    CHECK(!cw::IsStagedScene("sta20_avina_keeper_dlg", "nor10_comm_room,"));
}

void TestMarkWalk() {
    cw::Vec3 const standing{100.0, 200.0, 50.0};
    cw::Vec3 const mark{250.0, 200.0, 50.0};
    cw::MarkWalk walk;
    CHECK(walk.Phase() == cw::WalkPhase::Idle);
    CHECK(!walk.StartIfSettled(standing, 10.0, 2.5, 50.0));  // no placement, no walk

    walk.Jump(mark, standing, 10.0, 50.0);
    CHECK(Close(walk.Wanted().x, 250.0) && Close(walk.WantedAtS(), 10.0));
    CHECK(walk.Phase() == cw::WalkPhase::Waiting);
    CHECK(!walk.StartIfSettled(standing, 12.499, 2.5, 50.0));
    CHECK(walk.StartIfSettled(standing, 12.5, 2.5, 50.0));  // exact settle boundary
    CHECK(walk.Phase() == cw::WalkPhase::Walking);
    CHECK(!walk.StartIfSettled(standing, 20.0, 2.5, 50.0));  // start once
    walk.End();
    CHECK(!walk.StartIfSettled(standing, 30.0, 2.5, 50.0));  // arrival/timeout consumes the request

    // Every newer placement restarts the clock, including the SAME mark.
    walk.Jump(mark, standing, 30.0, 50.0);
    walk.Jump(mark, standing, 32.0, 50.0);
    CHECK(Close(walk.WantedAtS(), 32.0));
    CHECK(!walk.StartIfSettled(standing, 32.5, 2.5, 50.0));
    walk.Jump({100.0, 400.0, 50.0}, standing, 34.0, 50.0);
    CHECK(!walk.StartIfSettled(standing, 36.499, 2.5, 50.0));
    CHECK(walk.StartIfSettled(standing, 36.5, 2.5, 50.0));
    CHECK(Close(walk.Wanted().y, 400.0));

    // A newer mark interrupts a running walk; a return to where the actor stands cancels either phase.
    walk.Jump(mark, standing, 37.0, 50.0);
    CHECK(walk.Phase() == cw::WalkPhase::Waiting);
    walk.Jump(standing, standing, 38.0, 50.0);
    CHECK(walk.Phase() == cw::WalkPhase::Idle);
    CHECK(!walk.StartIfSettled(standing, 100.0, 2.5, 50.0));
    walk.Jump(mark, standing, 100.0, 50.0);
    CHECK(walk.StartIfSettled(standing, 102.5, 2.5, 50.0));
    cw::Vec3 const halfway{180.0, 200.0, 50.0};
    walk.Jump({210.0, 200.0, 50.0}, halfway, 103.0, 50.0);
    CHECK(walk.Phase() == cw::WalkPhase::Idle);  // within 0.5 m of its CURRENT place

    // Strict minimum distance, including vertical distance; zero dwell can start at once.
    walk.Jump({150.0, 200.0, 50.0}, standing, 104.0, 50.0);
    CHECK(walk.Phase() == cw::WalkPhase::Idle);
    walk.Jump({100.0, 200.0, 100.01}, standing, 104.0, 50.0);
    CHECK(walk.StartIfSettled(standing, 104.0, 0.0, 50.0));

    // The actor can move on its own during the wait: re-check the distance when deciding.
    walk.Jump(mark, standing, 110.0, 50.0);
    CHECK(!walk.StartIfSettled({240.0, 200.0, 50.0}, 112.5, 2.5, 50.0));
    CHECK(walk.Phase() == cw::WalkPhase::Idle);
    // Anderson's out/back requests every line never settle into a walk.
    for (int i = 0; i < 13; ++i) {
        double const now = 120.0 + i * 2.0;
        walk.Jump(mark, standing, now, 50.0);
        CHECK(!walk.StartIfSettled(standing, now + 0.9, 2.5, 50.0));
        walk.Jump(standing, standing, now + 1.0, 50.0);
        CHECK(!walk.StartIfSettled(standing, now + 1.9, 2.5, 50.0));
    }
    // Plans belong to individual actors.
    cw::MarkWalk other;
    other.Jump(mark, standing, 150.0, 50.0);
    walk.Jump(mark, standing, 152.0, 50.0);
    CHECK(other.StartIfSettled(standing, 152.5, 2.5, 50.0));
    CHECK(!walk.StartIfSettled(standing, 152.5, 2.5, 50.0));
}

void TestWalkStep() {
    // Review game#2: 0.25 s at 140 units/s is legitimate travel, even past the 30-unit teleport threshold.
    CHECK(Close(cw::BeyondWalk({}, {35, 0, 0}, {300, 0, 0}, 140, .25), 0));
    CHECK(Close(cw::BeyondWalk({}, {10, 0, 0}, {300, 0, 0}, 140, .25), 0)); // collision shortened it
    CHECK(cw::BeyondWalk({}, {65, 0, 0}, {300, 0, 0}, 140, .25) >= 30); // too far
    CHECK(cw::BeyondWalk({}, {0, 35, 0}, {300, 0, 0}, 140, .25) >= 30); // wrong direction
    CHECK(cw::BeyondWalk({}, {-35, 0, 0}, {300, 0, 0}, 140, .25) >= 30);
    CHECK(Close(cw::BeyondWalk({}, {35, 0, 0}, {300, 0, 0}, 140, 0), 35));
    CHECK(Close(cw::BeyondWalk({}, {35, 0, 0}, {10, 0, 0}, 140, .25), 25)); // no allowance past the mark
    // 1.4 m/s at 100 units/m; a diagonal 3D step keeps that speed.
    cw::WalkStep const step = cw::StepTowardMark({}, {300.0, 400.0, 0.0}, 140.0, 0.1);
    CHECK(!step.arrived && Close(step.place.x, 8.4) && Close(step.place.y, 11.2));
    CHECK(Close(std::hypot(step.velocity.x, step.velocity.y, step.velocity.z), 140.0));
    cw::WalkStep const finalStep = cw::StepTowardMark({295.0, 400.0, 0.0}, {300.0, 400.0, 0.0}, 140.0, 0.1);
    CHECK(finalStep.arrived && Close(finalStep.place.x, 300.0) && Close(finalStep.velocity.x, 50.0));
    cw::WalkStep const arrived = cw::StepTowardMark(finalStep.place, finalStep.place, 140.0, 0.1);
    CHECK(arrived.arrived && Close(arrived.velocity.x, 0.0));
    CHECK(Close(cw::StepTowardMark({}, {300.0, 0.0, 0.0}, 140.0, 0.0).place.x, 0.0));
    CHECK(Close(cw::StepTowardMark({}, {300.0, 0.0, 0.0}, 0.0, 0.1).place.x, 0.0));
    CHECK(Close(cw::StepTowardMark({}, {0.0, 0.0, -100.0}, 140.0, 0.1).place.z, -14.0));
    // The AI's enable counters: raised to exactly 1 for a walk, never touched when already on.
    CHECK(cw::AiEnableDeficit(1) == 0);
    CHECK(cw::AiEnableDeficit(3) == 0);
    CHECK(cw::AiEnableDeficit(0) == 1);
    CHECK(cw::AiEnableDeficit(-2) == 3);  // switched off three times: 1 after the walk's rise, -2 again after it
    // A mark worth walking: far (1.5 m), or a step ahead (within 60 degrees); a step back or aside keeps its place.
    CHECK(cw::WalkWorthIt(200.0, 180.0, 150.0, 60.0));
    CHECK(cw::WalkWorthIt(90.0, 30.0, 150.0, 60.0));
    CHECK(!cw::WalkWorthIt(95.0, 179.0, 150.0, 60.0));   // the ceremony's step back
    CHECK(!cw::WalkWorthIt(80.0, -90.0, 150.0, 60.0));   // a step aside
    CHECK(cw::WalkWorthIt(80.0, 350.0, 150.0, 60.0));    // -10 degrees, wrapped
    // The host's trust in the mod's word: 1.5 s whatever happens; past it only while the tick after the publish still runs (a
    // stall), never past 10 s; once a whole tick went by without a word, it's old.
    CHECK(cw::StillFresh(1400, 50, 1500, 10000));
    CHECK(cw::StillFresh(1600, 1, 1500, 10000));
    CHECK(cw::StillFresh(1600, 0, 1500, 10000));
    CHECK(!cw::StillFresh(1600, 2, 1500, 10000));
    CHECK(!cw::StillFresh(10001, 1, 1500, 10000));
    // A ride: 40 units a tick after 38 the tick before is motion (the tram); the same step after a still tick is a teleport; a
    // walk's steps are under a jump anyway; a 1,141 m jump is never a ride, nor a step right after it.
    CHECK(cw::IsRideStep(40.0, 38.0, 30.0));
    CHECK(!cw::IsRideStep(40.0, 0.0, 30.0));
    CHECK(!cw::IsRideStep(4.0, 4.0, 30.0));
    CHECK(!cw::IsRideStep(114154.0, 40.0, 30.0));
    CHECK(!cw::IsRideStep(40.0, 114154.0, 30.0));
    // A provisional moment: a track makes it one at any time; the first quarter second always waits; after it a camera of the
    // cutscene's own ends it (the krogan's entrance), the player's own camera waits on (Noveria's black screen and move, 3.3 s)
    // until 6 s.
    CHECK(cw::StepProvisional(true, true, 5.0) == cw::Provisional::Moment);
    CHECK(cw::StepProvisional(false, true, 0.1) == cw::Provisional::Wait);
    CHECK(cw::StepProvisional(false, true, 0.3) == cw::Provisional::NotOne);
    CHECK(cw::StepProvisional(false, false, 3.3) == cw::Provisional::Wait);
    CHECK(cw::StepProvisional(false, false, 6.1) == cw::Provisional::NotOne);
    // Re-facing for the player: never while the player stands at Shepard's mark, never for someone seated.
    CHECK(!cw::MayReface(1.0, 55.0));     // Joker: the player at the mark behind him, and he is seated
    CHECK(!cw::MayReface(1.0, 76.0));     // standing, but the player is where the stage composed Shepard
    CHECK(!cw::MayReface(300.0, 55.0));   // the player walked off: still seated
    CHECK(cw::MayReface(300.0, 76.0));    // standing, the player away from the mark: the rule decides
    CHECK(cw::MayReface(101.0, 62.0));
    // A flowed line's subtitle: a new line at once, the same one again every 0.25 s, nothing when off or with subtitles hidden.
    cw::BarkSubtitleState subs;
    CHECK(cw::ShowBarkSubtitle(subs, true, 0, 7, 10.0, 0.25));
    CHECK(!cw::ShowBarkSubtitle(subs, true, 0, 7, 10.1, 0.25));
    CHECK(cw::ShowBarkSubtitle(subs, true, 0, 7, 10.3, 0.25));
    CHECK(cw::ShowBarkSubtitle(subs, true, 0, 9, 10.31, 0.25));   // the next line at once
    CHECK(!cw::ShowBarkSubtitle(subs, true, 1, 9, 11.0, 0.25));   // the player's option hides subtitles
    CHECK(!cw::ShowBarkSubtitle(subs, false, 0, 9, 11.0, 0.25));  // the setting off
    CHECK(!cw::ShowBarkSubtitle(subs, true, 0, 0, 11.0, 0.25));   // no text
    CHECK(cw::ShowBarkSubtitle(subs, true, 0, 9, 11.0, 0.25));    // back: at once
}

// Shepard's authored body apart from the player in a moment (research/85 section 2): hidden after 0.2 s past 1 m, shown again
// after 0.5 s within 0.6 m; a moment's flicker either way changes nothing.
void TestAwayBody() {
    cw::AwayBody s;
    CHECK(!cw::StepAwayBody(s, 0.5, 0.1) && !s.hidden);           // with the player
    CHECK(!cw::StepAwayBody(s, 3.5, 0.1) && !s.hidden);           // apart (the transmission: 3-4 m), 0.1 s
    CHECK(!cw::StepAwayBody(s, 0.5, 0.1) && !s.hidden);           // back: the count starts again
    CHECK(!cw::StepAwayBody(s, 3.5, 0.15) && !s.hidden);
    CHECK(cw::StepAwayBody(s, 3.5, 0.1) && s.hidden);             // 0.25 s apart: hidden
    CHECK(!cw::StepAwayBody(s, 0.8, 1.0) && s.hidden);            // 0.8 m: not back yet (hysteresis)
    CHECK(!cw::StepAwayBody(s, 0.4, 0.3) && s.hidden);            // back 0.3 s
    CHECK(cw::StepAwayBody(s, 0.4, 0.3) && !s.hidden);            // 0.6 s: shown
}

void TestWalkAlong() {
    cw::WalkAlongSettings const c;  // pause past 3 m, resume within 1.5 m, 120 s at most
    // Nobody beside Shepard: a walk of his own never waits.
    {
        cw::WalkAlongState s;
        CHECK(cw::StepWalkAlong(s, 800.0, 0, false, 0.1, c) == cw::WalkAlongStep::Nothing);
        CHECK(!s.paused);
    }
    // Anderson beside him, the player 4 m behind: paused; 2 m behind: still paused (hysteresis); 1 m: on again.
    {
        cw::WalkAlongState s;
        CHECK(cw::StepWalkAlong(s, 250.0, 1, false, 0.1, c) == cw::WalkAlongStep::Nothing);
        CHECK(cw::StepWalkAlong(s, 400.0, 1, false, 0.1, c) == cw::WalkAlongStep::Pause);
        CHECK(s.paused && s.pauses == 1);
        CHECK(cw::StepWalkAlong(s, 200.0, 1, false, 0.1, c) == cw::WalkAlongStep::Nothing);
        CHECK(cw::StepWalkAlong(s, 100.0, 1, false, 0.1, c) == cw::WalkAlongStep::Resume);
        CHECK(!s.paused && s.pausedTotalS > 0.15);
    }
    // A line playing: the pause waits for its end, said once.
    {
        cw::WalkAlongState s;
        CHECK(cw::StepWalkAlong(s, 400.0, 2, true, 0.1, c) == cw::WalkAlongStep::WaitLine);
        CHECK(cw::StepWalkAlong(s, 420.0, 2, true, 0.1, c) == cw::WalkAlongStep::Nothing);
        CHECK(!s.paused && s.waitingLine);
        CHECK(cw::StepWalkAlong(s, 430.0, 2, false, 0.1, c) == cw::WalkAlongStep::Pause);
    }
    // The companions gone (the walk's end): on again.
    {
        cw::WalkAlongState s;
        CHECK(cw::StepWalkAlong(s, 400.0, 1, false, 0.1, c) == cw::WalkAlongStep::Pause);
        CHECK(cw::StepWalkAlong(s, 400.0, 0, false, 0.1, c) == cw::WalkAlongStep::Resume);
    }
    // A pause that runs out goes on and does not come back this walk.
    {
        cw::WalkAlongSettings shortPause = c;
        shortPause.maxPauseS = 1.0;
        cw::WalkAlongState s;
        CHECK(cw::StepWalkAlong(s, 400.0, 1, false, 0.1, shortPause) == cw::WalkAlongStep::Pause);
        cw::WalkAlongStep last = cw::WalkAlongStep::Nothing;
        for (int i = 0; i < 12 && last != cw::WalkAlongStep::Resume; ++i) {
            last = cw::StepWalkAlong(s, 400.0, 1, false, 0.1, shortPause);
        }
        CHECK(last == cw::WalkAlongStep::Resume && s.gaveUp);
        CHECK(cw::StepWalkAlong(s, 600.0, 1, false, 0.1, shortPause) == cw::WalkAlongStep::Nothing);
    }
}

// A place the player can't walk to (ME3's Earth, the owner's reports of 2026-12-20 and -22).
void TestOutOfReach() {
    CHECK(cw::OutOfReach(885.0, -3112.0));    // the slide: 31 m below, 8.9 m away
    CHECK(cw::OutOfReach(2680.0, -3112.0));   // ... and once the scene moved him on
    CHECK(!cw::OutOfReach(1035.0, -87.0));    // a step down 10 m away
    CHECK(!cw::OutOfReach(800.0, 450.0));     // up a flight of stairs
    CHECK(cw::OutOfReach(100.0, 300.0));      // a balcony over the player's head
    // Sliding down: watched to its end, joined 0.3 s after he came to rest, once.
    {
        cw::ReachState s;
        double height = 0.0;
        for (int i = 0; i < 100; ++i) {
            height -= 10.0;
            CHECK(!cw::StepReach(s, 300.0, height, -10.0, false, 0.011));
        }
        int joined = 0, at = -1;
        for (int i = 0; i < 60 && joined == 0; ++i) {
            if (cw::StepReach(s, 300.0, height, 0.0, false, 0.011)) ++joined, at = i;
        }
        CHECK(joined == 1 && at >= 26 && at <= 28);
        CHECK(!cw::StepReach(s, 0.0, 0.0, 0.0, false, 0.011) && s.restS == 0.0);
    }
    // Held only once he is down there already: at once. The same floor: never.
    {
        cw::ReachState s;
        CHECK(cw::StepReach(s, 885.0, -3112.0, 0.0, true, 0.011));
        CHECK(!cw::StepReach(s, 885.0, -20.0, 0.0, true, 0.011));
    }
}

void TestBlockedWalk() {
    // Pushing at a ledge 4 m short of him: 2.5 s, then the view joins him.
    {
        cw::BlockedWalkState s;
        double t = 0.0;
        while (t < 10.0 && !cw::StepBlockedWalk(s, true, 400.0, true, 0.1)) t += 0.1;
        CHECK(t > 2.2 && t < 2.7);
    }
    // Standing, or walking up to him from far off: waited for.
    {
        cw::BlockedWalkState s;
        for (int i = 0; i < 600; ++i) CHECK(!cw::StepBlockedWalk(s, true, 400.0, false, 0.1));
        double gap = 2700.0;
        for (int i = 0; i < 180; ++i) CHECK(!cw::StepBlockedWalk(s, true, gap -= 14.0, true, 0.1));
    }
    // Held up for a moment on the way: a metre nearer starts the count over; no pause, no count.
    {
        cw::BlockedWalkState s;
        for (int i = 0; i < 20; ++i) CHECK(!cw::StepBlockedWalk(s, true, 900.0, true, 0.1));
        CHECK(!cw::StepBlockedWalk(s, true, 780.0, true, 0.1) && s.blockedS == 0.0);
        for (int i = 0; i < 20; ++i) CHECK(!cw::StepBlockedWalk(s, true, 780.0, true, 0.1));
        CHECK(!cw::StepBlockedWalk(s, false, 780.0, true, 0.1) && s.blockedS == 0.0);
    }
    cw::Vec3 const from{0.0, 0.0, 0.0};
    CHECK(cw::PushesToward(0.0, 1.0, 0.0, from, {500.0, 0.0, 0.0}));     // ahead, looking along +X
    CHECK(cw::PushesToward(1.0, 0.0, 0.0, from, {0.0, 500.0, 0.0}));     // the stick right: +Y
    CHECK(!cw::PushesToward(0.0, -1.0, 0.0, from, {500.0, 0.0, 0.0}));   // away
    CHECK(!cw::PushesToward(0.0, 0.2, 0.0, from, {500.0, 0.0, 0.0}));    // hardly pushed
    CHECK(cw::PushesToward(0.0, 1.0, 90.0, from, {0.0, 500.0, 0.0}));    // turned to look at him
}

void TestLatest() {
    cw::Reset();
    CHECK(!cw::Latest().has_value());
    cw::State s;
    s.active = 1;
    s.conversation = 7;
    s.subtitle = 1;
    cw::Publish(s);
    auto const got = cw::Latest();
    CHECK(got.has_value() && got->conversation == 7 && got->size == sizeof(cw::State) && got->sequence > 0 && got->timeMs > 0);
    s.active = 0;  // the mod's state when the conversation leaves the world: nothing shown
    cw::Publish(s);
    CHECK(!cw::Latest().has_value());
    CHECK(!cw::Armed());                               // ... and not armed either
    s.holdPad[0] = 1;                                  // on foot, armed: no scene, but one that begins now is the mod's
    cw::Publish(s);
    CHECK(!cw::Latest().has_value() && cw::Armed());
    s.active = 1;
    cw::Publish(s);
    CHECK(cw::Latest().has_value() && !cw::Armed());   // a scene in the world is not "coming"
    CHECK(!cw::HandingOver());
    s.active = 0;                                      // the conversation just ended in the world: a GUI screen may follow
    s.holdPad[0] = 0;
    s.holdPad[1] = 1;
    cw::Publish(s);
    CHECK(cw::HandingOver() && !cw::Armed() && !cw::Latest().has_value());
    s.active = 1;                                      // handing over means nothing while a scene is shown
    cw::Publish(s);
    CHECK(!cw::HandingOver());
    cw::Reset();
    CHECK(!cw::Armed());
    CHECK(!cw::HandingOver());
    CHECK(!cw::Latest().has_value());
}

} // namespace

// The floor marker (cw::StepMarker): only in a scene with a need, fades in, out once the player stands in it, back when he walks
// off again, the need's order, out after the need passes.
void TestFloorMarker() {
    cw::MarkerState st;
    cw::MarkerFacts f;
    f.player = {0, 0, 0};
    f.walkEnd = cw::Vec3{300, 0, 0};
    cw::Marker m = cw::StepMarker(st, f, 0.1);
    CHECK(m.alpha == 0.0 && m.need == cw::MarkerNeed::None);  // an ordinary scene, or none: nothing
    f.scene = true;
    m = cw::StepMarker(st, f, 0.1);
    CHECK(m.changed && m.need == cw::MarkerNeed::WalkEnd && std::abs(m.alpha - 0.25) < 1e-9);
    m = cw::StepMarker(st, f, 0.35);
    CHECK(!m.changed && m.alpha == 1.0 && m.at.x == 300.0);
    f.blackMove = cw::Vec3{0, 500, 0};
    m = cw::StepMarker(st, f, 0.1);
    CHECK(m.changed && m.need == cw::MarkerNeed::BlackMove && m.at.y == 500.0);
    f.waits = cw::Vec3{-400, 0, 0};
    m = cw::StepMarker(st, f, 0.1);
    CHECK(m.changed && m.need == cw::MarkerNeed::Waits);
    f.waits.reset();
    f.blackMove.reset();
    m = cw::StepMarker(st, f, 0.1);
    CHECK(m.changed && m.need == cw::MarkerNeed::WalkEnd);
    f.walkEnd = cw::Vec3{310, 5, 0};  // the walk's end refined a little: the same marker
    m = cw::StepMarker(st, f, 0.1);
    CHECK(!m.changed && m.at.x == 310.0);
    f.player = {290, 0, 0};  // standing in it (within 0.3 m): it fades out
    m = cw::StepMarker(st, f, 0.25);
    CHECK(m.alpha < 1.0 && st.stoodIn);
    m = cw::StepMarker(st, f, 1.0);
    CHECK(m.alpha == 0.0 && m.need == cw::MarkerNeed::WalkEnd);
    f.player = {350, 0, 0};  // 0.4 m off it: still in (hysteresis)
    m = cw::StepMarker(st, f, 0.5);
    CHECK(m.alpha == 0.0);
    f.player = {400, 0, 0};  // walked off it: back
    m = cw::StepMarker(st, f, 0.5);
    CHECK(m.alpha == 1.0 && !st.stoodIn);
    f.walkEnd.reset();  // the need passes: it fades out, then forgets
    m = cw::StepMarker(st, f, 0.25);
    CHECK(m.alpha == 0.5 && m.need == cw::MarkerNeed::WalkEnd);
    m = cw::StepMarker(st, f, 0.25);
    m = cw::StepMarker(st, f, 0.1);
    CHECK(m.alpha == 0.0 && m.need == cw::MarkerNeed::None);
    f.walkEnd = cw::Vec3{300, 0, 0};
    f.scene = false;  // out of the scene: nothing
    m = cw::StepMarker(st, f, 1.0);
    CHECK(m.alpha == 0.0);
    CHECK(std::string(cw::Name(cw::MarkerNeed::WalkEnd)).find("walk") != std::string::npos);
}

// The eyes in a held scene (research/69 item 44, research/le2-conversations-in-world.md section 7): the drawn centre brought to
// the floor plus the player's eye at 1 m/s under the opening, 0.3 m/s after, not within 1 cm, not without a standing eye; the eye
// from the head bone learned on foot only at the recenter point and inside the sanity box.
void TestEyes() {
    cw::EyeHeightFacts f;
    f.floorZ = 1000.0;
    f.eyeM = 1.80;
    f.drawnZ = 1190.0;  // 1.90 m over the floor: 10 cm high
    f.unitsPerMeter = 100.0;
    f.dtS = 0.05;
    f.opening = true;
    CHECK(std::abs(cw::EyeHeightStep(f) - -5.0) < 1e-9);  // 1 m/s: 5 units in 0.05 s, down
    f.opening = false;
    CHECK(std::abs(cw::EyeHeightStep(f) - -1.5) < 1e-9);  // 0.3 m/s after the opening
    f.drawnZ = 1180.5;
    CHECK(cw::EyeHeightStep(f) == 0.0);  // within 1 cm
    f.drawnZ = 1150.0;  // 30 cm low (the eyes inside the shoulders): up
    CHECK(cw::EyeHeightStep(f) > 0.0);
    f.dtS = 5.0;  // a long tick is clamped to 0.1 s
    CHECK(std::abs(cw::EyeHeightStep(f) - 3.0) < 1e-9);
    f.eyeM = 0.0;  // the fake headset's floor: no standing eye, nothing
    CHECK(cw::EyeHeightStep(f) == 0.0);
    f.eyeM = 3.5;
    CHECK(cw::EyeHeightStep(f) == 0.0);

    // The live audit's eye-height rule, the three games' (research/69 item 50): the headset's eye, else Shepard's at the body's
    // size; 0.3 m off for a second in all trips it; the largest error signed.
    CHECK(cw::AuditEyeM(1.869, 1.62, 1.1) == 1.869);
    CHECK(std::abs(*cw::AuditEyeM(0.0, 1.62, 1.1) - 1.782) < 1e-9);  // the fake headset's floor reading 0: Shepard's eyes, scaled
    CHECK(std::abs(*cw::AuditEyeM(2.9, 1.62, 1.0) - 1.62) < 1e-9);   // no standing eye over 2.5 m
    CHECK(!cw::AuditEyeM(std::nullopt, std::nullopt, 1.0));
    CHECK(!cw::AuditEyeM(std::nullopt, 1.62, 0.0));
    cw::EyeHeightAudit audit;
    CHECK(!cw::EyeHeightAuditStep(audit, 1205.0, 1000.0, std::nullopt, 100.0, 0.1));  // no expected eye: nothing counted
    CHECK(audit.checkedS == 0.0);
    auto v = cw::EyeHeightAuditStep(audit, 1000.0 + 205.0, 1000.0, 2.05, 100.0, 0.1);  // 2.05 m drawn at 2.05 m: on
    CHECK(v && std::abs(v->offM) < 1e-9 && !v->trip && std::abs(audit.checkedS - 0.1) < 1e-9);
    v = cw::EyeHeightAuditStep(audit, 1000.0 + 186.9 + 73.2, 1000.0, 1.869, 100.0, 0.5);  // the +0.73 m walk-in opening (ME1, 2026-11-30)
    CHECK(v && std::abs(v->offM - 0.732) < 1e-9 && !v->trip && std::abs(audit.offS - 0.5) < 1e-9);
    v = cw::EyeHeightAuditStep(audit, 1000.0 + 186.9 - 40.0, 1000.0, 1.869, 100.0, 0.5);  // sunk 0.40 m: a second off in all
    CHECK(v && v->trip && std::abs(audit.offMaxM - 0.732) < 1e-9);
    v = cw::EyeHeightAuditStep(audit, 1000.0 + 186.9 + 29.0, 1000.0, 1.869, 100.0, 0.5);  // 0.29 m: under the rule's 0.3
    CHECK(v && std::abs(audit.offS - 1.0) < 1e-9);
    cw::EyeHeightAudit metric;  // the drawn world's own units (metric stereo's)
    v = cw::EyeHeightAuditStep(metric, 50.0 * 2.0, 0.0, 1.869, 50.0, 0.1);
    CHECK(v && std::abs(v->offM - (2.0 - 1.869)) < 1e-9);

    cw::EyeFromHead e;
    CHECK(!e.learned && cw::EyeFromHeadOr(e, {8.9, 1.7, 29.3}).z == 29.3);  // ME1's constant as the fallback
    CHECK(!cw::NoteEyeFromHead(e, {24.0, -1.0, 13.0}, 30.0));                 // leaning: the body follower is in it
    CHECK(!cw::NoteEyeFromHead(e, {200.0, 0.0, 13.0}, 0.0));                 // a camera far from his head (a cutscene's)
    CHECK(!cw::NoteEyeFromHead(e, {24.0, 0.0, -80.0}, 0.0));
    CHECK(cw::NoteEyeFromHead(e, {24.0, -1.0, 13.0}, 2.0));                  // the first sample taken whole
    CHECK(e.learned && e.samples == 1 && e.eye.x == 24.0 && e.eye.z == 13.0);
    CHECK(cw::NoteEyeFromHead(e, {34.0, -1.0, 23.0}, 0.0));                  // later ones smoothed
    CHECK(std::abs(e.eye.x - 24.5) < 1e-9 && std::abs(e.eye.z - 13.5) < 1e-9);
    CHECK(cw::EyeFromHeadOr(e, {8.9, 1.7, 29.3}).x == e.eye.x);

    // The eyes stand-in: default (onUnits 0) always uses the drawn-eyes target regardless of flat gap; an explicit threshold keeps
    // ME1's hysteresis (50 units on, 35 off).
    CHECK(cw::EyesStandIn(false, 0.0));
    CHECK(cw::EyesStandIn(false, 17.0));
    CHECK(cw::EyesStandIn(false, std::nan("")));
    cw::EyesStandInLimits const gapLimits{50.0, 35.0};
    CHECK(!cw::EyesStandIn(false, 17.0, gapLimits));
    CHECK(!cw::EyesStandIn(false, 50.0, gapLimits));
    CHECK(cw::EyesStandIn(false, 51.0, gapLimits));
    CHECK(cw::EyesStandIn(true, 40.0, gapLimits));   // hysteresis: still away
    CHECK(!cw::EyesStandIn(true, 35.0, gapLimits));  // with him again
    CHECK(!cw::EyesStandIn(true, std::nan(""), gapLimits));

    // The view sits with him (ME1's StepSeat numbers): standing learns 75 units; 15 under it he sits and the view follows his
    // head down at 1 m/s outside 4 units; 8 under standing he is up again and the view comes up; crouched never sits.
    cw::SeatState seat;
    cw::SeatStep st = cw::StepSeat(seat, {0, 0, 175}, 75.0, false, 0.05);
    CHECK(!st.sat && seat.haveStand && seat.standUnits == 75.0 && st.move.z == 0.0);
    st = cw::StepSeat(seat, {0, 0, 140}, 40.0, true, 0.05);  // a crouch is no seat
    CHECK(!st.sat && !seat.on);
    st = cw::StepSeat(seat, {0, 10, 140}, 40.0, false, 0.05);
    CHECK(st.sat && seat.on && std::abs(st.move.z - -4.81) < 0.05);  // 5 units in 0.05 s toward his head
    double down = st.move.z;
    for (int i = 0; i < 40; ++i) down += cw::StepSeat(seat, {0, 10, 140}, 40.0, false, 0.05).move.z;
    CHECK(std::abs(down - (140.0 - 175.0)) < 4.5 && seat.on);  // there (within the deadband): it rests on his head
    st = cw::StepSeat(seat, {0, 0, 172}, 72.0, false, 0.05);
    CHECK(st.stood && !seat.on && st.move.z > 0.0);  // up again: the view comes up with him
    cw::SeatState fresh;  // no standing sample: under 62 sits
    CHECK(cw::StepSeat(fresh, {0, 0, 150}, 55.0, false, 0.05).sat);

    // The seat is the scene's (the owner, 2026-12-01, Jacob's meeting on Lazarus): a seat whose scene place is farther than "where he
    // stands" takes the player there under the seat's dip; nearer, unknown, another deck or not finite: he sits where he stands.
    {
        auto at = [](bool known, double flat, double rise) { return cw::SeatAtScenePlace(cw::SeatPlaceFacts{known, flat, rise}); };
        CHECK(at(true, 800.0, 0.0));                  // Jacob's meeting: 8 m off, the same floor
        CHECK(!at(true, 150.0, 0.0));                 // within "where he stands" (1.5 m): sits where he stands
        CHECK(at(true, 151.0, -40.0));                // just past it, a step down
        CHECK(!at(false, 800.0, 0.0));                // the scene's place not known
        CHECK(!at(true, 800.0, 700.0));               // another deck: not this rule's
        CHECK(!at(true, std::nan(""), 0.0) && !at(true, 800.0, std::numeric_limits<double>::infinity()));
        cw::OpeningLimits wide;
        wide.stayUnits = 900.0;
        CHECK(!cw::SeatAtScenePlace(cw::SeatPlaceFacts{true, 800.0, 0.0}, wide));  // the limits are the opening's
    }

    // The screen to the world after a movie (report 2026-11-29-204442, ME2's Lazarus shuttle): only a conversation the load guard
    // alone left on the screen, in the same world, once nothing streams and the world has been drawn 2 s, 2 s into it.
    {
        auto facts = [](bool guardOnly, bool sameWorld, bool streaming, double drawnS, double sinceS) {
            cw::AfterLoadFacts f;
            f.guardOnly = guardOnly;
            f.sameWorld = sameWorld;
            f.worldKnown = true;
            f.streaming = streaming;
            f.drawnS = drawnS;
            f.sinceOpenS = sinceS;
            return f;
        };
        auto decide = [&](bool guardOnly, bool sameWorld, bool streaming, double drawnS, double sinceS) {
            return cw::DecideAfterLoad(facts(guardOnly, sameWorld, streaming, drawnS, sinceS));
        };
        CHECK(decide(true, true, false, 2.0, 2.0) == cw::AfterLoad::Hand);     // the shuttle after its movie
        CHECK(decide(true, true, false, 1.9, 9.0) == cw::AfterLoad::Wait);     // the world not drawn long enough
        CHECK(decide(true, true, false, 9.0, 1.0) == cw::AfterLoad::Wait);     // too early in the conversation
        CHECK(decide(true, true, true, 9.0, 9.0) == cw::AfterLoad::Wait);      // a streamed level still loading
        CHECK(decide(true, false, false, 9.0, 9.0) == cw::AfterLoad::Never);   // another world: a save's load (the docking officer)
        CHECK(decide(false, true, false, 9.0, 9.0) == cw::AfterLoad::Never);   // the presence or acted-on rules put it there
        CHECK(decide(true, true, false, std::nan(""), 9.0) == cw::AfterLoad::Wait);
        cw::AfterLoadLimits slow;
        slow.drawnS = 5.0;
        CHECK(cw::DecideAfterLoad(facts(true, true, false, 4.0, 9.0), slow) == cw::AfterLoad::Wait);
        CHECK(std::string(cw::Name(cw::AfterLoad::Hand)) == "hand over");

        // worldAfterLoad = 2 (2026-12-04): another world too (ME3's opening on Earth, a new game), once known and drawn 3 s.
        cw::AfterLoadLimits any;
        any.otherWorlds = true;
        CHECK(cw::DecideAfterLoad(facts(true, false, false, 3.0, 2.0), any) == cw::AfterLoad::Hand);
        CHECK(cw::DecideAfterLoad(facts(true, false, false, 2.5, 9.0), any) == cw::AfterLoad::Wait);   // drawn 3 s, not 2
        CHECK(cw::DecideAfterLoad(facts(true, true, false, 2.5, 9.0), any) == cw::AfterLoad::Hand);    // the same world: 2 s
        CHECK(cw::DecideAfterLoad(facts(true, false, true, 9.0, 9.0), any) == cw::AfterLoad::Wait);    // still streaming
        CHECK(cw::DecideAfterLoad(facts(false, false, false, 9.0, 9.0), any) == cw::AfterLoad::Never); // not the guard's
        cw::AfterLoadFacts unknown = facts(true, false, false, 9.0, 9.0);
        unknown.worldKnown = false;
        CHECK(cw::DecideAfterLoad(unknown, any) == cw::AfterLoad::Never);                              // the world not read
    }

    // A seat is a place (research/76 Q2 (a)): nothing moves while he sits down; once his head holds still the view goes there in
    // one move (scaled to the player's size), and back the same way once he stands again.
    {
        cw::SeatPlaceState sp;
        cw::SeatPlaceStep s = cw::StepSeatPlace(sp, {0, 0, 175}, 75.0, false, 0.05, 1.1);
        CHECK(sp.phase == cw::SeatPhase::Standing && sp.haveStand && s.cut == cw::SeatCut::None);
        CHECK(cw::StepSeatPlace(sp, {0, 0, 140}, 40.0, true, 0.05).cut == cw::SeatCut::None && !cw::SeatHolds(sp));  // a crouch
        s = cw::StepSeatPlace(sp, {0, 10, 150}, 50.0, false, 0.05, 1.1);
        CHECK(s.began && sp.phase == cw::SeatPhase::SittingDown && s.move.z == 0.0 && cw::SeatHolds(sp) && !cw::SeatedBody(sp));
        // The sit-down goes on: his head moving, nothing moves.
        double moved = 0.0;
        for (int i = 0; i < 10; ++i) {
            s = cw::StepSeatPlace(sp, {0, 10.0 + 2.0 * i, 150.0 - 2.0 * i}, 50.0 - 2.0 * i, false, 0.05, 1.1);
            moved += std::abs(s.move.z);
        }
        CHECK(moved == 0.0 && sp.phase == cw::SeatPhase::SittingDown);
        // Still for 0.4 s: one move, his head's since he stood, times the scale.
        int cutAt = -1;
        for (int i = 0; i < 12 && cutAt < 0; ++i) {
            s = cw::StepSeatPlace(sp, {0, 28, 132}, 32.0, false, 0.05, 1.1);
            if (s.cut == cw::SeatCut::Down) cutAt = i;
        }
        CHECK(cutAt >= 7 && cutAt <= 9);  // 8 steps of 0.05 s
        CHECK(std::abs(s.move.y - 28.0 * 1.1) < 1e-9 && std::abs(s.move.z - (132.0 - 175.0) * 1.1) < 1e-9);
        CHECK(sp.phase == cw::SeatPhase::Seated && cw::SeatedBody(sp) && sp.seats == 1);
        // Seated: the idle's small moves change nothing; within a second of the cut a rise begins nothing; then a rise of 10 begins
        // the get-up, which moves nothing until he stands.
        CHECK(cw::StepSeatPlace(sp, {0, 29, 136}, 36.0, false, 0.05).cut == cw::SeatCut::None && sp.phase == cw::SeatPhase::Seated);
        CHECK(!cw::StepSeatPlace(sp, {0, 20, 150}, 50.0, false, 0.05).began && sp.phase == cw::SeatPhase::Seated);
        for (int i = 0; i < 20; ++i) cw::StepSeatPlace(sp, {0, 28, 132}, 32.0, false, 0.05);
        s = cw::StepSeatPlace(sp, {0, 20, 150}, 50.0, false, 0.05, 1.1);
        CHECK(s.began && sp.phase == cw::SeatPhase::GettingUp && cw::SeatedBody(sp) && s.move.z == 0.0);
        CHECK(cw::StepSeatPlace(sp, {0, 10, 165}, 65.0, false, 0.05, 1.1).cut == cw::SeatCut::None);
        cutAt = -1;
        for (int i = 0; i < 12 && cutAt < 0; ++i) {
            s = cw::StepSeatPlace(sp, {0, 2, 174}, 74.0, false, 0.05, 1.1);
            if (s.cut == cw::SeatCut::Up) cutAt = i;
        }
        CHECK(cutAt >= 7 && cutAt <= 9 && sp.phase == cw::SeatPhase::Standing && !cw::SeatHolds(sp));
        CHECK(std::abs(s.move.y - (2.0 - 28.0) * 1.1) < 1e-9 && std::abs(s.move.z - (174.0 - 132.0) * 1.1) < 1e-9);
        // A head read far from his place (a teleport's stale mesh) is no step at all.
        {
            cw::SeatPlaceState away;
            cw::StepSeatPlace(away, {0, 0, 75}, 75.0, false, 0.05);
            cw::SeatPlaceStep const stale = cw::StepSeatPlace(away, {6000, 0, -20}, -20.0, false, 0.05);
            CHECK(!stale.began && away.phase == cw::SeatPhase::Standing && away.standUnits == 75.0);
        }
        // A sit-down he stands up from before it settles moves nothing.
        cw::SeatPlaceState undo;
        cw::StepSeatPlace(undo, {0, 0, 175}, 75.0, false, 0.05);
        CHECK(cw::StepSeatPlace(undo, {0, 0, 155}, 55.0, false, 0.05).began);
        s = cw::StepSeatPlace(undo, {0, 0, 173}, 73.0, false, 0.05);
        CHECK(s.undone && s.cut == cw::SeatCut::None && undo.phase == cw::SeatPhase::Standing);
        // Never still: the cut comes after maxWaitS all the same.
        cw::SeatPlaceState slow;
        cw::StepSeatPlace(slow, {0, 0, 175}, 75.0, false, 0.05);
        cw::StepSeatPlace(slow, {0, 0, 155}, 55.0, false, 0.05);
        bool sat = false;
        for (int i = 0; i < 60 && !sat; ++i) sat = cw::StepSeatPlace(slow, {0, 3.0 * (i % 2), 150}, 50.0, false, 0.05).cut == cw::SeatCut::Down;
        CHECK(sat && slow.phase == cw::SeatPhase::Seated);
        // The scale: the player's eye over his standing head above the floor; 1 unknown; clamped.
        CHECK(std::abs(cw::SeatScale(1.80, 100.0, 165.0) - 180.0 / 165.0) < 1e-9);
        CHECK(cw::SeatScale(0.0, 100.0, 165.0) == 1.0 && cw::SeatScale(1.8, 100.0, 10.0) == 1.0);
        CHECK(cw::SeatScale(2.5, 100.0, 120.0) == 1.4);
    }
}

// The marker's Waits need (lane FPC5): only a one-shot touch the script still waits on, around where the scene wants Shepard, that
// neither his pawn nor the player stands in; a door's unlimited touch, a fired one, a disabled one, one the player is in: nothing.
void TestWaitingTrigger() {
    cw::WaitTrigger waits;
    waits.enabled = true;
    waits.maxTriggerCount = 1;
    waits.wantedInside = true;
    CHECK(cw::Armed(waits));
    cw::WaitTrigger door = waits;
    door.maxTriggerCount = 0;  // without end: a door's or an ambient line's
    cw::WaitTrigger fired = waits;
    fired.triggerCount = 1;
    cw::WaitTrigger off = waits;
    off.enabled = false;
    cw::WaitTrigger elsewhere = waits;
    elsewhere.wantedInside = false;
    cw::WaitTrigger hisOwn = waits;
    hisOwn.shepardInside = true;  // the script's Shepard went in himself
    cw::WaitTrigger reached = waits;
    reached.playerInside = true;
    CHECK(!cw::Armed(door) && !cw::Armed(fired) && !cw::Armed(off));
    std::vector<cw::WaitTrigger> none{door, fired, off, elsewhere, hisOwn, reached};
    CHECK(cw::WaitingTrigger(none) == -1);
    none.push_back(waits);
    CHECK(cw::WaitingTrigger(none) == 6);
    CHECK(cw::WaitingTrigger({}) == -1);
}

// The view goes on from the held facing (ME1's conversation end, lane FPC5; the sequels' FaceOnFoot): Samara's Cut faced -15.5
// degrees and left the controller at -1.4; within half a degree nothing turns; across +-180 the short way.
void TestFacingOnFoot() {
    auto const turn = cw::FacingOnFoot(-15.5, -1.4);
    CHECK(turn && std::abs(*turn + 15.5) < 1e-9);
    CHECK(!cw::FacingOnFoot(-15.5, -15.2));
    auto const across = cw::FacingOnFoot(179.0, -179.0);  // 2 degrees apart
    CHECK(across && std::abs(*across - 179.0) < 1e-9);
    CHECK(!cw::FacingOnFoot(180.0, -180.0));
    auto const wrapped = cw::FacingOnFoot(370.0, 0.0);
    CHECK(wrapped && std::abs(*wrapped - 10.0) < 1e-9);
    CHECK(!cw::FacingOnFoot(std::nan(""), 0.0));
}

namespace {

// The clusters (research/69 item 48; the owner, 2026-11-22: "people form in clusters around primary speakers ... if there's 5
// speakers they could do like 3 x 2, the focus is speaker visibility and naturalism").
struct Planned {
    cw::ConversationCircle c;
    std::vector<cw::Vec3> ring;    // the player, the owner, the speakers where they end
    std::vector<cw::Vec3> all;     // ... and the silent
    std::vector<bool> speaker;     // per `all`
};
Planned PlanAndJoin(cw::Vec3 const& player, cw::Vec3 const& owner, std::vector<cw::FormationPerson> const& people,
    cw::CircleSettings const& s) {
    Planned out;
    out.c = cw::PlanFormation(player, owner, people, s);
    cw::JoinCircle(out.c, 0, owner, true, s);
    out.ring = {player, owner};
    out.all = {player, owner};
    out.speaker = {false, true};
    std::vector<cw::Vec3> silentAt;
    for (cw::FormationPerson const& p : people) {
        cw::CircleSpot const spot = cw::JoinCirclePlace(out.c, p.id, p.at, cw::PlannedPlace(out.c, p.id), s);
        CHECK(!spot.tooFar);
        if (p.role == cw::FormationRole::Silent) {
            silentAt.push_back(spot.at);
        } else {
            out.ring.push_back(spot.at);
            out.all.push_back(spot.at);
            out.speaker.push_back(true);
        }
    }
    for (cw::Vec3 const& at : silentAt) {
        out.all.push_back(at);
        out.speaker.push_back(false);
    }
    return out;
}

// Every speaker seen by everyone (nobody in a line of sight to one), nobody in a line on the speakers' ring, nobody nearer than a
// metre to another.
bool ClusterGood(Planned const& p, cw::CircleSettings const& s, char const* what) {
    bool ok = true;
    int const n = static_cast<int>(p.all.size());
    int const members = static_cast<int>(p.ring.size());  // the player and the speakers: what they see counts
    double const lineDeg = cw::FormationLineDeg(n, s);
    for (int v = 0; v < n; ++v) {
        for (int t = 0; t < n && v < members; ++t) {
            int by = -1;
            if (v != t && p.speaker[static_cast<std::size_t>(t)] && cw::LineOfSightBlocked(p.all, v, t, s.clearUnits, &by)) {
                std::printf("  %s: %d can't see the speaker %d (%d in the way)\n", what, v, t, by);
                ok = false;
            }
            for (int u = t + 1; u < n; ++u) {
                // (a silent one in a line with someone, seen from the player: from across the group one of the second ring lies
                // between two of the first, seen through their gap)
                if (v != 0 || t == v || u == v || u < members) continue;
                auto const& pv = p.all[static_cast<std::size_t>(v)];
                auto const& pt = p.all[static_cast<std::size_t>(t)];
                auto const& pu = p.all[static_cast<std::size_t>(u)];
                double const bt = std::atan2(pt.y - pv.y, pt.x - pv.x) * 180.0 / 3.14159265358979323846;
                double const bu = std::atan2(pu.y - pv.y, pu.x - pv.x) * 180.0 / 3.14159265358979323846;
                if (std::abs(std::remainder(bt - bu, 360.0)) < lineDeg) {
                    std::printf("  %s: seen from %d, %d and the silent %d stand in a line\n", what, v, t, u);
                    ok = false;
                }
            }
        }
        for (int j = v + 1; j < n; ++j) {
            double const d = std::hypot(p.all[static_cast<std::size_t>(v)].x - p.all[static_cast<std::size_t>(j)].x,
                p.all[static_cast<std::size_t>(v)].y - p.all[static_cast<std::size_t>(j)].y);
            if (d < 100.0) {
                std::printf("  %s: %d and %d only %.0f apart\n", what, v, j, d);
                ok = false;
            }
        }
    }
    int viewer = -1, a = -1, b = -1;
    if (!cw::SeeEachOther(p.ring, cw::FormationLineDeg(static_cast<int>(p.ring.size()), s), &viewer, &a, &b)) {
        std::printf("  %s: seen from %d, %d and %d stand in a line (%s)\n", what, viewer, a, b, p.c.shape.c_str());
        ok = false;
    }
    return ok;
}

void TestClusters() {
    cw::CircleSettings const s;
    cw::Vec3 const player{0.0, 0.0, 0.0};
    cw::Vec3 const owner{250.0, 0.0, 0.0};
    // 2 to 7 speakers (the ring of 3 to 8 with the player and the owner), with 0 to 3 silent people; everyone starting in a line
    // with the player and the owner (behind the owner, and the silent behind the player: the worst there is).
    for (int speakers = 1; speakers <= 6; ++speakers) {
        for (int silent = 0; silent <= 3; ++silent) {
            std::vector<cw::FormationPerson> people;
            int id = 1;
            for (int i = 0; i < speakers; ++i) {
                people.push_back({id++, {400.0 + 120.0 * i, 10.0 * (i % 2), 0.0}, i == 0 ? cw::FormationRole::Primary : cw::FormationRole::Speaker,
                    10 - i, true});
            }
            for (int i = 0; i < silent; ++i) {
                people.push_back({id++, {-150.0 - 110.0 * i, -10.0 * (i % 2), 0.0}, cw::FormationRole::Silent, 0, true});
            }
            Planned const p = PlanAndJoin(player, owner, people, s);
            char what[96];
            std::snprintf(what, sizeof(what), "%d speakers and %d silent in a line (%s)", speakers + 1, silent, p.c.shape.c_str());
            CHECK(ClusterGood(p, s, what));
            CHECK(Close(p.ring[1].x, owner.x) && Close(p.ring[1].y, owner.y));  // the owner stays
            CHECK(static_cast<int>(p.c.plan.size()) == speakers + silent);
        }
    }
    // The plan runs once a conversation on the game thread: the largest search (the 3 x 2 and three silent) stays well under a
    // frame.
    {
        std::vector<cw::FormationPerson> people;
        for (int i = 0; i < 4; ++i) people.push_back({i + 1, {400.0 + 120.0 * i, 0.0, 0.0}, cw::FormationRole::Speaker, 4 - i, true});
        for (int i = 0; i < 3; ++i) people.push_back({i + 10, {-150.0 - 110.0 * i, 0.0, 0.0}, cw::FormationRole::Silent, 0, true});
        auto const t0 = std::chrono::steady_clock::now();
        cw::ConversationCircle const c = cw::PlanFormation(player, owner, people, s);
        double const ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        std::printf("  clusters: the 3 x 2 with three silent planned in %.2f ms (score %.1f)\n", ms, c.score);
        CHECK(ms < 10.0);
    }
    // The shapes by the count of the ring.
    auto const shapeOf = [&](int speakers) {
        std::vector<cw::FormationPerson> people;
        for (int i = 0; i < speakers; ++i) {
            people.push_back({i + 1, {120.0 * i, 200.0 + 30.0 * i, 0.0}, cw::FormationRole::Speaker, 3, true});
        }
        return cw::PlanFormation(player, owner, people, s).shape;
    };
    CHECK(shapeOf(0) == "a pair, face to face");
    CHECK(shapeOf(1) == "a triangle");
    CHECK(shapeOf(2) == "a square");
    // Five speakers (the owner and four more) with the player: the owner's 3 x 2, two rows facing each other, wider than deep.
    {
        std::vector<cw::FormationPerson> people;
        for (int i = 0; i < 4; ++i) {
            people.push_back({i + 1, {300.0 + 100.0 * i, 0.0, 0.0}, cw::FormationRole::Speaker, 4 - i, true});
        }
        Planned const p = PlanAndJoin(player, owner, people, s);
        CHECK(p.c.shape == "two rows of 3 and 3");
        CHECK(ClusterGood(p, s, "the 3 x 2"));
        int nearOwner = 0, nearPlayer = 0;
        double wide = 0.0;
        for (std::size_t i = 2; i < p.ring.size(); ++i) {
            (p.ring[i].x > 125.0 ? nearOwner : nearPlayer) += 1;
            wide = std::max(wide, std::abs(p.ring[i].y));
        }
        CHECK(nearOwner == 2 && nearPlayer == 2);  // with the owner and the player: rows of three
        CHECK(2.0 * wide > 250.0);                 // wider than deep
    }
    // The primary (most lines ahead) takes the place most in front of the player.
    {
        std::vector<cw::FormationPerson> people{
            {1, {320.0, 60.0, 0.0}, cw::FormationRole::Speaker, 1, true},
            {2, {330.0, -60.0, 0.0}, cw::FormationRole::Speaker, 1, true},
            {3, {340.0, 0.0, 0.0}, cw::FormationRole::Primary, 9, true},
        };
        Planned const p = PlanAndJoin(player, owner, people, s);
        auto const offFacing = [&](cw::Vec3 const& at) { return std::abs(std::atan2(at.y, at.x)) * 180.0 / 3.14159265358979323846; };
        CHECK(offFacing(p.ring[4]) <= offFacing(p.ring[2]) + 1.0 && offFacing(p.ring[4]) <= offFacing(p.ring[3]) + 1.0);
        CHECK(ClusterGood(p, s, "the primary in front"));
    }
    // A silent squadmate standing between the player and the owner is never left there: it takes a place out of every line of
    // sight to a speaker (with one speaker on the ring of the pair, a corner of the square; the second ring from two speakers on).
    {
        std::vector<cw::FormationPerson> people{
            {1, {125.0, 5.0, 0.0}, cw::FormationRole::Silent, 0, true},
            {2, {200.0, 150.0, 0.0}, cw::FormationRole::Speaker, 3, true},
        };
        Planned const p = PlanAndJoin(player, owner, people, s);
        CHECK(ClusterGood(p, s, "the squadmate in the middle"));
        CHECK(cw::PlannedRole(p.c, 1) == cw::FormationRole::Silent && cw::PlannedPlace(p.c, 1) >= 0);
        cw::Vec3 const& squad = p.all.back();
        CHECK(std::hypot(squad.x - 125.0, squad.y) > 80.0);  // it moved out of the middle
    }
    // With two speakers and more, the silent stand in the second ring.
    {
        std::vector<cw::FormationPerson> people{
            {1, {125.0, 5.0, 0.0}, cw::FormationRole::Silent, 0, true},
            {2, {200.0, 150.0, 0.0}, cw::FormationRole::Speaker, 3, true},
            {3, {200.0, -150.0, 0.0}, cw::FormationRole::Speaker, 2, true},
        };
        Planned const p = PlanAndJoin(player, owner, people, s);
        CHECK(ClusterGood(p, s, "the squadmate in the middle of four"));
        CHECK(cw::PlannedPlace(p.c, 1) >= p.c.innerPlaces);
    }
    // Girard's, as the regression set played it (2026-11-22): Garrus and Tali, silent, a metre beside and behind the player, Girard
    // 3.9 m ahead: they take places of their own, seen from Girard in no line with the player, nobody right behind the player.
    {
        cw::Vec3 const girard{374.0, 114.0, 0.0};
        std::vector<cw::FormationPerson> people{
            {1, {-48.0, -73.0, 0.0}, cw::FormationRole::Silent, 0, true}, {2, {-83.0, 42.0, 0.0}, cw::FormationRole::Silent, 0, true}};
        Planned const p = PlanAndJoin(player, girard, people, s);
        CHECK(ClusterGood(p, s, "Girard's squad"));
        int viewer = -1, a = -1, b = -1;
        CHECK(cw::SeeEachOther(p.all, cw::FormationLineDeg(static_cast<int>(p.all.size()), s), &viewer, &a, &b));
        if (viewer >= 0) std::printf("  Girard's squad: seen from %d, %d and %d stand in a line\n", viewer, a, b);
        for (std::size_t i = 2; i < p.all.size(); ++i) {
            double const off = std::abs(std::remainder(std::atan2(p.all[i].y, p.all[i].x) - std::atan2(girard.y, girard.x),
                                                       2.0 * 3.14159265358979323846)) * 180.0 / 3.14159265358979323846;
            CHECK(off <= 150.0);
        }
    }
    // Zabaleta's (the same run): the square's corners far enough off the line from Zabaleta to the player that a head's lean
    // doesn't make one (they stood 27 degrees off, and the eyes moving 25 units made 20).
    {
        cw::Vec3 const zabaleta{-391.0, -4.0, 0.0};
        std::vector<cw::FormationPerson> people{
            {1, {67.0, 56.0, 0.0}, cw::FormationRole::Silent, 0, true}, {2, {67.0, -64.0, 0.0}, cw::FormationRole::Silent, 0, true}};
        Planned const p = PlanAndJoin(player, zabaleta, people, s);
        CHECK(ClusterGood(p, s, "Zabaleta's squad"));
        double const toPlayer = std::atan2(-zabaleta.y, -zabaleta.x);
        for (std::size_t i = 2; i < p.all.size(); ++i) {
            double const off = std::abs(std::remainder(std::atan2(p.all[i].y - zabaleta.y, p.all[i].x - zabaleta.x) - toPlayer,
                                                       2.0 * 3.14159265358979323846)) * 180.0 / 3.14159265358979323846;
            CHECK(off >= 28.0);
        }
    }
    // Someone already standing well stays where it stands (in talking range, in nobody's way, in no line).
    {
        std::vector<cw::FormationPerson> people{{1, {125.0, 180.0, 0.0}, cw::FormationRole::Speaker, 2, true}};
        Planned const p = PlanAndJoin(player, owner, people, s);
        CHECK(Close(p.ring[2].x, 125.0) && Close(p.ring[2].y, 180.0));
    }
    // A non-walker (seated, a hologram) stays where it is and is kept out of the way of the others.
    {
        std::vector<cw::FormationPerson> people{
            {1, {125.0, -160.0, 0.0}, cw::FormationRole::Speaker, 2, false},
            {2, {400.0, 0.0, 0.0}, cw::FormationRole::Speaker, 2, true},
        };
        cw::ConversationCircle const c = cw::PlanFormation(player, owner, people, s);
        CHECK(cw::PlannedPlace(c, 1) < 0 && cw::PlannedPlace(c, 2) >= 0);
        cw::Vec3 const at = cw::PlacePoint(c, cw::PlannedPlace(c, 2), 0.0);
        CHECK(at.y > 50.0);  // the free side, not on top of the one who can't walk
    }
    // The score: a speaker hidden behind someone costs more than any walk in a group.
    {
        std::vector<cw::Vec3> const hidden{{0.0, 0.0, 0.0}, {300.0, 0.0, 0.0}, {150.0, 5.0, 0.0}};
        std::vector<cw::Vec3> const open{{0.0, 0.0, 0.0}, {300.0, 0.0, 0.0}, {150.0, 150.0, 0.0}};
        std::vector<bool> const speaker{false, true, true};
        std::vector<double> const weight{0.0, 1.0, 0.5};
        CHECK(cw::FormationScore(hidden, speaker, weight, hidden, {150.0, 0.0, 0.0}, s) >
              cw::FormationScore(open, speaker, weight, hidden, {150.0, 0.0, 0.0}, s) + 5.0);
        int by = -1;
        CHECK(cw::LineOfSightBlocked(hidden, 0, 1, s.clearUnits, &by) && by == 2);
        CHECK(!cw::LineOfSightBlocked(open, 0, 1, s.clearUnits));
    }
    // Lines ahead per speaker: the current line and every line within the depth, each once.
    {
        cw::DialogGraph g;
        g.entries = {{-1, -2, {0}}, {0, -2, {1}}, {0, -2, {}}, {1, -2, {}}};
        g.replyEntries = {{1, 3}, {2}};
        std::vector<std::pair<int, int>> const lines = cw::LinesAhead(g, 0, 10);
        CHECK(lines.size() == 3 && lines[0].first == 0 && lines[0].second == 2);
    }
}

// Authored formations: the scene's own arrangement, kept (the owner, 2026-11-22: Kirrahe's speech "we would not want to change
// that at all in any capacity").
void TestAuthoredFormation() {
    // Kirrahe's men in a row before him, each facing him.
    {
        std::vector<cw::AuthoredPerson> people{{{0.0, 0.0, 0.0}, 90.0, false, true, true}};
        for (int i = 0; i < 5; ++i) {
            cw::Vec3 const at{-200.0 + 100.0 * i, 300.0, 0.0};
            people.push_back({at, std::atan2(-at.y, -at.x) * 180.0 / 3.14159265358979323846, false, false, false});
        }
        cw::AuthoredFormationResult const r = cw::AuthoredFormation(people);
        CHECK(r.authored && std::string_view(r.kind) == "an audience" && r.focus == 0 && r.members.size() == 5);
    }
    // The councillors side by side on their podium, facing the same way: a rank.
    {
        std::vector<cw::AuthoredPerson> people{
            {{1000.0, -300.0, 0.0}, 180.0, false, true, true}, {{1000.0, 0.0, 0.0}, 178.0, false, true, true},
            {{1000.0, 300.0, 0.0}, 183.0, false, true, true}, {{100.0, 50.0, 0.0}, 0.0, false, false, true}};
        cw::AuthoredFormationResult const r = cw::AuthoredFormation(people);
        CHECK(r.authored && r.members.size() >= 3);
    }
    // An ordinary conversation: the owner facing the player, the squad facing the owner, someone else looking elsewhere: no.
    {
        std::vector<cw::AuthoredPerson> people{
            {{250.0, 0.0, 0.0}, 180.0, false, true, true}, {{-50.0, 170.0, 0.0}, -30.0, true, false, true},
            {{-50.0, -170.0, 0.0}, 30.0, true, false, true}, {{400.0, 300.0, 0.0}, 120.0, false, false, false}};
        CHECK(!cw::AuthoredFormation(people).authored);
    }
    // Three people facing each other's middle (a group of their own) is no audience and no rank.
    {
        std::vector<cw::AuthoredPerson> people;
        for (int i = 0; i < 3; ++i) {
            double const a = i * 120.0 * 3.14159265358979323846 / 180.0;
            cw::Vec3 const at{100.0 * std::cos(a), 100.0 * std::sin(a), 0.0};
            people.push_back({at, std::atan2(-at.y, -at.x) * 180.0 / 3.14159265358979323846, false, true, true});
        }
        CHECK(!cw::AuthoredFormation(people).authored);
    }
    // The owner's answers (2026-11-22). Fist's guards by Wrex: three bystanders facing the same way, none of them of the
    // conversation's speakers, are no rank ("guards will likely form mini triangles around wrex since they aren't involved").
    {
        std::vector<cw::AuthoredPerson> people{
            {{0.0, 0.0, 0.0}, 0.0, false, true, true}, {{600.0, -100.0, 0.0}, 90.0, false, false, false},
            {{600.0, 0.0, 0.0}, 92.0, false, false, false}, {{600.0, 100.0, 0.0}, 88.0, false, false, false}};
        CHECK(!cw::AuthoredFormation(people).authored);
    }
    // Joker and his crew seated at their consoles facing forward: the seated never make a formation (they keep their seats).
    {
        std::vector<cw::AuthoredPerson> people{
            {{0.0, 0.0, 0.0}, 0.0, false, true, true, true, true}, {{0.0, 150.0, 0.0}, 2.0, false, false, true, true, false},
            {{0.0, -150.0, 0.0}, -3.0, false, false, true, true, false}};
        CHECK(!cw::AuthoredFormation(people).authored);
    }
    // Tali's quarians facing the player, Tali between them and the player: a group facing you (they keep their places, facing the
    // player), not an audience facing Tali ("I would assume her quarians are facing me with their guns drawn since I'm the threat").
    {
        cw::Vec3 const eyes{0.0, 200.0, 0.0};
        std::vector<cw::AuthoredPerson> people{{{0.0, 60.0, 0.0}, -90.0, false, true, true, false, true}};
        for (int i = 0; i < 3; ++i) {
            cw::Vec3 const at{-80.0 + 80.0 * i, -20.0, 0.0};
            people.push_back({at, std::atan2(eyes.y - at.y, eyes.x - at.x) * 180.0 / 3.14159265358979323846, false, i == 1, true});
        }
        cw::AuthoredFormationResult const r = cw::AuthoredFormation(people, &eyes);
        CHECK(r.authored && r.facingYou && r.members.size() == 3);
        CHECK(std::string_view(r.kind) == "a group facing you");
    }
    // The squad facing the speaker never makes an audience of two.
    {
        std::vector<cw::AuthoredPerson> people{
            {{0.0, 0.0, 0.0}, 0.0, false, true, true}, {{-150.0, 100.0, 0.0}, -33.7, true, false, true},
            {{-150.0, -100.0, 0.0}, 33.7, true, false, true}, {{-200.0, 0.0, 0.0}, 0.0, false, false, true}};
        CHECK(!cw::AuthoredFormation(people).authored);
    }
}

// research/97 section 5.6: when the stick walks in the sequels' held scenes (the owner's answers of 2026-11-28: the wheel up keeps
// the stick; held where it is imperative), and the circle that follows a walk-and-talk.
void TestSequelWalk() {
    using cw::WalkHold;
    // With nothing else holding it, the rule is StickWalks: the wheel up keeps the stick, the stick that picked walks once let go.
    {
        cw::StickLatch a, b;
        double const sticks[] = {0.9, 0.9, 0.9, 0.4, 0.1, 0.9, 0.0, 0.9};
        bool const wheels[] = {false, true, false, false, false, false, true, false};
        for (int i = 0; i < 8; ++i) {
            cw::WalkFacts f;
            f.wheelUp = wheels[i];
            f.magnitude = sticks[i];
            cw::WalkDecision const d = cw::DecideWalk(a, f);
            CHECK(d.walks == cw::StickWalks(b, wheels[i], sticks[i]));
            CHECK(d.walks ? d.hold == WalkHold::None : d.hold == (wheels[i] ? WalkHold::Wheel : WalkHold::Latched));
        }
    }
    // The wheel up holds the stick whatever it is pushed (no walking with the wheel up, 2026-11-28); after the pick the stick still
    // out walks only once let go.
    {
        cw::StickLatch latch;
        cw::WalkFacts f;
        f.wheelUp = true;
        f.magnitude = 0.9;
        cw::WalkDecision d = cw::DecideWalk(latch, f);
        CHECK(!d.walks && d.hold == WalkHold::Wheel && latch.held);
        f.wheelUp = false;
        d = cw::DecideWalk(latch, f);
        CHECK(!d.walks && d.hold == WalkHold::Latched);  // the wheel closed with the stick out: no lurch in the reply's direction
        f.magnitude = 0.1;
        CHECK(!cw::DecideWalk(latch, f).walks && !latch.held);
        f.magnitude = 0.9;
        CHECK(cw::DecideWalk(latch, f).walks);
    }
    // The imperative holds, each alone with the wheel down and the stick out: a seat, the black (and its grace), a ride, a scene action.
    {
        WalkHold const want[] = {WalkHold::Seat, WalkHold::Black, WalkHold::Ride, WalkHold::Action};
        for (int which = 0; which < 4; ++which) {
            cw::StickLatch latch;
            cw::WalkFacts h;
            h.magnitude = 0.9;
            (which == 0 ? h.seated : which == 1 ? h.black : which == 2 ? h.riding : h.action) = true;
            cw::WalkDecision const held = cw::DecideWalk(latch, h);
            CHECK(!held.walks && held.hold == want[which]);
            CHECK(!latch.held);  // (no latch: it walks as soon as the hold ends)
            h.seated = h.black = h.riding = h.action = false;
            CHECK(cw::DecideWalk(latch, h).walks);
        }
        // The black, the ride and a scene action together with the seat: the seat is named first.
        cw::StickLatch latch;
        cw::WalkFacts all;
        all.magnitude = 0.9;
        all.seated = all.black = all.riding = all.action = true;
        CHECK(cw::DecideWalk(latch, all).hold == WalkHold::Seat);
        all.seated = false;
        CHECK(cw::DecideWalk(latch, all).hold == WalkHold::Black);
        // The wheel up is named before them all.
        all.wheelUp = true;
        CHECK(cw::DecideWalk(latch, all).hold == WalkHold::Wheel);
    }
    // A cut with the stick out: held until let go.
    {
        cw::StickLatch l;
        cw::WalkFacts c;
        c.magnitude = 0.8;
        c.cut = true;
        CHECK(cw::DecideWalk(l, c).hold == WalkHold::Latched);
        c.cut = false;
        CHECK(!cw::DecideWalk(l, c).walks);
        c.magnitude = 0.1;
        CHECK(!cw::DecideWalk(l, c).walks && !l.held);
        c.magnitude = 0.8;
        CHECK(cw::DecideWalk(l, c).walks);
        // A cut with the stick at rest latches nothing.
        cw::StickLatch rest;
        cw::WalkFacts r;
        r.cut = true;
        r.magnitude = 0.1;
        cw::DecideWalk(rest, r);
        CHECK(!rest.held);
    }
    // The circle that follows a walk-and-talk: continuous asks move it, a jump leaves it, no ask keeps it where the walk began.
    {
        cw::Vec3 const start{0.0, 0.0, 0.0};
        cw::CircleFollow s;
        CHECK(cw::FollowSceneWalk(s, start, std::nullopt).x == 0.0);
        cw::Vec3 c = cw::FollowSceneWalk(s, start, cw::Vec3{100.0, 0.0, 0.0});
        CHECK(c.x == 0.0);  // the first ask is where the walk begins
        for (int i = 1; i <= 30; ++i) c = cw::FollowSceneWalk(s, start, cw::Vec3{100.0 + 10.0 * i, 0.0, 0.0});
        CHECK(std::abs(c.x - 300.0) < 1e-6 && std::abs(s.followedUnits - 300.0) < 1e-6);
        c = cw::FollowSceneWalk(s, start, cw::Vec3{2000.0, 0.0, 0.0});  // a place for a shot
        CHECK(std::abs(c.x - 300.0) < 1e-6 && s.jumps == 1);
        c = cw::FollowSceneWalk(s, start, cw::Vec3{2010.0, 50.0, 0.0});  // walks on from there
        CHECK(std::abs(c.x - 310.0) < 1e-6 && std::abs(c.y - 50.0) < 1e-6);
        c = cw::FollowSceneWalk(s, start, std::nullopt);  // the scene stops asking: the centre stays where it was followed to
        CHECK(std::abs(c.x - 310.0) < 1e-6 && std::abs(c.y - 50.0) < 1e-6);
        // A scene that never walks him: the centre is where the conversation began.
        cw::CircleFollow t;
        cw::Vec3 const there{500.0, -200.0, 30.0};
        for (int i = 0; i < 5; ++i) c = cw::FollowSceneWalk(t, there, cw::Vec3{520.0, -200.0, 0.0});
        CHECK(c.x == 500.0 && c.y == -200.0 && t.followedUnits == 0.0 && t.jumps == 0);
    }
}

// Lane CIRC1 (research/96 section 6): where a circle walk ends, judged against the player's drawn eyes and the speakers, and where a
// walker in the way steps to. The places are ME2's Miranda scene (procer_vixen_intro_d_dlg) as the runs recorded them.
void TestClearOfWay() {
    cw::WaySettings const ws;
    cw::Vec3 const miranda{4922.0, -16916.0, 1331.0};
    std::vector<cw::Vec3> const speakers{miranda};
    // From 1.6 m (the eyes at 5115): Jacob's walk ended 0.38 m from the eyes, in the player's face.
    {
        cw::Vec3 const eyes{5115.0, -16896.0, 1331.0};
        cw::WayJudgement const j = cw::InTheWay(eyes, {5087.0, -16871.0, 1331.0}, speakers, ws);
        CHECK(j.why == cw::InWay::NearEyes && std::abs(j.units - 37.5) < 1.0);
    }
    // From 3 m (the eyes at 5255): Wilson's walk ended 0.94 m short of its place, on the line to Miranda.
    cw::Vec3 const eyes{5255.0, -16896.0, 1331.0};
    cw::Vec3 const wilson{5118.0, -16915.0, 1331.0};
    cw::Vec3 const wilsonPlace{5094.0, -17006.0, 1331.0};
    {
        cw::WayJudgement const j = cw::InTheWay(eyes, wilson, speakers, ws);
        CHECK(j.why == cw::InWay::Between && j.speaker == 0 && j.units < 15.0);
        // The places the plan gave (a square, a metre either side of the line) are out of the way.
        CHECK(cw::InTheWay(eyes, wilsonPlace, speakers, ws).why == cw::InWay::No);
        CHECK(cw::InTheWay(eyes, {5082.0, -16806.0, 1331.0}, speakers, ws).why == cw::InWay::No);
    }
    // Behind the player, beyond the speaker, or shoulder to shoulder with her: not between.
    CHECK(cw::InTheWay(eyes, {5400.0, -16890.0, 1331.0}, speakers, ws).why == cw::InWay::No);
    CHECK(cw::InTheWay(eyes, {4800.0, -16918.0, 1331.0}, speakers, ws).why == cw::InWay::No);
    CHECK(cw::InTheWay(eyes, {4935.0, -16935.0, 1331.0}, speakers, ws).why == cw::InWay::No);
    // The margin widens both clearances.
    CHECK(cw::InTheWay(eyes, {5170.0, -16896.0, 1331.0}, speakers, ws).why == cw::InWay::Between);
    CHECK(cw::InTheWay(eyes, {5200.0, -16896.0, 1331.0}, {}, ws).why == cw::InWay::NearEyes);
    CHECK(cw::InTheWay(eyes, {5170.0, -16896.0, 1331.0}, {}, ws).why == cw::InWay::No);
    CHECK(cw::InTheWay(eyes, {5170.0, -16896.0, 1331.0}, {}, ws, 30.0).why == cw::InWay::NearEyes);
    // Where Wilson steps to: its own place first (out of the way with the margin, clear of the others).
    std::vector<cw::Vec3> const others{miranda, {5082.0, -16806.0, 1331.0}, {5290.0, -16896.0, 1331.0}};
    {
        std::vector<cw::Vec3> const c = cw::AsideCandidates(eyes, wilson, wilsonPlace, speakers, others, ws);
        CHECK(!c.empty() && std::abs(c.front().x - wilsonPlace.x) < 1e-6 && std::abs(c.front().y - wilsonPlace.y) < 1e-6);
    }
    // Its place taken (someone stands there): every candidate out of the way with the margin, spaced from everyone, the first the
    // cheapest (near the place, a short walk).
    {
        std::vector<cw::Vec3> crowded = others;
        crowded.push_back(wilsonPlace);
        std::vector<cw::Vec3> const c = cw::AsideCandidates(eyes, wilson, wilsonPlace, speakers, crowded, ws);
        CHECK(!c.empty());
        double best = 1e300;
        for (cw::Vec3 const& p : c) {
            CHECK(cw::InTheWay(eyes, p, speakers, ws, ws.marginUnits).why == cw::InWay::No);
            for (cw::Vec3 const& o : crowded) CHECK(std::hypot(p.x - o.x, p.y - o.y) >= ws.spacingUnits);
            best = std::min(best, std::hypot(p.x - wilsonPlace.x, p.y - wilsonPlace.y) + 0.5 * std::hypot(p.x - wilson.x, p.y - wilson.y));
        }
        cw::Vec3 const& f = c.front();
        CHECK(std::abs(std::hypot(f.x - wilsonPlace.x, f.y - wilsonPlace.y) + 0.5 * std::hypot(f.x - wilson.x, f.y - wilson.y) - best) < 1e-6);
        CHECK(f.z == wilson.z);
    }
    // Nowhere near out of the way: none.
    {
        cw::WaySettings wide = ws;
        wide.eyesClearUnits = 1000.0;
        CHECK(cw::AsideCandidates(eyes, wilson, wilsonPlace, speakers, others, wide).empty());
    }
    CHECK(std::string_view(cw::Name(cw::InWay::Between)) == "between you and a speaker");
    // A walk's leg past the eyes (Freedom's Progress, 2026-12-05: Miranda's 9.1 m walk into the ring came within 0.52 m of the
    // eyes): it goes by a point beside them, and both legs through it keep the clearance.
    {
        auto const legNear = [&](cw::Vec3 const& a, cw::Vec3 const& b) {
            double const dx = b.x - a.x, dy = b.y - a.y, len2 = dx * dx + dy * dy;
            double const t = std::clamp(((eyes.x - a.x) * dx + (eyes.y - a.y) * dy) / len2, 0.0, 1.0);
            return std::hypot(eyes.x - (a.x + t * dx), eyes.y - (a.y + t * dy));
        };
        cw::Vec3 const start{eyes.x - 600.0, eyes.y + 30.0, 1331.0}, end{eyes.x + 300.0, eyes.y + 40.0, 1331.0};
        auto const via = cw::DetourAroundEyes(eyes, start, end, ws);
        CHECK(via.has_value());
        if (via) {
            CHECK(legNear(start, *via) >= ws.eyesClearUnits && legNear(*via, end) >= ws.eyesClearUnits);
            CHECK(via->y > eyes.y);  // on the leg's own side of the eyes
            CHECK(via->z == start.z);
        }
        // Straight through the eyes: round one side, still clear.
        cw::Vec3 const through{eyes.x + 300.0, eyes.y, 1331.0};
        auto const round = cw::DetourAroundEyes(eyes, {eyes.x - 600.0, eyes.y, 1331.0}, through, ws);
        CHECK(round.has_value() && legNear({eyes.x - 600.0, eyes.y, 1331.0}, *round) >= ws.eyesClearUnits &&
              legNear(*round, through) >= ws.eyesClearUnits);
        // A leg that keeps the clearance, one that ends inside it, one that starts inside it, one past its end: none.
        CHECK(!cw::DetourAroundEyes(eyes, {eyes.x - 600.0, eyes.y + 200.0, 1331.0}, {eyes.x + 300.0, eyes.y + 200.0, 1331.0}, ws));
        CHECK(!cw::DetourAroundEyes(eyes, start, {eyes.x + 30.0, eyes.y, 1331.0}, ws));
        CHECK(!cw::DetourAroundEyes(eyes, {eyes.x + 20.0, eyes.y, 1331.0}, end, ws));
        CHECK(!cw::DetourAroundEyes(eyes, {eyes.x - 600.0, eyes.y + 10.0, 1331.0}, {eyes.x - 200.0, eyes.y + 10.0, 1331.0}, ws));
    }
    {
        // A squadmate owner the game left inside the clearance (twrmwa_hideout_returnobj: Zaeed 0.3 m behind the player, who faces
        // +x): it steps back along its own bearing to 1.5 m, its height kept; one clear already stays; one on top of the eyes steps
        // back against the facing; a step never shorter than the clearance.
        auto const same = [](double a, double b) { return std::abs(a - b) < 0.01; };
        cw::Vec3 const head{-9600.0, 15200.0, -11900.0};
        cw::Vec3 const zaeed{head.x - 30.0, head.y, -11960.0};
        auto const to = cw::OwnerOutOfClearance(head, zaeed, 0.0, 70.0, 150.0);
        CHECK(to.has_value());
        CHECK(to && same(to->x, head.x - 150.0) && same(to->y, head.y) && same(to->z, -11960.0));
        CHECK(!cw::OwnerOutOfClearance(head, {head.x + 120.0, head.y, head.z}, 0.0, 70.0, 150.0));
        auto const onTop = cw::OwnerOutOfClearance(head, {head.x + 0.5, head.y, head.z}, 90.0, 70.0, 150.0);
        CHECK(onTop && same(onTop->x, head.x) && same(onTop->y, head.y - 150.0));
        auto const shortStep = cw::OwnerOutOfClearance(head, {head.x, head.y + 40.0, head.z}, 0.0, 70.0, 50.0);
        CHECK(shortStep && same(std::hypot(shortStep->x - head.x, shortStep->y - head.y), 70.0));
    }
    {
        // Squadmates walk while talking and catch up out of sight (the owner, 2026-12-06: Jacob on Lazarus talked from 8.4 m).
        auto const same = [](double a, double b) { return std::abs(a - b) < 0.01; };
        cw::SquadReachSettings const s;
        cw::Vec3 const me{0.0, 0.0, 100.0};
        // Within walking range it walks; beyond it out of sight it catches up; in sight beyond it, it stays.
        CHECK(cw::DecideSquadReach(840.0, true, s) == cw::SquadReach::Walks);
        CHECK(cw::DecideSquadReach(840.0, false, s) == cw::SquadReach::Walks);
        CHECK(cw::DecideSquadReach(3000.0, false, s) == cw::SquadReach::CatchesUp);
        CHECK(cw::DecideSquadReach(3000.0, true, s) == cw::SquadReach::Stays);
        // Jacob 8.4 m ahead-left walks to 1.8 m on his own bearing, his height kept; at 2.5 m he stays (the circle forms round him).
        cw::Vec3 const jacob{840.0 * 0.6, 840.0 * 0.8, 40.0};
        auto const walk = cw::TalkWalkPlace(me, jacob, s);
        CHECK(walk && same(walk->x, 180.0 * 0.6) && same(walk->y, 180.0 * 0.8) && same(walk->z, 40.0));
        CHECK(!cw::TalkWalkPlace(me, {250.0, 0.0, 40.0}, s));
        // A walk-in opening: half the way (4.2 m from the eyes); never nearer than 1.8 m.
        auto const half = cw::TalkWalkPlace(me, jacob, s, true);
        CHECK(half && same(std::hypot(half->x, half->y), 420.0));
        auto const halfNear = cw::TalkWalkPlace(me, {320.0, 0.0, 40.0}, s, true);
        CHECK(halfNear && same(halfNear->x, 180.0));
        // The catch-up's places: 2.5 m out, every one at least 120 deg off the facing (+x), the side of where it walks to first.
        cw::Vec3 const leftAhead{200.0, 150.0, 100.0};  // where it will walk to: ahead and to the left (+y)
        auto const places = cw::CatchUpCandidates(me, 0.0, leftAhead, s);
        CHECK(!places.empty());
        bool allBehind = true;
        for (cw::Vec3 const& p : places) {
            double const off = std::abs(std::atan2(p.y, p.x) * 180.0 / 3.14159265358979323846);
            allBehind = allBehind && off >= 120.0 - 0.01 && same(std::hypot(p.x, p.y), 250.0);
        }
        CHECK(allBehind);
        CHECK(!places.empty() && places.front().y > 0.0);  // left-behind first (nearest the bearing it walks to)
        CHECK(!places.empty() && places.back().y < 0.0);    // the other side last
        // Facing -y now (yaw -90): "behind" is +y, and the places follow the facing.
        auto const turned = cw::CatchUpCandidates(me, -90.0, leftAhead, s);
        CHECK(!turned.empty() && turned.front().y > 100.0);
        // A caught-up owner put left-behind walks to 1.8 m, 70 deg off the facing on the left (into view beside the player).
        cw::Vec3 const join = cw::CatchUpJoinPlace(me, 0.0, places.front(), s);
        CHECK(same(std::hypot(join.x, join.y), 180.0) && join.y > 0.0 && same(std::atan2(join.y, join.x) * 180.0 / 3.14159265358979323846, 70.0));
        cw::Vec3 const joinRight = cw::CatchUpJoinPlace(me, 0.0, {-200.0, -150.0, 100.0}, s);
        CHECK(joinRight.y < 0.0);
    }
}

// The looks at the player judged per look (research/110 section 13): a turn is judged by whether and when it arrives, not by where a
// sample happened to catch it.
void TestLookAudit() {
    double const dt = 0.1;
    // One person's look from `from` s to `to` s, its face's angle off the eyes by the time since the look began; then not meant.
    auto play = [&](cw::LookAudit& a, double from, double to, auto offAt, std::uintptr_t who = 1) {
        for (double t = from; t < to - 1e-9; t += dt) {
            cw::LookSample const s{who, "Miranda", true, offAt(t - from)};
            cw::LookAuditSample(a, t, std::span<cw::LookSample const>(&s, 1));
        }
        cw::LookSample const end{who, "Miranda", false, 10.0};
        cw::LookAuditSample(a, to, std::span<cw::LookSample const>(&end, 1));
    };
    auto turning = [](double fromDeg, double degPerS) { return [=](double t) { return std::max(5.0, fromDeg - degPerS * t); }; };
    auto one = [](cw::LookAudit const& a) { return cw::LookAuditLooks(a); };

    // Lazarus's two stagings: the same quick turn from 75 or from 38 degrees is the same verdict (the snapshots read 75 and 38).
    for (double const from : {75.0, 38.0}) {
        cw::LookAudit a;
        play(a, 53.0, 57.0, turning(from, 90.0));
        auto const looks = one(a);
        CHECK(looks.size() == 1 && looks[0].verdict == cw::LookVerdict::Settled && !looks[0].open);
        CHECK(std::abs(looks[0].fromDeg - from) < 1e-9 && looks[0].settleS > 0.0 && looks[0].settleS <= looks[0].allowedS);
        CHECK(looks[0].who == "Miranda" && std::abs(looks[0].startS - 53.0) < 1e-9 && std::abs(looks[0].durationS - 3.9) < 1e-6);
    }
    // A slow turn: 110 degrees at 30 deg/s reaches the eyes after 3 s, its turn allows 0.5 + 90 / 45 = 2.5 s.
    {
        cw::LookAudit a;
        play(a, 10.0, 15.0, turning(110.0, 30.0));
        auto const looks = one(a);
        CHECK(looks.size() == 1 && looks[0].verdict == cw::LookVerdict::Slow);
        CHECK(std::abs(looks[0].allowedS - 2.5) < 1e-9 && looks[0].settleS > 2.9 && looks[0].settleS < 3.15);
    }
    // ME2's audit set (2026-12-03): Tali's face 22 degrees off came on in 0.7 s (its turn allows 0.54): no turn to make, settled.
    // Jacob's from 109 degrees still turning (at 41) when the 2.7 s look ended: short, not off. Wilson's held at 114 (his gun pose)
    // for 3 s: it never turned toward the player, off.
    {
        cw::LookAudit tali, jacob, wilson;
        play(tali, 0.0, 2.0, [](double t) { return t < 0.7 ? 22.0 : 10.0; });
        play(jacob, 0.0, 2.7, turning(109.0, 26.0));
        play(wilson, 0.0, 3.0, [](double) { return 114.0; });
        CHECK(one(tali).size() == 1 && one(tali)[0].verdict == cw::LookVerdict::Settled && one(tali)[0].settleS > one(tali)[0].allowedS);
        CHECK(one(jacob).size() == 1 && one(jacob)[0].verdict == cw::LookVerdict::Short && one(jacob)[0].nearestDeg > 35.0);
        CHECK(one(wilson).size() == 1 && one(wilson)[0].verdict == cw::LookVerdict::Off && one(wilson)[0].awayS < 1.0);
    }
    // Never on the eyes: 60 degrees for 3 s is off; 28 degrees is near (no finding, the snapshots' 35); ended in 0.5 s at 70: short.
    {
        cw::LookAudit off, near, cut;
        play(off, 0.0, 3.0, [](double) { return 60.0; });
        play(near, 0.0, 3.0, [](double) { return 28.0; });
        play(cut, 0.0, 0.5, [](double t) { return 100.0 - 60.0 * t; });
        CHECK(one(off).size() == 1 && one(off)[0].verdict == cw::LookVerdict::Off && std::abs(one(off)[0].nearestDeg - 60.0) < 1e-9);
        CHECK(one(off)[0].awayS >= 1.0);  // 1.5 s past 35 degrees after its 1.39 s turn's time
        CHECK(one(near).size() == 1 && one(near)[0].verdict == cw::LookVerdict::Near);
        CHECK(one(cut).size() == 1 && one(cut)[0].verdict == cw::LookVerdict::Short);
    }
    // Settled, then the face turned away while the look still held: 5.5 s past 35 degrees drifted; 4.5 s (gaze aversion: Benezia's,
    // 2026-12-03) and 0.6 s did not.
    for (double const away : {5.5, 4.5, 0.6}) {
        cw::LookAudit a;
        play(a, 0.0, 8.0, [&](double t) { return t < 1.0 ? 5.0 : t < 1.0 + away ? 50.0 : 5.0; });
        auto const looks = one(a);
        CHECK(looks.size() == 1 && looks[0].settleS == 0.0);
        CHECK(looks[0].verdict == (away > 5.0 ? cw::LookVerdict::Drifted : cw::LookVerdict::Settled));
        CHECK(away < 1.0 || std::abs(looks[0].driftMaxDeg - 50.0) < 1e-9);
    }
    // A gap (a cut's settle) ends the look at its last sample; the next sample begins another.
    {
        cw::LookAudit a;
        for (double t = 0.0; t < 1.0 - 1e-9; t += dt) {
            cw::LookSample const s{7, "Jacob", true, 5.0};
            cw::LookAuditSample(a, t, std::span<cw::LookSample const>(&s, 1));
        }
        cw::LookSample const after{7, "Jacob", true, 80.0};
        cw::LookAuditSample(a, 2.5, std::span<cw::LookSample const>(&after, 1));
        auto const looks = one(a);
        CHECK(looks.size() == 2 && !looks[0].open && looks[1].open && std::abs(looks[0].durationS - 0.9) < 1e-6);
        CHECK(looks[0].verdict == cw::LookVerdict::Settled && looks[1].verdict == cw::LookVerdict::Short);  // just begun
    }
    // Two people; one missing from a sample (hidden, gone): only theirs ends. Open looks are judged as if they ended now.
    {
        cw::LookAudit a;
        cw::LookSample both[2] = {{1, "Wilson", true, 90.0}, {2, "Jacob", true, 90.0}};
        for (double t = 0.0; t < 3.0 - 1e-9; t += dt) cw::LookAuditSample(a, t, both);
        cw::LookAuditSample(a, 3.0, std::span<cw::LookSample const>(&both[1], 1));
        auto const looks = one(a);
        CHECK(looks.size() == 2);
        auto const wilson = std::find_if(looks.begin(), looks.end(), [](cw::LookResult const& l) { return l.who == "Wilson"; });
        auto const jacob = std::find_if(looks.begin(), looks.end(), [](cw::LookResult const& l) { return l.who == "Jacob"; });
        CHECK(wilson != looks.end() && !wilson->open && wilson->verdict == cw::LookVerdict::Off);
        CHECK(jacob != looks.end() && jacob->open && jacob->verdict == cw::LookVerdict::Off);
        std::string const json = cw::LookAuditJson(a);
        CHECK(json.find("\"judged\": 2") != std::string::npos && json.find("\"off\": 2") != std::string::npos);
        CHECK(json.find("\"who\": \"Wilson\"") != std::string::npos && json.find("\"verdict\": \"off\"") != std::string::npos);
    }
    // No face at a look's first sample: it begins at the first sample with one. Past maxLooks: counted, not kept.
    {
        cw::LookAudit a;
        cw::LookSample const faceless{3, "Hanar", true, std::nullopt};
        cw::LookAuditSample(a, 0.0, std::span<cw::LookSample const>(&faceless, 1));
        CHECK(cw::LookAuditLooks(a).empty());
        cw::LookAuditLimits few;
        few.maxLooks = 2;
        cw::LookAudit many;
        for (int i = 0; i < 4; ++i) {
            cw::LookSample const on{3, "Kaidan", true, 5.0};
            cw::LookSample const offLook{3, "Kaidan", false, 5.0};
            cw::LookAuditSample(many, i * 1.0, std::span<cw::LookSample const>(&on, 1), few);
            cw::LookAuditSample(many, i * 1.0 + 0.1, std::span<cw::LookSample const>(&offLook, 1), few);
        }
        CHECK(many.done.size() == 2 && many.dropped == 2);
        CHECK(cw::LookAuditJson(many, few).find("\"dropped\": 2") != std::string::npos);
    }
    CHECK(std::string_view(cw::Name(cw::LookVerdict::Drifted)) == "drifted");
}
// The vantage (research/119): a Cut about distance, sight or height becomes a walk to a place in sight of the scene's people.
void TestVantage() {
    using O = cw::Opening;
    cw::VantageWant want;
    want.opening = O::Cut;
    want.facts.known = true;
    want.facts.markUnits = 6000.0;   // too far for a walk-in (4000), in sight
    want.facts.sightToMark = true;
    CHECK(cw::VantageWanted(want));
    cw::VantageWant w = want;
    w.opening = O::WalkIn;
    CHECK(!cw::VantageWanted(w));    // only a Cut is replaced
    w = want;
    w.facts.coveredByBlack = true;
    CHECK(!cw::VantageWanted(w));    // the game's own black screen moves him (the owner, 2026-11-13)
    w = want;
    w.facts.peopleMovedUnits = 800.0;
    CHECK(!cw::VantageWanted(w));    // another composition
    w = want;
    w.facts.shepardHidden = true;
    CHECK(!cw::VantageWanted(w));
    w = want;
    w.facts.known = false;
    CHECK(!cw::VantageWanted(w));
    w = want;
    w.held = true;
    CHECK(!cw::VantageWanted(w));    // a seat, an acted-on line, a remote shot

    // The places: the nearest to the player first; one behind the owner counts as farther.
    cw::Vec3 const centre{0.0, 0.0, 0.0};
    cw::Vec3 const player{-3000.0, 0.0, 0.0};  // 30 m west of the scene
    auto const plain = cw::VantageCandidates(centre, player, std::nullopt);
    CHECK(plain.size() == 36);
    CHECK(std::abs(plain[0].x - -200.0) < 1.0 && std::abs(plain[0].y) < 1.0);  // the near ring, on the player's side
    CHECK(std::abs(std::hypot(plain[1].x, plain[1].y) - 200.0) < 1.0 && plain[1].x < -150.0);  // the near ring's next place on his side
    // The next ring out comes before the far side of the near ring.
    auto const at = [&](double x, double y) {
        for (std::size_t i = 0; i < plain.size(); ++i)
            if (std::abs(plain[i].x - x) < 1.0 && std::abs(plain[i].y - y) < 1.0) return i;
        return plain.size();
    };
    CHECK(at(-350.0, 0.0) < at(200.0, 0.0));
    // The owner faces east (0 degrees), away from the player: the west side is behind him, so a place on his east side, though
    // farther from the player, comes before the west ones.
    auto const facing = cw::VantageCandidates(centre, player, 0.0);
    double const off = std::abs(std::atan2(facing[0].y, facing[0].x) * 180.0 / 3.14159265358979323846);
    CHECK(off <= 100.0);  // not behind the owner

    // A place passes with a floor, sight both ways, within the walk and on the player's floor.
    cw::VantageProbe p;
    p.at = {-200.0, 0.0, 20.0};
    p.floor = p.sightToPeople = p.sightFromPlayer = true;
    CHECK(cw::VantageValid(p, player));
    cw::VantageProbe q = p;
    q.floor = false;
    CHECK(!cw::VantageValid(q, player));
    q = p;
    q.sightFromPlayer = false;  // behind a wall from the player: no walk he can see
    CHECK(!cw::VantageValid(q, player));
    q = p;
    q.sightToPeople = false;
    CHECK(!cw::VantageValid(q, player));
    q = p;
    q.at.z = 400.0;  // a deck up
    CHECK(!cw::VantageValid(q, player));
    CHECK(!cw::VantageValid(p, cw::Vec3{-9000.0, 0.0, 0.0}));  // 88 m: too far a walk

    // The marker shows a vantage when nothing else needs it, and a walk's end before it.
    cw::MarkerState ms;
    cw::MarkerFacts mf;
    mf.scene = true;
    mf.player = player;
    mf.vantage = cw::Vec3{-200.0, 0.0, 0.0};
    cw::Marker m = cw::StepMarker(ms, mf, 0.1);
    CHECK(m.need == cw::MarkerNeed::Vantage && m.changed);
    CHECK(std::string(cw::Name(cw::MarkerNeed::Vantage)) == "a place to watch the scene from");
    mf.walkEnd = cw::Vec3{100.0, 0.0, 0.0};
    m = cw::StepMarker(ms, mf, 0.1);
    CHECK(m.need == cw::MarkerNeed::WalkEnd);
}
} // namespace

int RunConversationWorldTests() {
    gFailures = 0;
    TestVantage();
    TestFloorMarker();
    TestWaitingTrigger();
    TestFacingOnFoot();
    TestEyes();
    TestParseMode();
    TestSetPieces();
    TestFlowEntries();
    TestStepPlayer();
    TestRomanceRide();
    TestKeepClear();
    TestSceneRules();
    TestArrangement();
    TestCrops();
    TestSubtitlePoint();
    TestFollowHead();
    TestCircle();
    TestFormation();
    TestClusters();
    TestAuthoredFormation();
    TestMarkWalk();
    TestWalkStep();
    TestWalkAlong();
    TestOutOfReach();
    TestBlockedWalk();
    TestAwayBody();
    TestLatest();
    TestSequelWalk();
    TestClearOfWay();
    TestLookAudit();
    std::printf("conversation world tests: %s\n", gFailures == 0 ? "ok" : "FAILED");
    return gFailures;
}
