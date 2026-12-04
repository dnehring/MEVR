// SPDX-License-Identifier: MIT
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

// The headset tour (research/113): tools/headset-tour.ps1 walks the owner through first-person scenes of the three games in
// the real headset. For each stop it writes %LOCALAPPDATA%\MEVR\tour\stop.json (this module reads it), loads the stop's save
// and starts the scene; the owner opens our menu, whose Tour section shows the stop, and answers with one click, which writes
// tour\answer.json (this module writes it) for the driver to record. A developer tool: nothing shows unless a driver runs.
// Game-independent: the parsing, the answer's file, the texts the menu shows and the freshness rule, unit-tested
// (tests/HeadsetTourTests.cpp); plugin/HeadsetTour reads and writes the files.
namespace mevr::vr::headset_tour {

// The driver rewrites stop.json (its heartbeat) every 20 s while it waits; an older one is a driver that stopped.
inline constexpr double kStaleSeconds = 90.0;
// Each text from the file is cut to this many bytes (a title, a question: a line or two in the menu).
inline constexpr std::size_t kMaxText = 600;

struct Stop {
    std::string id;       // "LE2:arvend_hackett_d": unique in the tour, the verdict's and the report tag's name
    std::string game;     // LE1, LE2 or LE3
    std::string key;      // the scene's key (a conversation, a moment)
    std::string kind;     // framed, stage, moment...
    std::string title;    // what the scene is, in words
    std::string check;    // the question for the owner
    std::string how;      // how to start it by hand when the driver couldn't
    std::string state;    // loading | ready | press-a | not-started
    std::string message;  // the driver's line about the state
    int index = 0;        // 1-based
    int count = 0;
    std::int64_t seq = 0;    // a new number for every stop shown (Play again shows the same stop with a new one)
    std::uint32_t pid = 0;   // the driver's process (0: not checked)
    double heartbeat = 0.0;  // when the driver last wrote the file (Unix seconds)
};

// stop.json; nullopt (and `error`) when it isn't a stop: not JSON, no id or game, a count that isn't one.
std::optional<Stop> ParseStop(std::string_view text, std::string* error = nullptr);

enum class Answer { Good, Problem, Again, Skip, End };
char const* Name(Answer answer);                         // good, problem, again, skip, end (the file's words)
std::optional<Answer> AnswerFromName(std::string_view name);
char const* Label(Answer answer);                        // Looks right, Problem, Play again, Next, End tour

// answer.json for the stop shown: {"answer", "at", "id", "report", "seq"}. `report`: a bug report tagged with the stop was
// started with it (the driver waits for it in reports\inbox).
std::string AnswerJson(Stop const& stop, Answer answer, bool report, double unixNow);

// The heartbeat is no older than kStaleSeconds (nor that far ahead: another clock).
bool Fresh(Stop const& stop, double unixNow);

std::string Progress(Stop const& stop);              // "Stop 3 of 12"
std::string GameTitle(std::string_view game);        // "Mass Effect 2"
std::string StateText(Stop const& stop);             // the state's line for the menu
std::string ReportTag(Stop const& stop);             // "tour:LE2:arvend_hackett_d"
// A report's description with the tag in front ("[tour:LE2:arvend_hackett_d] what the owner said"), so the report's folder
// is found by its stop (tools/headset-tour.ps1 reads report.json's description).
std::string TaggedDescription(Stop const& stop, std::string_view description);

} // namespace mevr::vr::headset_tour
