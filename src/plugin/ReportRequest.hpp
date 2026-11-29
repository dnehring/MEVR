// SPDX-License-Identifier: MIT
#pragma once

#include <string>

// The in-game side of "Report a problem" (research/33 section 8): the main menu's Advanced > Diagnostics > Report writes
// %LOCALAPPDATA%\MEVR\report.request and starts the setup copy in the ASI folder right away, with
// --report --from-game: a separate process at background priority that reads the logs, writes the zip to the Desktop
// and report.result, and exits. No window (it would take the focus from the game), nothing heavy in the game's process:
// the request file and the process start run on a thread of their own, never the render or game thread. Without the
// setup in the ASI folder (a development deploy) the request waits: MEVR Setup opens on Report a problem next time.
// Also the crash offer: crash-breadcrumbs.txt newer than the last report and the last "no" (install/ReportMarks).
namespace mevr::host::report_request {

// Starts a report. The message for the menu.
void Request(bool snapshot, bool perf, std::string& message);

// The menu's "Report a bug" page (research/100): first, on the report's own thread, a snapshot of the paused game (the menu
// is open) and the last seconds of movement kept in memory (testloop::SaveRecent, %LOCALAPPDATA%\MEVR\reports\recent.mevrrec);
// then the setup as above, with the player's words. Its zip goes to %LOCALAPPDATA%\MEVR\reports (the newest 5 kept), and
// once the game has quit the setup opens the issue page, filled in, and that folder. Nothing is ever sent.
struct BugReport {
    std::string description;  // dictated on the page (may be empty)
    bool snapshot = true;
    bool recent = true;
    bool perf = false;
    bool issueAfterGame = true;
    // Send (research/101): the setup posts a slimmer zip to the report relay, which files the issue; the issue page after the
    // game opens only if that fails. Only after the player's Send, accepted once ([Report] sendAccepted).
    bool send = false;
    std::string relay;    // RelayUrl()
    std::string install;  // InstallId()
    // Development mode (LocalReports): kept on this PC in %LOCALAPPDATA%\MEVR\reports\inbox for the agents, never sent.
    bool local = false;
};
// The owner's development mode: [Report] mode = local, or a development build. Send then keeps reports on this PC for the
// agents (tools/mevr-reports.ps1) instead of the relay; no consent, no issue page.
bool LocalReports();
// The report relay's URL: [Report] relay, else kReportRelay; empty (or "off"): no Send, only Save.
std::string RelayUrl();
// This install's random id for the relay's counter ([Report] install, made once): no name, no machine, no account.
std::string InstallId();
// The player accepted sending reports ([Report] sendAccepted = 1), and Accept writes it.
bool SendAccepted();
void AcceptSend();
void Request(BugReport const& report, std::string& message);
// The last request's outcome for the menu ("Writing the report...", "Saved to the Desktop: ..."), or "" (re-read at most
// every second).
std::string StatusText();
// The game crashed last session and the player hasn't reported it or said no (re-checked at most every 2 s).
bool CrashOffer();
// The player said no: writes the dismissed mark.
void DismissCrash();

} // namespace mevr::host::report_request
