---
type: Gotcha
title: A new field of the bone writer's request does nothing until TakeRequest copies it
description: engine/BonePose's writer works on a thread-local copy of the published Request that TakeRequest fills field by field (to keep its buffers), so a field added to Request and set by the mod keeps its default in the writer; the sight assist's gunShift did nothing for nine days, the base pose never learned.
tags: [vrik, bone-pose, arm-ik, engine]
status: stable
timestamp: 2026-11-21T08:00:00Z
generated: { by: claude-code/opus-5.5, at: 2026-11-21T08:00:00Z }
bitten: [2026-10-31, 2026-11-21]
---

# Symptom

A feature the mod publishes through `engine::bone_pose::Request` is filled every tick (its log line and snapshot say so), but
the writer acts as if it were off:

- 2026-10-22 to 2026-10-31: the sight alignment assist and the calibrated stance's move of the gun never reached the pose
  (`Request::gunShift`; research/43, found while building the fingers).
- 2026-11-21 (lane NAS2, research/76 Phase 2): `body base: learning the standing frame` forever, never `learned` nor `didn't
  hold still` (no capture ever came back: `Request::basePose.capture` stayed false in the writer), and `written 0`.

# Cause

`TakeRequest` (src/engine/BonePose.cpp) copies the published request into the writer's `thread_local Request` member by member
(`assign()` keeps the vectors' buffers between calls, so the hook allocates nothing). A member it doesn't name keeps the
thread-local's default.

# Fastest check

`grep -n "copy\.<field>" src/engine/BonePose.cpp`: no line, no copy.

# Fix in place

Copy the new field in `TakeRequest` (the comment at `copy.gunKick` says so). The base pose's fields are copied there since
2026-11-21.
