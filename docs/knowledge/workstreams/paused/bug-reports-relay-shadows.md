---
type: Report
title: "Bug reports from the menu, the report relay, shadows at their source, agent workflow"
description: "The menu's Report a bug, the report relay that files issues, development mode's local inbox, and the shadows turned off at their source on each game: what landed, the unrun ME1 hook, how to resume."
tags: [paused-work, reports, relay, shadows]
status: living
timestamp: 2026-11-30T19:00:00Z
generated: { by: claude-code/opus-5.5, at: 2026-11-30T19:00:00Z }
---

# Bug reports from the menu, the report relay, shadows at their source, agent workflow

- Session: Main session ("Claude Code", the owner's own; it started the coordinator local_4be546de); Written: 2026-11-30

**First, before playing ME1 with the installed build:** the installed build 0.5.0+913f6d024e (all three games, installed by
the coordinator on 2026-11-30) contains 6ae5240f, the ME1 hook on `BioGamerProfile.ApplyGraphicsOptions`
(`engine/ShadowOptions`). It has **never run in the game**. Check ME1's log for `shadow options: hooked` and play one
conversation (To resume, step 1).

## Goal

- **In-game bug reporting**, "as streamlined as possible", without losing bugs: the menu's Report a bug, spoken
  descriptions, the 30 s before the menu, issues filed automatically through our relay. In development mode (the owner's
  machine) reports stay local "accessible to my agents by default".
- **Shadows** "permanently disabled instead of continuously toggling them off", consistent on ME1/ME2/ME3.
- Earlier the same days: CLAUDE.md slimmed into docs/systems and skills; the agents' workflow tools (research/93).

## State (all landed on main; nothing uncommitted from this session; pushed only up to 80c4d811)

Workflow and docs:
- 9cbd7455 CLAUDE.md slimmed: system entries to `docs/systems/*.md`, the test loop to the skill `test-loop`; ctest
  `mevr-claude-md` (`tools/check-claude-md.py`, budget 36,000 bytes).
- d6ac51b1, 5969990c `tools/build.ps1 -Test`: a whole tree builds ALL_BUILD + mevr-test-programs, the latter only where the
  tree has it.

Report a bug (research/100):
- d4f345fc Halcyon's logs capped on all three renderers: `src/halcyon/MevrLogRotate.h` (fresh file per launch, `.prev`
  kept, new file past 32 MB).
- bb0788d3 Report a bug on the menu's top bar.
  - Dictation: `plugin/Voice` `SetDictation`, `GetDictation`, `ClearDictation`.
  - The 30 s ring: `plugin/TestLoop` `RecentRing`, `SaveRecent`, `[Report] recentSeconds`.
  - The request: `plugin/ReportRequest` `BugReport`.
  - REPORT.md's "The moment": `install/Report` `ParseMoment`, `Moment`.
  - The mod's status gains `map`.
  - The issue page opens after the game: `tools/setup/Main.cpp` `RunReport`.
- 9e90e6e5 research/100 (the options; section 5 is what was built).

The report relay (research/101):
- 4d2e99e4, 2423e5a3, 7af09d44, 4d8310cb, 80c4d811: `services/report-relay`, the Vercel functions.
  - `api/report.js`: multipart in, private Blob, an issue by the GitHub App, labels `from-game`, `unverified`, `LEn`.
  - `api/cleanup.js`: a daily cron keeping 90 days.
  - `lib/issue.js`: `checkFields`, `neutralize`, `buildIssue`, `clean` for the byte-order mark.
  - Live: the Vercel project `mevr-reports` (team `daniel-nehrings-projects`), production
    `https://mevr-reports-daniel-nehrings-projects.vercel.app/api/report`. GitHub App ID 5983103 is installed on MEVR.
    Test issue #2 was filed through it.
- a84fc050 Send in the game.
  - Upload: `install/report::UploadZip` (budget `kUploadBudget` 3.8 MB), `MultipartBody`, `ReadRelayAnswer`,
    `install/http::Post`.
  - Consent: `[Report] sendAccepted`.
  - Install ID: `[Report] install`.
- 438af7c4 `kReportRelay` = the production URL: Send on by default.
- d075dc26 research/101: the Vercel setup record.
- b6ba027a Development mode: `[Report] mode = local` (set on the owner's machine) or a development build.
  - Send writes `%LOCALAPPDATA%\MEVR\reports\inbox\<stamp>-<game>\` (`install/report::WriteInbox`; the newest 30 kept).
  - `tools/mevr-reports.ps1` (`-Show latest`, `-Seen`, `-New`, `-Mode`).
  - The SessionStart note counts unread reports: `tools/hooks/guard.py` `new_reports`, `reports_note`.
  - `mevr-status.ps1` has a `reports:` line.
- 6ea62bca Reports at below-normal priority instead of PROCESS_MODE_BACKGROUND: 84 s became under a second.
  - PNGs are stored, not deflated (`install/Zip`).
  - No zip in local mode (`Options::noZip`).
  - Another game's crash isn't the headline (`OtherGamesCrash`).
- 0bb4c5a8 Main menu: A clicks the control under the pointer, and a squeezed trigger keeps the pointer still until 28 px
  (`kClickSlopPx`, `plugin/MainMenu.cpp`).

Shadows:
- e9d90f70 research/62 "The shadows at their source": ME1 profile bit, ME3 option 124, ME2 has no re-apply path.
- 6ae5240f The shadows change:
  - `engine/ShadowOptions` (ME1 pre-hook on `0x9FF380`, the options' copy with +0xAC bit 3 cleared).
  - ME2's and ME3's live shadow switches in `engine/Addresses.hpp`.
  - `game/SystemSettings` `ReadLiveShadows` on every game.
  - The parity ledger's R12 row.

Installed: all of the above, in 0.5.0+913f6d024e on ME1, ME2 and ME3.

## Verified

- ctest 96/96 on `build`; build-trilogy's changed targets and build-mono whole, after each landing.
  - `mevr-tests`: ReportTests `TestMoment`, `TestInbox`, `TestOtherGamesCrashAndStore`, the new address patterns
    against the dumps.
  - `mevr-hook-guard`, `mevr-rva-table`, the three `system-settings` tests, `mevr-parity-ledger`.
- The relay: `npm run check`, `npm test` (6/6). The deployed relay filed issue #2 by `curl`.
- The owner used Report a bug in the headset, on ME1 and ME2 (2026-11-29, 16+ reports in the inbox). The setup's report
  took 84 s in the game before 6ea62bca; it now takes 0.4 s outside the game, measured with build-mono's
  `MEVR-Setup.exe --report --snapshot`.
- Three of the owner's reports were checked against their logs:
  - Ashley's ME1 conversation is on the 3D screen: real. `cha00_humanfemale_ashley_dlg` is classed as a set piece.
  - Shadows in ME1 conversations: real. The game re-applies them.
  - The ME2 pistol appears late on draw: likely, not proven.

## Not verified / known problems

1. **The ME1 `ApplyGraphicsOptions` hook has never run in the game.** It is installed. Expect `shadow options: hooked
   BioGamerProfile::ApplyGraphicsOptions` in LE1MEVR.log. Shadows should stay off in conversations, and after one, the
   log should read `back to gameplay ...: the shadows are still as wanted ... nothing sent`.
2. ME2's and ME3's live switch reads haven't been seen in the game. The same log line should appear after a return.
3. ME3 still turns DynamicShadows on through profile option 124 (`0xC08940`). The mod corrects it after the scene. The
   source fix is not built: confirm what option 124 is and which value means off.
4. Send hasn't been pressed from the headset with relay mode on: the owner's machine is in local mode.
5. The Normandy door decal is seen in the right eye only (ME1, the owner's report). The suspected cause is One Draw's
   replay: the decals' uncopied per-frame vertices, or first-eye-only decal choices (research/37's list). Not
   reproduced; the 17:37 cargo-bay snapshot shows the ceiling stencil in both eyes.
6. The test issue #2 is still open on GitHub, and three failed test zips are in the relay's private store (they expire in
   90 days).
7. Bugs the reports found, not fixed (other sessions may own them):
   - Ashley's conversation is classed a set piece, so it stays on the 3D screen.
   - Shadows in conversations: ME1 should be fixed by 6ae5240f once verified; ME3 remains.
   - The ME2 pistol draw is not visible for a moment.
8. The menu's report switches (snapshot, movements) were off in one report. The cause is unknown: maybe the old
   drag-click, fixed in 0bb4c5a8.

## To resume

1. **Check the shadows hook on ME1** (skill `fake-headset-run`; one game run at a time:
   `tools/le2-halcyon-run/run-lock.ps1 -Take -Wait` in the background).
   - Launch ME1 with the installed build.
   - `tools/mevr-log.ps1 -Game LE1 -Tag 'shadow options'` should show it hooked.
   - Play a squad conversation on the Normandy. `-Tag 'system settings'` after it should show "nothing sent".
   - A snapshot during the conversation (`tools/snapshot.ps1`) should show no character shadows in either eye.
   - In the same run, walk to the door with the "ME1" decal and take a snapshot. Compare the `-left-world.png` and
     `-right-world.png` crops.
2. Read research/62 "The shadows at their source" before any shadow change. ME3's source fix is a profile option 124
   write (reflection `SetOption`) or a hook on `0xC08940`; it needs option 124 confirmed in the game first.
3. Reports:
   - `tools/mevr-reports.ps1 -New` lists what the owner sent; read REPORT.md, then mark each `-Seen`.
   - The relay is documented in `services/report-relay/README.md` and research/101 ("Local mode", the gotcha about
     piping to `vercel env add` from Windows PowerShell).
4. Decals: research/37's list of first-eye-only data, and `plugin/DrawReplay.cpp` (maps "too big to copy", around line
   788).

## Waiting on the owner

- Run the ME1 shadows check on the fake headset now (about 15 minutes of the game), or test it in the headset yourself?
- Should ME2's and ME3's shadows come back (measured at 0.2-0.3 ms on ME2), checked eye against eye first? Or stay off?
- The Normandy decal: a fake-headset run to that door, or a Report a bug from you standing at it (it saves both eyes)?
- Close test issue #2 on GitHub? (It's public content; your call.)
