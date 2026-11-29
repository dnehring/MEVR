<!-- SPDX-License-Identifier: MIT -->
# 100. Reporting a bug from inside the headset (2026-11-29)

**Question (the owner, 2026-11-29).** Make bug reporting easier from inside the game: the menu's report, plus a spoken
"report a bug" through the voice recognizer, capturing the scene the way the test loop does, and filing a GitHub issue
automatically. Can that work with the player unauthenticated, and what is the most streamlined loop?

Status: investigation only; nothing is built. The interaction (phrase, gesture, confirmation) goes to the owner as options
first (memory: ask-before-interaction-designs).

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

## Sources

- research/33 section 8 (the report, the redaction, the issue form); docs/systems/installer-and-release.md;
  docs/systems/voice-and-thespian.md; the skill test-loop (snapshots, recordings, player triggers).
- GitHub's documentation on the device flow for GitHub Apps and on user access token expiry, the REST API for issues and
  gists **[verify]**: the facts above are from memory, not checked against the docs in this session.
