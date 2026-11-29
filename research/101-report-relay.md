<!-- SPDX-License-Identifier: MIT -->
# 101. The report relay: in-game bug reports filed with no sign-in (2026-11-29)

**Question (the owner, 2026-11-29).** "Is there a way we can automatically file the issue? We want to retain bugs and make it
as easy for someone to file." This is research/100's route C, on the owner's paid Vercel plan, which is shared with another
product.

## Decision

- **Where it lives:** a service of our own on Vercel, in this repository at `services/report-relay`. Vercel imports the
  repository with that folder as the project's Root Directory, and an Ignored Build Step skips pushes that don't touch it.
  One repository: the relay's code moves with the game's side of it, and the public repository holds no secret.
- **The template:** no Vercel template fits. Its Blob starters are Next.js upload pages, and we need one function, a
  private store and a GitHub App. So the relay follows the plain Vercel Functions shape: `api/*.js` exporting `POST` /
  `GET` web handlers, `vercel.json` for the cron. It uses two libraries, `@vercel/blob` 2.9.0 (private access:
  `access: 'private'`) and `octokit` 5.0.5 (`App.getInstallationOctokit`).
- **How the zip arrives:** a single multipart POST, so the game's C++ needs no Blob client protocol. Vercel's request
  limit is about 4.5 MB **[verify]**, so the game sends at most 4 MB: the logs zip small, and the eye images go as
  reduced JPEGs (research/100 section 5's zip, slimmed for upload). Blob 2.9's presigned uploads
  (`handleUploadPresigned`, `uploadPresigned`) would lift the limit later, at the cost of a two-step protocol.
- **Safety:**
  - The App can only write issues on one repository.
  - Players' words are quoted with mentions, HTML, images and fences made harmless (`neutralize`).
  - Counters: 5 a day per install, 200 a day in all (empty private blobs under `rate/<day>/<install>/`).
  - The labels `from-game` and `unverified` mark issues no person has checked.
  - Zips are private: the public issue names the stored path, not a link.
  - The daily cleanup keeps zips 90 days and counters 2.
- **Costs:** see the README's "Costs".

## The game's Send (built 2026-11-29)

1. **The menu** (`assets/menu/main.rml` section `report`). When a relay is set (`bug_can_send`), Send is the page's first
   button and Save the second ("Or only save it").
   - The first Send shows the consent line. The row's text says what goes public (the words and a summary) and what stays
     private (the logs, settings, snapshot and movements, for 90 days).
   - A second Send agrees and sends; Not now cancels. Agreeing writes `[Report] sendAccepted = 1`, so it is asked once.
   - Code: `plugin/MainMenuSettings` `bug_send`, `bug_send_cancel`.
2. **The settings** (`plugin/ReportRequest`):
   - `RelayUrl()`: `[Report] relay`, else `kReportRelay`. That constant is **empty until the owner's project is live**,
     then its `https://.../api/report`. `off` or a non-https URL means no Send.
   - `InstallId()`: `[Report] install`, 24 random characters made once. It is no name, no machine and no account, and is
     used only for the relay's counter.
3. **The request:** `report.request` gains `send`, `relay` and `install`.
4. **The setup** (`tools/setup/Main.cpp` `RunReport`):
   - It writes the zip as before. Then `install/report::UploadZip` builds a slimmer one under `kUploadBudget` (3.8 MB),
     leaving out, in order, the eye images, the frame timing, the session before's logs, the renderer's log, then the
     other logs. What was left out is named in the summary.
   - `MultipartBody` makes the form, and `install/http::Post` (WinHTTP, https only) sends it.
   - `ReadRelayAnswer` reads `{ok, issue, url}`. Only a `https://github.com/` URL is kept.
   - `report.result` is written only then (`Options::deferResult`, `WriteResult`), with `sent`, `issue`, `issueUrl` and
     `sendError`.
   - On success there is no issue page after the game. On failure the page opens as it does without Send.
5. **The menu's words:** "Filed as issue #N. Thank you!", or "Saved, but it couldn't be sent (...). After the game the
   issue page opens...".
6. Unit-tested in `tests/ReportTests.cpp` `TestMoment`: the upload's order of leaving out, the form, and the relay's
   answers.

**Set up so far (2026-11-29, with the owner's Vercel CLI):**
- The project `mevr-reports` on the team `daniel-nehrings-projects` (Pro): Root Directory `services/report-relay`, the
  Ignored Build Step command, Node 22.x, and Vercel's comments on pull requests off.
- The private Blob store `mevr-reports` (iad1), connected for Production and Preview, which set `BLOB_READ_WRITE_TOKEN`.
- `GITHUB_REPO`.
- The labels `from-game`, `unverified`, `LE1`, `LE2` and `LE3` on the repository (GitHub CLI).

Connecting the GitHub repository failed: Vercel needs the owner's GitHub account linked as a login connection first.

**Left:** that connection, then `vercel git connect`; the GitHub App, with its ID, installation ID and private key;
`CRON_SECRET`; a deploy; then `kReportRelay` set to the project's URL. Until then Send
is hidden, unless `[Report] relay` is set by hand. Not run end to end: no relay is deployed yet.

## Verified

`npm run check` (tsc over the JSDoc) is clean, and `npm test` passes 5 of 5 (checks, neutralizing, the issue's text, keys,
expiry), 2026-11-29. Not deployed: that needs the owner's App and project.
