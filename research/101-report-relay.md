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

## Next steps (not built)

1. **The game's Send.**
   - `[Report] relay = https://<project>.vercel.app/api/report` in the shipped defaults, empty for "off".
   - An install ID: random, made once, stored in the settings file. It is not personal and is used only for the counter.
   - MEVR Setup's `--from-game` posts the slim zip (WinHTTP, `install/Http`), writes `report.result` with the issue
     number, and the menu says "Filed as #N".
   - If the post fails, the issue page opens after the game, as now.
2. **Consent:** one line on the page before the first Send ("This sends the report to the MEVR developers: logs, settings,
   a snapshot and your words. Personal details are removed first."), remembered once accepted; a toggle to turn Send off.
3. **The owner's setup:** the README's steps 1 and 2 (the GitHub App, the Vercel project and its variables, the Blob
   store).

## Verified

`npm run check` (tsc over the JSDoc) is clean, and `npm test` passes 5 of 5 (checks, neutralizing, the issue's text, keys,
expiry), 2026-11-29. Not deployed: that needs the owner's App and project.
