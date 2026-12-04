// SPDX-License-Identifier: MIT
// Offline tests for the headset tour's files (research/113, core/vr/HeadsetTour): the driver's stop.json as the menu reads it,
// the answer.json the menu writes, the freshness rule, the menu's texts, the report tag; and the menu rows the Tour section binds
// (core/vr/MenuSettings).

#include "core/Json.hpp"
#include "core/vr/HeadsetTour.hpp"
#include "core/vr/MenuSettings.hpp"

#include <cstdio>
#include <string>

namespace {

int gFailures = 0;

void Check(bool ok, char const* what, int line) {
    if (!ok) {
        std::printf("FAIL tests/HeadsetTourTests.cpp line %d: %s\n", line, what);
        ++gFailures;
    }
}
#define CHECK(expr) Check((expr), #expr, __LINE__)

namespace tour = mevr::vr::headset_tour;
namespace json = mevr::json;

// What tools/headset-tour.ps1 writes (Write-TourStop).
constexpr char kStop[] = R"({"id":"LE2:arvend_hackett_d","game":"LE2","key":"arvend_hackett_d","kind":"framed",
 "title":"Hackett on the Normandy","check":"Do you stand where the scene puts you?","how":"Walk up to the comm and press A",
 "state":"ready","message":"","index":3,"count":12,"seq":7,"pid":4242,"heartbeat":1764790000})";

void TestParse() {
    std::string error;
    auto const stop = tour::ParseStop(kStop, &error);
    CHECK(stop.has_value());
    if (!stop) {
        std::printf("  (%s)\n", error.c_str());
        return;
    }
    CHECK(stop->id == "LE2:arvend_hackett_d" && stop->game == "LE2" && stop->key == "arvend_hackett_d");
    CHECK(stop->index == 3 && stop->count == 12 && stop->seq == 7 && stop->pid == 4242u);
    CHECK(stop->heartbeat == 1764790000.0);
    CHECK(stop->check == "Do you stand where the scene puts you?");
    CHECK(tour::Progress(*stop) == "Stop 3 of 12");
    CHECK(tour::GameTitle(stop->game) == "Mass Effect 2" && tour::GameTitle("LE1") == "Mass Effect");
    CHECK(tour::ReportTag(*stop) == "tour:LE2:arvend_hackett_d");
    CHECK(tour::TaggedDescription(*stop, "the wheel shimmers") == "[tour:LE2:arvend_hackett_d] the wheel shimmers");
    CHECK(tour::TaggedDescription(*stop, "") == "[tour:LE2:arvend_hackett_d]");
}

void TestRefused() {
    std::string error;
    CHECK(!tour::ParseStop("not json", &error) && !error.empty());
    CHECK(!tour::ParseStop("[1,2]"));
    CHECK(!tour::ParseStop(R"({"game":"LE2","index":1,"count":2})"));                          // no id
    CHECK(!tour::ParseStop(R"({"id":"x","game":"LE4","index":1,"count":2})"));                 // no such game
    CHECK(!tour::ParseStop(R"({"id":"x","game":"LE1","index":3,"count":2})"));                 // past the end
    CHECK(!tour::ParseStop(R"({"id":"x","game":"LE1","index":0,"count":2})"));                 // 1-based
    CHECK(!tour::ParseStop(R"({"id":"x","game":"LE1","index":1.5,"count":2})"));               // whole numbers
    CHECK(!tour::ParseStop(R"({"id":"x","game":"LE1","index":1,"count":2,"seq":-1})"));
    auto const plain = tour::ParseStop(R"({"id":"x","game":"LE3","index":1,"count":1})");
    CHECK(plain && plain->state == "ready" && plain->seq == 0 && plain->pid == 0u);           // the defaults
}

void TestClean() {
    // Control characters become spaces; a long text is cut on a character's boundary (here a 2-byte e acute).
    std::string longTitle(tour::kMaxText - 1, 'a');
    longTitle += "\xC3\xA9tail";
    std::string const text = R"({"id":"x","game":"LE1","index":1,"count":1,"title":")" + longTitle + R"(","check":"one\ntwo"})";
    auto const stop = tour::ParseStop(text);
    CHECK(stop.has_value());
    if (stop) {
        CHECK(stop->check == "one two");
        CHECK(stop->title.size() == tour::kMaxText - 1);   // the e acute would straddle the cut: dropped whole
    }
}

void TestAnswer() {
    auto const stop = tour::ParseStop(kStop);
    CHECK(stop.has_value());
    if (!stop) return;
    std::string const text = tour::AnswerJson(*stop, tour::Answer::Problem, true, 1764790123.6);
    auto const back = json::Parse(text);
    CHECK(back.has_value());
    if (back) {
        CHECK(back->String("id") == "LE2:arvend_hackett_d");
        CHECK(back->Number("seq") == 7.0);
        CHECK(back->String("answer") == "problem");
        CHECK(back->Bool("report"));
        CHECK(back->Number("at") == 1764790123.0);
    }
    for (tour::Answer const a : {tour::Answer::Good, tour::Answer::Problem, tour::Answer::Again, tour::Answer::Skip, tour::Answer::End}) {
        CHECK(tour::AnswerFromName(tour::Name(a)) == a);
        CHECK(std::string(tour::Label(a)) != "?");
    }
    CHECK(!tour::AnswerFromName("Good"));   // the file's words only, lower case
    CHECK(std::string(tour::Label(tour::Answer::Skip)) == "Next");
}

void TestFresh() {
    tour::Stop stop;
    stop.heartbeat = 1000.0;
    CHECK(tour::Fresh(stop, 1000.0));
    CHECK(tour::Fresh(stop, 1000.0 + tour::kStaleSeconds));
    CHECK(!tour::Fresh(stop, 1000.0 + tour::kStaleSeconds + 1.0));   // the driver stopped writing
    CHECK(!tour::Fresh(stop, 1000.0 - tour::kStaleSeconds - 1.0));   // another clock
    stop.heartbeat = 0.0;
    CHECK(!tour::Fresh(stop, 1764790000.0));                         // never written
}

void TestStateText() {
    tour::Stop stop;
    stop.state = "loading";
    CHECK(tour::StateText(stop).find("Loading") == 0);
    stop.state = "not-started";
    stop.message = "Walk up to the comm and press A.";
    CHECK(tour::StateText(stop).find("couldn't start") != std::string::npos);
    CHECK(tour::StateText(stop).find("press A.") != std::string::npos);
    stop.state = "ready";
    stop.message.clear();
    CHECK(tour::StateText(stop).find("playing") != std::string::npos);
}

void TestMenuRows() {
    namespace ms = mevr::vr::menu_settings;
    // The Tour section's rows: read only (Text, or local flags), none of them written to the settings file.
    for (char const* key : {"tour_on", "tour_answered", "tour_report", "tour_progress", "tour_title", "tour_game", "tour_check",
             "tour_how", "tour_state", "tour_tag", "tour_msg"}) {
        ms::Field const* f = ms::Find(key);
        CHECK(f != nullptr);
        if (f != nullptr) {
            CHECK(f->local || f->type == ms::Type::Text);
        }
    }
}

}  // namespace

int RunHeadsetTourTests() {
    TestParse();
    TestRefused();
    TestClean();
    TestAnswer();
    TestFresh();
    TestStateText();
    TestMenuRows();
    return gFailures;
}
