# Update Log

## 2026-12-24
* **Create**: [A changed header compiles nothing in a tree under AppData](gotchas/stale-objects-under-appdata.md), after ME3 crashed in a build that mixed two layouts of one struct; `tools/build.ps1` checks for it before every build.

## 2026-12-16
* **Create**: [ME2 and ME3 against ME1](audits/trilogy-2026-12-16.md), read at main 95990ef5 with no game run; it replaces the verdicts of the 2026-11-18 audits.

## 2026-12-13
* Recorded [the OpenAL Soft packaging stalls in v0.5.4 and v0.5.5](gotchas/openal-download-stalls-release.md), including the gap in logging after the first mirror attempt.

## 2026-12-12
* Recorded [the startup failure with no display on adapter zero](gotchas/startup-without-adapter-output.md) and the monitor-on comparison.
* Updated [settings writes during loads](gotchas/mod-settings-appended-after-xr-ready.md) with the ME3 eye height writes and the scene runner's load refusal check.

## 2026-10-30
* **Init**: Created the bundle ([Open Knowledge Format 0.2](https://okf.md/spec/)): this log, the root index, [How to add a gotcha](how-to-write.md), the [gotchas](gotchas/index.md) directory and `tools/check-okf.py` (ctest `mevr-okf`).
* **Create**: [Motion blur smears each eye its own way](gotchas/motion-blur-in-stereo.md), after it bit for the third time (2026-10-07 judder, 2026-10-23 shimmer, 2026-10-28 shifting assets), with [BIOEngine.ini's SystemSettings precedence](gotchas/system-settings-precedence.md) and [the LE console's silences](gotchas/le-console-quirks.md) it depends on.
* **Create**: the gotchas CLAUDE.md already carried, as concepts with their sources: [UnrealScript off the game thread](gotchas/process-event-off-the-game-thread.md), [a render-thread fault hangs the game](gotchas/render-thread-fault-hangs-the-game.md), [d3d11's per-context vtable](gotchas/d3d11-per-context-vtable.md), [the dynamic ring wraps inside the recorded tail](gotchas/dynamic-ring-wraps-inside-the-recorded-tail.md), [LExSDKv2's function wrappers](gotchas/lexsdk-function-wrappers.md), [the Camera and God bones](gotchas/camera-and-god-bones.md), [SteamVR's room setup kills the game](gotchas/steamvr-room-setup-kills-the-game.md), [EA's launcher in a job object](gotchas/ea-launcher-in-a-job-object.md), [ini numbers, paths and the C locale](gotchas/ini-numbers-paths-and-locale.md), [PowerShell 5.1's native stderr](gotchas/powershell-5-native-stderr.md), [a `cd` in a Bash tool call moves the session](gotchas/bash-cd-moves-the-session.md) (which bit while this bundle was being written).

## 2026-10-31
* **Update**: [EA's launcher in a job object](gotchas/ea-launcher-in-a-job-object.md) bit a third time during the unattended QA deploy; the Explorer, WMI and ShellWindows restarts of the EA app are recorded as routes that do not work.

## 2026-11-03
* **Create**: [ProcessEvent skips every native that has an opcode of its own](gotchas/process-event-skips-opcode-natives.md), after Actor.Trace, Destroy and SetOwner all did nothing in one session; the 2026-10-24 and 2026-10-31 SetLocation reports were the same mechanism.

## 2026-11-04
* **Create**: [Windows.h defines macros that eat ordinary identifiers](gotchas/windows-h-macros.md), after `SetProp` broke the monolithic build and `far` broke core/vr/WorldUi.cpp the same day.
* **Create**: [The Bash tool collapses doubled backslashes in a heredoc](gotchas/bash-heredoc-backslashes.md), after two inline edit scripts lost their `\n`.
* **Update**: [a `cd` in a Bash tool call moves the session](gotchas/bash-cd-moves-the-session.md) bit again (a `cd` into the SDK headers).

## 2026-11-06

- gotcha: [A library's ONNX Runtime session runs on every core and spins unless told otherwise](gotchas/recognizer-on-every-core.md) (the voice recognizer stalled the game; one thread now).
* **Create**: [The OpenXR runtime limits a session's swapchains](gotchas/openxr-swapchain-limit.md), after the calibration's targets and then the omni-tool's rail went missing in the same session, with ten other quads.
* **Update**: [a `cd` in a Bash tool call moves the session](gotchas/bash-cd-moves-the-session.md) and [the Bash tool collapses doubled backslashes](gotchas/bash-heredoc-backslashes.md) bit again.

## 2026-11-13
* **Create**: [BioConversation's reply functions read its lists unchecked](gotchas/conversation-reply-natives-without-a-wheel.md), after Thespian mode read a wheel just after `mevr convo end` and the game ended twice in another session's runs; the 2026-11-06 pick between lines was the same mechanism.
* **Update**: [the Bash tool collapses doubled backslashes](gotchas/bash-heredoc-backslashes.md) bit again (an inline edit of the census tool's C++ header lines).

## 2026-11-14
* **Create**: [In ME2 a console scale set during a level load, with depth of field on, kills the rendering thread](gotchas/me2-scale-set-during-load.md), after nine hung runs of Halcyon's ME2 renderer were blamed in turn on first person, the eye size, the body hides and the HUD.
* **Create**: [On an HDR display ME2's swap chain is float in gameplay, and Halcyon's ME2 eye copies drop it](gotchas/me2-float-swap-chain.md), after two agents' ME2 eye snapshots were black or held the loading screen for an afternoon.
* **Create**: [With Windows HDR on, the Legendary Edition renders a float scRGB frame](gotchas/windows-hdr-desktop.md), after players with HDR monitors reported launch trouble with ME1 and ME2's eyes went black on this machine; LE1 now answers the game's HDR question SDR by default, as ME2 does.

## 2026-11-16
* **Create**: [A key binding's exec function reaches the script through ProcessEvent, never through a script call](gotchas/binding-execs-come-through-process-event.md), after lane GR found that ME1's faster-run sprint (2026-11-06) had never started: its skip of StormOn sat in the CallFunction hook, and A's hold calls StormOn from a timer.
* **Create**: [fpsVR starts SteamVR again after the fake headset is turned off](gotchas/fpsvr-relaunches-steamvr.md), after an ME3 preview run's restore refused the relaunched SteamVR (lane EY).
* **Create**: [EA's Steam launcher starts MassEffectLauncher suspended](gotchas/ea-steam-launcher-starts-the-launcher-suspended.md), after ME2's and ME3's runner launches failed to adopt "a game that starts twice" (lane RN; it was the suspended launcher).

## 2026-11-17
* **Create**: [The mod appends its default settings blocks on its first tick, seconds after the XR marker](gotchas/mod-settings-appended-after-xr-ready.md), after four lanes' first ME2 loads after a prep were refused as `Save or runtime artifact changed during load` (lane RN2; 21 of 39 ME2 loads since 2026-11-15).
* **Create**: [ME3's area map closes by an animation its B starts, and every B before the end starts it again](gotchas/me3-area-map-b-restarts-close.md), after lane CTL's Close from the map stayed in the Mission Computer (lane OMX); lane OM2's "the map page took about a second to answer B" the day before was the same.

## 2026-11-18
* **Create**: [How to catalog a system and audit a port against it](how-to-catalog.md), and [ME1 as numbered contracts](me1/index.md): thirteen categories, 458 contracts, after the owner found that the port to ME2 and ME3 lost where menus sit, the rifles' zoom and what gestures do.
* **Create**: [ME2 against ME1](audits/me2/index.md): thirteen audits and [a summary](audits/me2/summary.md), read at main 940a75c6 with no game run: 250 contracts on the shared rule, 1 reinvented, 124 missing (65 of them the two deferred systems), 62 on the shared rule with untranslated inputs.
* **Create**: [ME3 against ME1](audits/me3/index.md): thirteen audits and [a summary](audits/me3/summary.md), read at main 583591c6 with no game run: 244 contracts on the shared rule, 3 reinvented, 93 missing, 66 n/a; most of ME2's findings recur through the shared sequel host, and ME3 adds its own (no HUD pieces, the 3D screen gated to two modes, a gun never put away).

## 2026-11-19
* **Create**: [A replay substituted the head but not the floor sample](gotchas/replay-leaves-the-floor-sample-live.md), after the owner asked why they had to find the physical crouch, the reach that crouched Shepard, the "magnetic" cover and the eyes in the body in the headset themself: the fake headset's replays never lowered the eyes over the floor (bitten 2026-11-07, 2026-11-16, 2026-11-18). Replays drive the floor sample now (lane POS).
* **Create**: [A pointer kept across a load can be alive as another object](gotchas/kept-pointer-another-object.md), after ME2's third same-map reload crashed in the engine's purge (lane RLD): CameraShake's restore set a camera mode's bit in another object at the same address.
* **Update**: [The mod appends its default settings blocks on its first tick](gotchas/mod-settings-appended-after-xr-ready.md) bit again: `[HandContact]` appended when replayed controllers first appeared, and `[Body.Shepard]` written per load for ME2's run-time mesh (fixed).
* **Create**: [A build killed mid-compile leaks MSBuild's machine-wide compile slots](gotchas/msbuild-cross-build-semaphore.md), after six builds from the evening before hung for 14 hours with no cl.exe running and the owner suspected locks; CLAUDE.md's build line now carries `-p:EnforceProcessCountAcrossBuilds=false`.
* **Update**: [A build killed mid-compile leaks MSBuild's machine-wide compile slots](gotchas/msbuild-cross-build-semaphore.md): the owner said yes to turning the property off, and `CMakeLists.txt` no longer sets it.

## 2026-11-20
* **Create**: [The console answers on a loading screen, so a load that never ends looks like a working game to a script](gotchas/console-answers-during-a-stuck-load.md), after the owner saw ME3 stuck on its loading picture ("game's not loading, this was a problem yesterday") while lane FPC-ME3 kept polling: the host now writes a world-drawn clock into testloop.status and `tools/game-watch.ps1` turns it into a verdict.

## 2026-11-21
* **Create**: [The mod's bone goals are drawn through the next frame's mesh](gotchas/goals-drawn-in-the-next-frames-mesh.md), after the owner's report of the hands stuttering while walking (lane HAND1, research/84): the same tick's lag lane STEP2 had found in the planted feet the night before, this time in the pawn's turn under a view that doesn't turn with it.

## 2026-11-22
* **Create**: [Work streams](workstreams/index.md), at the owner's stop for the day: [the status report](workstreams/status-2026-11-22.md), [how lanes are run](workstreams/how-we-run-lanes.md) and a page per active stream (conversations, cutscenes, no authored Shepard, scene actions, traversal, hands, release).

## 2026-11-23
* **Create**: [MEVR_WITH_HALCYON is ME1's host only](gotchas/halcyon-host-macros-per-game.md), after the streamer view's occlusion-wait skip compiled out of the sequels' hosts and two runs measured nothing.
* **Create**: [A button the mod claims on its press reaches the game for one frame](gotchas/pad-claim-a-tick-late.md), after ME2's biotic gestures were all refused for a cooldown the leaked LB had started (research/88 section 11).

## 2026-11-26
* **Create**: [The first session's Ghidra MCP server held the project for days](gotchas/ghidra-project-held-by-an-idle-session.md), after the owner called it a consistent problem: an idle session's server had held LE1's project since 11/23 and six later ones had failed at their starts; `tools/ghidra/mcp_server.py` shares it.
* **Create**: [A level script waits for a game state the VR mod refuses](gotchas/script-waits-for-refused-game-state.md), after ME2's Lazarus cover tutorial held the owner (no cover snapping in VR).

## 2026-11-27
* **Create**: [ME2 and ME3 to a beta](workstreams/sequels-beta.md), lane BETA1's audit of T01-T61 (the blockers, gaps, verification debt, owner decisions, headset checks, post-beta list and lane order) with what lane BETA2 closed of it.

## 2026-11-28
* **Create**: [The game's AI ends a circle walk short of its place](gotchas/ai-walk-short-stop-taken-for-arrival.md), after lane AUD2 read Miranda's doorway finding as run-to-run variance: the third time a short AI stop was taken for an arrival (lanes FPC6, FPC9, AUD2); lane CIRC1 judges where a walk ends.

## 2026-11-30
* **Create**: [A held world view took its height from the hold, not the floor lock](gotchas/held-view-height-not-the-floor-locks.md), after the owner's third report of the council scenes' height (2026-11-13 floating, 2026-11-17 a few cm high, 2026-11-30 "my height would just jump up"): lane HEIGHT1 gives held views the floor lock's height every frame (research/69 item 50).
* **Create**: [What the engine works out on the CPU's symmetric window lands off each eye's own frustum](gotchas/cpu-window-off-the-eyes-frustum.md), after ME2's eye-different "shadow" through doorways was chased as occlusion culling for two days: the lights' scissor rects (research/102 section 5d).
* **Update**: [d3d11 swaps per-context vtable entries](gotchas/d3d11-per-context-vtable.md) bit again: a vtable patch of RSSetScissorRects hears no call on ME2.

## 2026-12-01
* **Create**: [First-person dialogue](first-person-dialogue/index.md), a start page for any process that touches first-person conversations (the owner asked for it on handing their tuning to one session): who owns it, [the owner's rules](first-person-dialogue/owner-rules.md), [the architecture](first-person-dialogue/architecture.md), [the settings with the code's defaults](first-person-dialogue/settings.md), [how to check a change](first-person-dialogue/testing.md), [the open issues](first-person-dialogue/open-issues.md) and [a lane brief](first-person-dialogue/lane-brief.md).

## 2026-12-02
* **Create**: [The host reuses one effect frame, and a field its per-frame reset forgets keeps the first frames' values](gotchas/vfx-frame-field-not-cleared.md), after the biotic arm's badges hung where the arm had been for four rounds of the owner's feedback.
* **Create**: [A scripted controller's guessed angle bends the drawn wrist](gotchas/test-pose-wrist-bent.md), after the owner's second report of a bent wrist the same day; `tools/arm-pose-solve.py` solves the test poses.

## 2026-12-03
* **Create**: [A line says clear where a person can't pass, and the game's AI refuses a walk it has no path for](gotchas/line-clear-is-not-person-clear.md), after Ashley stayed at the door in the owner's play and in three runs (research/110).
* **Create**: [Quitting ME1 with a conversation up can fault in the game's own DisableMode](gotchas/teardown-disablemode-null-read.md), after it ended two walk-in runs' quits (research/110 section 10; research/36 had it 6 times since 2026-11-12).

## 2026-12-06
* **Create**: [The owner's decisions](owner-decisions/index.md) and [How work is done on this project](working-rules/index.md), distilled from the coding agent's private memory (about 60 notes kept since 2026-10-07) so the rules and their reasons can be shared: each decision or working rule with its dates, the reason, how to apply it and links to where it is built; rules already written elsewhere get a line and a link.

## 2026-12-08
* **Create**: [The d3d11 context hooks hear every device in the process, Virtual Desktop's compositor among them](gotchas/d3d11-hooks-hear-every-device.md), after the owner's third broken ME2 session on Virtual Desktop that day (eyes differing, a frozen picture, a heap-corruption crash; research/78).

## 2026-12-09
* **Create**: [A shell's PATH past 8191 characters makes cmd.exe find nothing](gotchas/cmd-path-past-8191.md), after two builds failed in a second with exit 9009 ("'cmake' is not recognized") while PowerShell found cmake; tools/build.ps1 now trims a PATH past 8000 to the folders that exist.

## 2026-12-11
* **Update**: [The owner's decisions](owner-decisions/index.md): Hybrid stereo, not One-Draw, on ME2 and ME3 (2026-12-10); the skycab ships our own interior only, with no bundled .NET and no package build on the player's PC (2026-12-10); the skycab grips are a Tripo model of the owner's (2026-12-08). These were only in one agent's private memory; the repository is now where every agent (Claude, Codex, others: AGENTS.md) reads the owner's decisions.
* **Update**: [The owner's decisions](owner-decisions/index.md) records Miranda's likeness study scope, the Mako and Hammerhead cockpit requirements, the vehicles' seated controls and the opt-in DLSS delivery rule from the earlier sessions.
* **Update**: [Working rules](working-rules/index.md) records the tracked-headset stereo acceptance gate and how to verify a scripted walking route.
* **Create**: [Hybrid warp rejection can collapse stereo](gotchas/hybrid-warp-rejection-collapses-stereo.md) and [closed cockpit meshes can still intersect](gotchas/cockpit-mesh-intersections.md), from the 2026-12-05 ME2 headset failure and the Mako cockpit review that ended 2026-11-02.
* **Create**: [The fake headset's runtime pin reached the host only as a change against its taken copy](gotchas/openxr-runtime-pin-taken-copy.md): two ME1 fake-headset runs came up flat on Virtual Desktop's runtime; `tools/fake-headset.ps1` now pins the shared settings.ini too.
