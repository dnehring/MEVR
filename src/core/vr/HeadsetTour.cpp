// SPDX-License-Identifier: MIT
#include "core/vr/HeadsetTour.hpp"

#include "core/Json.hpp"

#include <algorithm>
#include <cmath>
#include <format>

namespace mevr::vr::headset_tour {
namespace {

// A text from the file as the menu shows it: control characters (a newline included) become spaces, cut to kMaxText bytes
// without splitting a UTF-8 sequence.
std::string Clean(std::string const& text) {
    std::string out;
    out.reserve(std::min(text.size(), kMaxText));
    for (char const c : text) {
        out += static_cast<unsigned char>(c) < 0x20 || c == 0x7F ? ' ' : c;
    }
    if (out.size() > kMaxText) {
        std::size_t cut = kMaxText;
        while (cut > 0 && (static_cast<unsigned char>(out[cut]) & 0xC0) == 0x80) {
            --cut;
        }
        out.resize(cut);
    }
    return out;
}

bool Whole(double value, double lowest, double highest) {
    return std::isfinite(value) && value >= lowest && value <= highest && std::floor(value) == value;
}

}  // namespace

std::optional<Stop> ParseStop(std::string_view text, std::string* error) {
    auto const fail = [&](std::string const& why) -> std::optional<Stop> {
        if (error != nullptr) {
            *error = why;
        }
        return std::nullopt;
    };
    std::string parseError;
    std::optional<json::Value> const value = json::Parse(text, &parseError);
    if (!value) {
        return fail("not JSON: " + parseError);
    }
    if (!value->IsObject()) {
        return fail("not a JSON object");
    }
    Stop stop;
    stop.id = Clean(value->String("id"));
    stop.game = Clean(value->String("game"));
    if (stop.id.empty()) {
        return fail("no id");
    }
    if (stop.game != "LE1" && stop.game != "LE2" && stop.game != "LE3") {
        return fail("game '" + stop.game + "' isn't LE1, LE2 or LE3");
    }
    stop.key = Clean(value->String("key"));
    stop.kind = Clean(value->String("kind"));
    stop.title = Clean(value->String("title"));
    stop.check = Clean(value->String("check"));
    stop.how = Clean(value->String("how"));
    stop.state = Clean(value->String("state", "ready"));
    stop.message = Clean(value->String("message"));
    double const index = value->Number("index", 0.0);
    double const count = value->Number("count", 0.0);
    double const seq = value->Number("seq", 0.0);
    double const pid = value->Number("pid", 0.0);
    if (!Whole(count, 1.0, 10000.0) || !Whole(index, 1.0, count)) {
        return fail(std::format("stop {} of {} isn't a stop of the tour", index, count));
    }
    if (!Whole(seq, 0.0, 9.0e15) || !Whole(pid, 0.0, 4294967295.0)) {
        return fail("seq or pid isn't a whole number");
    }
    stop.index = static_cast<int>(index);
    stop.count = static_cast<int>(count);
    stop.seq = static_cast<std::int64_t>(seq);
    stop.pid = static_cast<std::uint32_t>(pid);
    stop.heartbeat = value->Number("heartbeat", 0.0);
    return stop;
}

char const* Name(Answer answer) {
    switch (answer) {
    case Answer::Good: return "good";
    case Answer::Problem: return "problem";
    case Answer::Again: return "again";
    case Answer::Skip: return "skip";
    case Answer::End: return "end";
    }
    return "?";
}

std::optional<Answer> AnswerFromName(std::string_view name) {
    for (Answer const a : {Answer::Good, Answer::Problem, Answer::Again, Answer::Skip, Answer::End}) {
        if (name == Name(a)) {
            return a;
        }
    }
    return std::nullopt;
}

char const* Label(Answer answer) {
    switch (answer) {
    case Answer::Good: return "Looks right";
    case Answer::Problem: return "Problem";
    case Answer::Again: return "Play again";
    case Answer::Skip: return "Next";
    case Answer::End: return "End tour";
    }
    return "?";
}

std::string AnswerJson(Stop const& stop, Answer answer, bool report, double unixNow) {
    json::Value out = json::Value::Object();
    out["id"] = stop.id;
    out["seq"] = static_cast<std::int64_t>(stop.seq);
    out["answer"] = Name(answer);
    out["report"] = report;
    out["at"] = std::floor(unixNow);
    return json::Write(out);
}

bool Fresh(Stop const& stop, double unixNow) {
    return std::isfinite(stop.heartbeat) && std::fabs(unixNow - stop.heartbeat) <= kStaleSeconds;
}

std::string Progress(Stop const& stop) {
    return std::format("Stop {} of {}", stop.index, stop.count);
}

std::string GameTitle(std::string_view game) {
    if (game == "LE1") return "Mass Effect";
    if (game == "LE2") return "Mass Effect 2";
    if (game == "LE3") return "Mass Effect 3";
    return std::string(game);
}

std::string StateText(Stop const& stop) {
    std::string text;
    if (stop.state == "loading") {
        text = "Loading the scene's save and starting it...";
    } else if (stop.state == "press-a") {
        text = "Press A to start it (it starts the way a player's use does).";
    } else if (stop.state == "not-started") {
        text = "The tour couldn't start this one by itself.";
    } else {
        text = "The scene is playing: watch it, then answer.";
    }
    if (!stop.message.empty()) {
        text += " " + stop.message;
    }
    return text;
}

std::string ReportTag(Stop const& stop) {
    return "tour:" + stop.id;
}

std::string TaggedDescription(Stop const& stop, std::string_view description) {
    std::string out = "[" + ReportTag(stop) + "]";
    if (!description.empty()) {
        out += " ";
        out += description;
    }
    return out;
}

} // namespace mevr::vr::headset_tour
