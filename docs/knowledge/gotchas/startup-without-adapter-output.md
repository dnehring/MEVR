---
type: Gotcha
title: LE2 fails before the first tick when adapter zero reports no outputs
description: Two pre-tick crashes coincided with no outputs on the first graphics adapter. The same LE2 test passed startup once the monitor was on.
tags: [le2, startup, display, test-loop]
status: living
timestamp: 2026-12-12T18:49:00-07:00
generated: { by: codex, at: 2026-12-12T18:49:00-07:00 }
bitten: [2026-12-12]
---

# Symptom

Two protected LE2 launches faulted at exe+0x98C7EA reading 0x24. The game
thread was still zero. The only recorded ProcessEvent had returned, and
the mod recorded no handlers or writes. Neither save had loaded.

# Cause

Unconfirmed. Both failed launches logged no outputs on adapter 0.
The preceding successful run and a repeat of the briefing after the
owner turned on the monitor showed an attached desktop on adapter 0.
The last returned telemetry call alone does not implicate telemetry.

# Check

Compare the launch's own LE2MEVR.log lines containing `hdr display: adapter`
with the last working session and check the timestamps in crash breadcrumbs.
Check desktop availability before another capture. Keep the run's logs.

# Fix in place

Operational workaround only. With the monitor on, the same development
build passed startup. Leave system HDR, runtime and display settings alone.

# Citations

Protected LE2 sessions on 2026-12-12 at 16:40 (control), 17:20 and
18:44 (faults), 18:47 (repeat). See `src/plugin/HdrDisplayPolicy.cpp`
for adapter enumeration.
