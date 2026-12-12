<!-- SPDX-License-Identifier: MIT -->
# Antigravity Harness Notes for MEVR

This file only maps Antigravity's tools and Windows PowerShell 5.1 environment onto MEVR's repository rules and `.claude/skills/`. **Single source of truth:** [AGENTS.md](../../AGENTS.md), [CLAUDE.md](../../CLAUDE.md), and the Open Knowledge Format corpus under [docs/knowledge/](../../docs/knowledge/index.md) (`owner-decisions/`, `working-rules/`, `gotchas/`, `first-person-dialogue/`, `workstreams/paused-work.md`, `me1/`, `audits/`). Never store product decisions or working rules only here.

## Session Start & Multi-Agent Coordination

- Antigravity does not run Claude Code's `SessionStart`/`SubagentStart`/`PreToolUse`/`PostToolUseFailure` hooks and cannot `SendMessage` Claude sessions.
- Run at session start (`BypassSandbox: true`):
  `powershell -NoProfile -File tools\agent-start.ps1; powershell -NoProfile -File tools\mevr-status.ps1`
- Coordinate shared resources strictly through files:
  - Game runs/requests/save restores: `tools\le2-halcyon-run\run-lock.ps1 -Take/-Release/-Status` (30 min cap, `-Extend` +15 min, 60 min max; stop immediately if refused).
  - Game folder deploys: `tools\deploy-claim.ps1 -Status`.
  - First-person dialogue tuning (`ConversationWorld`, `SequelConversationWorld`, core) is owned by one Claude session ([start-here.md](../../docs/knowledge/first-person-dialogue/start-here.md)) — ask the owner before editing.
- Paste critical constraints (no polling, lock/deploy rules, PowerShell 5.1, explicit-path staging) into `invoke_subagent` prompts.
- On familiar command failures, check `python tools/hooks/guard.py hint`.

## PowerShell 5.1, Sandbox & Async Rules

- **Sandbox (`BypassSandbox: true`):** Required for CMake/MSBuild/dotnet (`tools\build.ps1`), Python touching paths outside the repo, Steam/EA/SteamVR, `$env:LOCALAPPDATA`, Documents saves, game install folders, Ghidra, Blender 5.2, `nvidia-smi`, Windows Event Log, and `git add`/`git commit`/`git fetch`. Keep pure workspace searches/reads/edits sandboxed, and keep `toolSummary` identical when retrying outside the sandbox.
- **PowerShell 5.1 syntax:**
  - Translate `%LOCALAPPDATA%` in skill snippets to `$env:LOCALAPPDATA` (and absolute paths for `read_file`).
  - No `&&`/`||` — use `;` and check `$LASTEXITCODE` / `$?`. Avoid `2>&1` on native stderr under `$ErrorActionPreference = 'Stop'`.
  - Quote paths containing spaces and parentheses (e.g. `Legendary Explorer (Nightly)`).
  - Never pass guessed switches like `-Help` to `.ps1` scripts lacking `[CmdletBinding()]` — read the header first.
- **Fresh shell per `run_command`:** Variables like `$h` do not persist across tool calls. Put multi-step game stretches (`try { prep; launch; load; checks } finally { finish }` or `run-lock -Take ... finally { run-lock -Release }`) into a single scratch `.ps1` script.
- **Async waiting (no `Monitor` / `run_in_background`):** Run long builds, tests, game sessions, and `run-lock.ps1 -Take -Wait` with `WaitMsBeforeAsync: 500` and an appropriate `NotificationTimeoutSeconds`, then end the turn to wait reactively. Never poll with `Start-Sleep` or `schedule`. Replace `Monitor` watchers (`game-watch.ps1 -Watch`) with bounded waiters (`game-watch.ps1 -UntilWorld -TimeoutS 120`).

## Skill & Tool Adaptations (`.claude/skills/` via `.agents/skills.json`)

- **Builds & tests:** Always build through `tools\build.ps1` (auto-trims >8191-char PATH, pins to E-cores if a game is running). Note `build-trilogy` has `MEVR_BUILD_TESTS=OFF`; run `ctest` in `build-mono`. Regenerate parity ledger via `python tools/parity-ledger.py --write` whenever bridge seams/gates change.
- **Snapshots & visual review:** Inspect VR snapshots, `quad0.png`, `contact-sheet.png`, stance plots, `diff.png`, and Blender `previews/*.png` directly with `read_file`.
- **LE1 fake headset (`fake-headset-run`):** `fake-headset-session.ps1` does not take `run-lock.ps1` itself — wrap it with `run-lock.ps1 -Take` / `-Release`. If `launch-game.ps1` reports `the game has no main window yet` while ME1 is alive on the title screen (`game mode 7`), advance Splash -> MainMenu -> Resume with `tools\console.ps1 "mevr guikey 12"`.
- **ME2/ME3 (`sequel-run`, `qa-combinations`):** Always close stretches with `finish.ps1` in `finally` (never bare `restore.ps1` while the game runs). Pass `-Game LE3 -RendererPreview` on every ME3 command. Use `-BuildDir build-trilogy` for ME1 `qa-combos`.
- **Native code & crash triage (`native-code`, `crash-triage`):** No `mcp__ghidra__*` — serialize `tools\ghidra\decompile.ps1` calls (single-process project lock) and use `tools\xref.py`. Never commit dumps or decompiled game code.
- **Cockpit assets (`tripo-game-ready`):** No Blender/Higgsfield MCP — use headless Blender 5.2 (`-b --factory-startup`) + `.NET 10` `cockpit-package.dll` and inspect rendered previews with `read_file`.
- **Perf (`perf-measurement`):** Use `-FakeDriver mevrfake -HeadsetProfile psvr2` (never trust null-driver ~31 fps / P3 GPU clock), keep Antigravity idle (no parallel build subagents), and verify `compilers == 0`.
- **Git hygiene:** Stage by explicit path (`git add -- <paths>`, never `-A`/`.`) and by hunk in shared files; pin explicit hashes (never `HEAD~1`); never push `origin` (owner pushes).
