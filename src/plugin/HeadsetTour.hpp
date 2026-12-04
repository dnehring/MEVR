// SPDX-License-Identifier: MIT
#pragma once

#include "core/vr/HeadsetTour.hpp"

#include <string>

// The menu's side of the headset tour (research/113): tools/headset-tour.ps1's %LOCALAPPDATA%\MEVR\tour\stop.json read at most
// once a second while the menu asks, and the owner's answer written to tour\answer.json (a temporary name, then a rename, on a
// thread of its own: never a file move in a frame). Shown only while the request files are read (core/DevChannels: a development
// build, or [Debug] requests = 1) and the stop is fresh (its heartbeat, its driver's process alive). Logs `headset tour:`.
// Present thread.
namespace mevr::host::headset_tour {

struct View {
    bool on = false;        // a running driver's stop
    bool answered = false;  // this stop's answer is written: the driver moves on
    vr::headset_tour::Stop stop;
};

View Current();

// The answer for the stop shown, with `report` when a tagged bug report was started with it. False (and `message` why) when no
// tour runs or this stop is answered already.
bool Answer(vr::headset_tour::Answer answer, bool report, std::string& message);

} // namespace mevr::host::headset_tour
