// SPDX-License-Identifier: MIT
#pragma once

#include <string>

// The in-game side of MEVR-Setup's optional content (research/33): the main menu's Display page lists the packs the
// setup installed (ASI\MEVR-install.json) and offers "Install after I quit", which writes
// %LOCALAPPDATA%\MEVR\setup.request; when the game exits (the host's ExitProcess hook) the setup copy in the ASI
// folder is started with --request --wait-pid <our pid>, and opens on Optional content once the game has gone.
namespace mevr::host::setup_request {

// "ALOT for ME1, ..." or "None yet" (re-read at most every 2 s).
std::string InstalledPacksText();
// The menu's top-bar line when MEVR Setup's last update check (%LOCALAPPDATA%\MEVR\update-check.json, core/UpdateNotice)
// found a release newer than `running`; "" otherwise. Re-read at most every 10 s; the game never goes online itself.
std::string UpdateNoticeText(std::string const& running);
// Reads the manifest's eyeSizeAtFirstStart flag, set by MEVR Setup's Automatic resolution. False without a manifest.
bool EyeSizeAtFirstStart();
// Writes the request. The message for the menu either way.
bool Request(std::string& message, bool characterTextures = false);
// Ask the installed Setup to close the requesting game's window and relaunch after exit.
std::string RestartGame(void* gameWindow);
// At exit: starts the setup if a request is waiting and the setup is in the ASI folder. Never blocks.
void LaunchIfRequested();

} // namespace mevr::host::setup_request
