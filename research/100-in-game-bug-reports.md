<!-- SPDX-License-Identifier: MIT -->
# 100. Reporting a bug from inside the headset (2026-11-29)

**Question (the owner, 2026-11-29).** Make bug reporting easier from inside the game: the menu's report, plus a spoken
"report a bug" through the voice recognizer, capturing the scene the way the test loop does, and filing a GitHub issue
automatically. Can that work with the player unauthenticated, and what is the most streamlined loop?

Status: step 1 built 2026-11-29 (section 5), on the owner's choices: in our menu, not a gameplay phrase ("we risk not
properly reporting them if it's just through typical gameplay"), the 30 s kept in memory only, the newest few reports kept,
and Halcyon's log capped in the same work. Routes B and C (section 2) are not built.

## 1. What exists

- **The report** (research/33 section 8, docs/systems/installer-and-release.md "Report a problem"): the menu's Advanced >
  Diagnostics > Report (`plugin/ReportRequest`) starts `ASI\MEVR-Setup.exe --report --from-game` at once, at background
  priority. It writes a redacted `MEVR-report-<date-time>.zip` to the Desktop, with REPORT.md first (versions, GPU, runtime,
  headset, the session's errors, the crash, settings off their defaults, a prompt for an AI assistant), the logs, settings,
  and optionally the newest snapshot and frame timing. A crash makes the menu and the setup offer one. **Nothing is ever
  uploaded.** The setup's "Open a GitHub issue" opens `issues/new?template=bug.yml&...` with the non-personal summary only;
  the player attaches the zip by hand in a browser.
- **The scene capture** (the skill test-loop): eye snapshots (both eyes, our quads, a JSON of poses and the mod's state),
  `.mevrrec` recordings (head, both controllers, inputs, the floor sample) that replay on the fake headset. The player has
  triggers: a quick tap of both stick clicks = snapshot, and the menu's Diagnostics > Snapshot and Record.
- **The voice path** (docs/systems/voice-and-thespian.md): hold the left grip at the left ear, speak, let go. Moonshine
  streams a **free transcript**, and `game/Voice` hands the text to `squad_orders::Say`. So free dictation already exists;
  only the routing to squad orders is specific.

So the capture and the redaction are done. What costs the player today is: noticing the bug, taking off the headset,
finding the zip, opening a browser, signing in, writing what happened from memory, and attaching the file.

## 2. Can the game file an issue with no sign-in?

**Not directly.** Creating an issue through GitHub's API needs a credential with write access to issues. Any token built
into a public binary is public: anyone could extract it and spam, edit or close issues. GitHub also has **no API for issue
attachments** (the drag-and-drop upload is web-only) **[verify]**, so even a signed-in call cannot attach the zip.

There are three honest routes:

| Route | Player's cost | Our cost | Logs | Abuse |
|---|---|---|---|---|
| A. **Pre-filled issue URL** (today) | browser + GitHub sign-in + attach by hand | none | the player attaches them, publicly | GitHub's own |
| B. **Sign in once with GitHub's device flow** | once: read an 8-character code in the menu (or a QR on the phone), approve at github.com/login/device; then one button | a GitHub App (client ID only, no secret in the binary), a token kept with DPAPI | not attachable through the API: summary in the issue; logs as a **secret gist** or kept local | none new: issues come from real accounts |
| C. **Our relay** (a small serverless endpoint holding a GitHub App's key) | none: one "Send" in the headset | hosting it, a privacy notice, rate limits, triage of anonymous reports | private storage (a bucket the owner reads), never the public issue | ours to handle: an endpoint anyone can POST to |

Route B: a GitHub App's user token can be limited to **Issues: write on this one repository** (an OAuth App would need
`public_repo`, write access to all the player's public repos). It expires after 8 h with a refresh token good for 6 months
**[verify]**, so the player signs in about twice a year. Gists are a separate account permission and are unlisted, not
private **[verify]**: logs placed there are readable by anyone with the link, even redacted. B keeps us serverless and
accountable, but the logs problem stays.

Route C is the only truly unauthenticated one. It is a real service: a Worker or Function, storage for the zips, a key per
install plus IP rate limits and size caps, issues labelled `from-game` and `unverified` (or held in a queue the owner
promotes), and a privacy statement because we would now receive files. The zip is already redacted (research/33's
redaction: user, computer, e-mail, profile paths), but it still needs **explicit consent per report** in the headset,
showing what is sent.

## 3. The streamlined loop (any route)

1. **Start it where the player is.** Three entry points, all ending in the same request: the menu's Report (exists); a
   spoken phrase on the radio (left grip at the ear, "report a bug" or "bug report"), recognised by the voice rules before
   squad orders (`core/vr/VoiceGesture` / `game/Voice`); and the crash offer (exists). Players without the voice DLL still
   have the menu.
2. **Capture the moment, then ask.** On the trigger, at once: a snapshot (both eyes, the state JSON), and the **last 30 s
   of the pose and input recording** from a ring buffer, so the report holds what happened just before, not after the
   player opened a menu. Today a recording only starts on request, so this needs an always-on ring (head, controllers and
   inputs are small: about 90 frames/s × a few hundred bytes). Add the level, the conversation or scene in play (the scene
   ledger's key), the squad, the weapon and the active features to REPORT.md.
3. **Let them say what happened.** A second listen (same grip gesture, or a short window right after the phrase) records
   free dictation, and the transcript becomes REPORT.md's "What happened". Optionally keep the WAV for a misheard line;
   it is the player's voice, so it is opt-in. A two-line summary in the menu with **Send / Save only / Cancel**.
4. **Hand it off.**
   - Route A: save the zip as today, and queue "open the issue page" for when the player quits, or show it in the Setup's
     Welcome page next launch. No browser in VR.
   - Route B: if signed in, Send files the issue at once (title from the transcript, body the summary and the
     description, labels `from-game`, the build's commit) and answers "Filed as #123" in the menu. The zip stays on the
     Desktop, and the issue says to attach it.
   - Route C: Send uploads the zip to private storage, and the relay files the issue with the summary and a link only the
     owner can open.
5. **Close the loop.** The issue's number goes into `%LOCALAPPDATA%\MEVR\reports.json`. The setup's update check could
   later say "the bug you reported in #123 is fixed in 0.5.1". Our recordings also replay on the fake headset, so a filed
   report can be reproduced without the player.

## 4. Recommendation

Build it in two steps, each useful alone:

1. **No server, no sign-in (Route A++):** the voice phrase, the 30 s ring recording, the dictated description, the scene
   context in REPORT.md, and handing off after the session. This removes almost all of the player's effort except the
   final paste and attach, and adds no service or privacy surface. All the parts are ours: `game/Voice`, `plugin/Voice`,
   `plugin/ReportRequest`, `install/Report`, the recorder.
2. **Then decide between B and C,** depending on whether anonymous reports are worth running a service. B is the
   cheaper, safer default (filed as the player, no logs uploaded by us). C is the only path with zero sign-in and private
   logs, but it means hosting, consent and moderation.

Questions for the owner: the phrase and gesture; whether the 30 s ring recording is on by default (memory, a little CPU);
whether voice clips may go into reports; B or C (or neither) for step 2; where logs may live if not the public issue.

## 5. Step 1 as built (2026-11-29)

The owner's answers: the report lives in our menu (a gameplay phrase risks reports not being made properly), the issue is
not posted automatically, the player's disk is treated with care, and Halcyon's log is capped in the same work.

1. **The page.** The top bar's **Report a bug** (`assets/menu/main.rml`, section `report`) sits beside Game menu. Opening
   the menu already pauses the game on foot and in the Mako. The page has:
   - **Speak / Stop:** dictation through the recognizer; a second Speak adds to the text; Clear starts again.
   - The text as it is heard.
   - Two toggles: the snapshot, and the movements before the menu (both on).
   - **Save**, and the outcome. Without the voice DLL or its models, the page says so, and the description is written on
     the issue page afterwards.

   Keys: `bug_*` in `core/vr/MenuSettings`. Commands `bug_speak`, `bug_clear`, `bug_save` in `plugin/MainMenuSettings`.
   Closing the menu, or leaving the page, stops a dictation.
2. **Dictation** (`plugin/Voice`: `SetDictation`, `GetDictation`, `ClearDictation`). Speak listens like the push-to-talk.
   From Speak until the listen's final words after Stop, the recognizer's lines are taken for the description, and
   `TakeLine` gives the mod nothing, so a description is never an order.
3. **The last 30 s** (`plugin/TestLoop`: `RecentRing`, `TickRecent`, `SaveRecent`).
   - Every headset frame goes into a ring of 4,096 recording frames, about 1.5 MB in memory, never written by itself.
   - While the main menu is open (or a replay runs) it takes no frames, so it holds the seconds before the player opened
     the menu.
   - `[Report] recentSeconds` (30, at most 60; 0 turns it off) is read once.
   - `SaveRecent` asks the Present thread for an ordered copy (up to 2 s), then writes a `.mevrrec` from the caller's
     thread.
4. **The request** (`plugin/ReportRequest`: `BugReport`, `Request(BugReport, ...)`). On its own thread, never in a frame:
   1. a snapshot tagged `report` (waits up to 10 s);
   2. the movements to `%LOCALAPPDATA%\MEVR\reports\recent.mevrrec`;
   3. `report.request` with `menuReport`, `description`, `recent`, `issueAfterGame` and the game's `pid`;
   4. the setup's `--report --from-game` as before.
5. **The report** (`install/Report`).
   - REPORT.md opens with **The moment**: the player's words; the level (`mod.map`, which the mod's status now carries:
     the World's package); the weapon in hand and the game mode, from the snapshot's mod state; the snapshot; the
     seconds of movement.
   - The eyes come from the snapshot's `-left-world.png` / `-right-world.png`, the paused game without the menu
     (`Options::worldEyes`).
   - The recording is in the zip as `recording/recent.mevrrec`, and its file in `reports\` is deleted.
   - The issue URL takes the description as its title and as the form's `happened` field, cut to stay under 7 KB.
   - Menu reports go to `%LOCALAPPDATA%\MEVR\reports`, and only the newest 5 `MEVR-report-*.zip` stay
     (`Options::keepNewest`, `OldReports`). The setup's own Report page still writes to the Desktop.
   - Unit-tested in `tests/ReportTests.cpp` `TestMoment`.
6. **After the game** (`tools/setup/Main.cpp` `RunReport`). The setup process waits on the game's process handle (no
   polling, background priority). When the game ends, it goes back to normal priority (a browser started from a
   below-normal process would inherit it) and opens the pre-filled issue page and Explorer with the zip selected. Nothing
   is sent: the player reads, signs in, attaches and submits.
7. **Halcyon's logs capped** (`src/halcyon/MevrLogRotate.h`, `[MEVR]` in each `logger.cpp`). This covers
   `MELEVR_Log.txt` (LE1), `MELE2VR_Log.txt` (LE2) and `ME3PassiveDxgiProbe.log` (LE3).
   - Each launch starts a fresh file and keeps the one before as `<name>.prev<ext>`.
   - A launch's file past 32 MB moves there too, and a new one starts, so the newest lines stay.
   - Each game holds at most about 64 MB. LE1 had rotated only files over 16 MB, and only at a launch; the sequels never
     rotated.

**Disk writes, all told:** nothing during play beyond the logs, which are now capped. A Save writes one zip of a few MB
(the logs are trimmed as before) plus a snapshot's PNGs, which the existing 2 GB snapshot budget prunes. The reports folder
keeps 5 zips.

**Not verified yet:** in the headset (the page, dictation in a real room, the issue page after quitting). On the fake headset
by script: the page's Save with the snapshot and the ring (`notes/headset-checklist.md`).

## Sources

- research/33 section 8 (the report, the redaction, the issue form); docs/systems/installer-and-release.md;
  docs/systems/voice-and-thespian.md; the skill test-loop (snapshots, recordings, player triggers).
- GitHub's documentation on the device flow for GitHub Apps and on user access token expiry, the REST API for issues and
  gists **[verify]**: the facts above are from memory, not checked against the docs in this session.
