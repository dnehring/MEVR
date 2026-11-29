<!-- SPDX-License-Identifier: MIT -->
# MEVR report relay

A small Vercel service that turns a bug report from MEVR's in-game menu into a GitHub issue, with no sign-in for the player.
It keeps the report's zip (logs, settings, snapshot, the recent movements) in private Blob storage for 90 days. Design and
reasons: [research/101](../../research/101-report-relay.md); the in-game side: [research/100](../../research/100-in-game-bug-reports.md).

- `POST /api/report` (`api/report.js`): `multipart/form-data` with `report` (the zip, at most 4 MB) and the fields
  `install`, `game` (LE1, LE2, LE3), `version`, `title`, `description`, `summary`.
  - It checks the fields (`lib/issue.js`) and counts the reports: 5 a day per install and 200 a day in all, set by
    environment variables.
  - It stores the zip privately as `reports/<yyyy-mm>/<date>-<id>.zip` and files the issue as the GitHub App, labelled
    `from-game`, `unverified` and the game.
  - It answers `{ok, issue, url}`.
  - The player's words are quoted with mentions, HTML and images made harmless.
- `GET /api/cleanup` (`api/cleanup.js`): Vercel Cron, daily at 04:17 UTC (`vercel.json`). It deletes zips older than 90
  days and the counters older than 2.
- No dependencies beyond `@vercel/blob` and `octokit`; plain JavaScript with type-checked JSDoc.

```powershell
npm install
npm run check   # tsc over the JSDoc types
npm test        # node --test: the checks, the issue's text, the keys and the expiry
```

## Setting it up (the owner, once)

### 1. A GitHub App that can only write issues

1. GitHub, then Settings > Developer settings > GitHub Apps > **New GitHub App**.
2. Fill in the form:
   - Name: `MEVR Reports` (any free name). Homepage: the repository's URL.
   - Webhook: untick **Active** (the relay needs none).
   - Repository permissions: **Issues: Read and write**. Leave everything else at No access, including Metadata, which
     stays read-only.
   - Where can this app be installed: **Only on this account**.
3. Create it. Note the **App ID** on its page.
4. **Generate a private key**: a `.pem` file downloads. Keep it out of the repository.
5. **Install App**: choose your account, then **Only select repositories** > `MEVR`. The installation's URL ends in its
   **installation ID** (`.../settings/installations/<number>`).
6. In the MEVR repository, create the labels `from-game` and `unverified`. GitHub makes a missing label itself, but
   with a grey colour.

### 2. The Vercel project

1. Vercel > **Add New** > **Project** > import the GitHub repository `dnehring/MEVR`.
2. **Root Directory**: `services/report-relay`. Framework preset: **Other**. Leave the build and output settings empty.
3. Before the first deploy, set the **Environment Variables** (Production):

| Name | Value |
|---|---|
| `GITHUB_APP_ID` | the App ID |
| `GITHUB_APP_PRIVATE_KEY` | the whole `.pem` file's text (newlines as they are, or as `\n`) |
| `GITHUB_INSTALLATION_ID` | optional: without it the relay asks GitHub for the App's installation on `GITHUB_REPO` |
| `GITHUB_REPO` | `dnehring/MEVR` |
| `CRON_SECRET` | a long random string (Vercel sends it to the cleanup) |
| `MAX_PER_INSTALL_PER_DAY` | optional, default 5 |
| `MAX_PER_DAY` | optional, default 200 |

4. Deploy.
5. Then **Storage** > **Create** > **Blob** and connect the store to this project. That sets `BLOB_READ_WRITE_TOKEN`.
   Redeploy once so the function sees it.
6. **Settings > Git > Ignored Build Step**, so a push that doesn't touch the relay builds nothing:
   `git diff --quiet HEAD^ HEAD -- .`
7. Optional, on Pro: **Firewall** > a rate-limit rule on `/api/report`, for example 20 requests per minute per IP. This
   stops floods before the function runs.

### 3. Check it

```powershell
"test" | Out-File -Encoding ascii summary.txt
curl.exe -s -X POST https://<your-project>.vercel.app/api/report -F "install=test-install-01" -F "game=LE1" -F "version=dev" -F "title=Relay test" -F "description=a test from the setup" -F "summary=<summary.txt" -F "report=@some-report.zip;type=application/zip"
```

The answer is `{"ok":true,"issue":N,"url":...}`, and the issue appears with the three labels. Close it, and delete its
zip under Storage if you like.

### 4. Point the game at it

To try it, set it on one machine in `%LOCALAPPDATA%\MEVR\settings.ini`:

```ini
[Report]
relay = https://<your-project>.vercel.app/api/report
```

The menu's Report a bug page then shows Send. For players, `kReportRelay` in `src/plugin/ReportRequest.cpp` becomes that
URL in the next release. `relay = off` turns Send off on a machine.

## Costs (Vercel Pro, 2026-11-29)

- About 5 GB of Blob storage a month is included (Vercel's pages disagree on the amount), shared with the team's other
  projects; then $0.023 per GB a month.
- Reports are kept 90 days and are at most 4 MB each. 1,000 a month is about 12 GB held, under $0.25 a month over the
  allowance.
- Each report also costs a few Blob operations: the counters' `list` and two `put`s.
