<!-- SPDX-License-Identifier: MIT -->
# 105. Controller haptics: build on rhythm, not pitch (research, 2026-11-29)

What a PC VR mod can drive on each runtime and controller beyond OpenXR's core vibration, and what that means for the biotic
gestures' haptics (`core/vr/BioticHaptics`, research/88 section 13). A sourced survey; nothing in it is implemented yet. The
last section is the probe of Virtual Desktop's LibOVR, built and waiting for the headset.

On the owner's setup, a Quest 3 over Virtual Desktop's VDXR runtime, the mod has no path beyond the core call. VDXR implements only `XrHapticVibration` on `/output/haptic`. It raises every duration to at least 20 ms and only ends a vibration inside `xrSyncActions`, so every pulse end is rounded to a frame. It passes the frequency, in Hz, into a LibOVR call whose public contract accepts only 0, 0.5 and 1.0. Pitch there is unmeasured and probably flat, so amplitude and timing carry every cue. The only PC path to sample-accurate, frequency-rich haptics on Touch Plus's voice-coil motor is Meta's own runtime over Link or Air Link. Its v205 build lists `XR_FB_haptic_pcm` and `XR_FB_haptic_amplitude_envelope`, and the same runtime ignores the core frequency field. SteamVR lists no haptic-format extension, but it hands the frequency to the driver. The Index's actuator responds: in 2022 reports about 170 Hz felt right and 0 Hz produced nothing. So an explicit frequency is a real dimension there, though it behaves more like loudness and roughness than pitch. PS VR2 on PC gets "basic vibration" only, WMR is gone from Windows 11 24H2, and the new `XR_EXT_haptic_parametric` is on no PC headset runtime yet. Of the SDKs, only Meta's open-sourced MIT haptics renderer fits a GPL-3.0 mod. The Meta native DLL, Interhaptics and bHaptics do not. For the just-built biotic patterns, the gaps of 20-25 ms between beats and the 16-22 Hz "tremble" will not survive per-frame paths. The 6-9 Hz tugs, the 45-120 ms beats and the amplitude contours will. Gaps should open to at least 55 ms, the trembles move to 10-12 Hz with deep on-off gating, SteamVR always gets an explicit frequency, and pitch stays a bonus layer that only the Link PCM path renders faithfully.

## Only Meta's Link runtime opens a waveform path on PC

The registry has exactly three haptic formats beyond the core `XrHapticVibration`:

- **`XR_FB_haptic_amplitude_envelope`** (#174): a duration plus up to 4000 amplitudes.
- **`XR_FB_haptic_pcm`** (#210): a float waveform.
- **`XR_EXT_haptic_parametric`** (#776): Meta and ByteDance's cross-vendor format, revision 1 of 2025-05-22.

There is no KHR haptics extension, and none from HTC, Pico, Microsoft or Valve ([openxr.h](https://github.com/KhronosGroup/OpenXR-SDK/blob/main/include/openxr/openxr.h); [xr.xml](https://github.com/KhronosGroup/OpenXR-SDK-Source/blob/main/specification/registry/xr.xml); [ext_haptic_parametric.adoc](https://github.com/KhronosGroup/OpenXR-Docs/blob/main/specification/sources/chapters/extensions/ext/ext_haptic_parametric.adoc)). Every controller profile has a single `/output/haptic`, Quest 3's `meta/touch_plus_controller` included. Only Touch Pro adds `haptic_trigger` and `haptic_thumb` outputs, which drive fixed-frequency LRAs. A Quest 3 therefore offers one actuator per hand, and every distinct feel has to come from that actuator's waveform ([xr.xml](https://github.com/KhronosGroup/OpenXR-SDK-Source/blob/main/specification/registry/xr.xml); [Meta: Haptic Feedback](https://developers.meta.com/horizon/documentation/native/android/mobile-openxr-haptic/)).

**PCM** (`XrHapticPcmVibrationFB`):

- **Samples.** Floats in [-1, 1] at an app-chosen `sampleRate`, which the runtime resamples to the device rate.
- **Queue.** The runtime keeps an internal queue of **`XR_MAX_HAPTIC_PCM_BUFFER_SIZE_FB = 4000` samples**.
- **Streaming.** With `append = XR_TRUE`, a call queues behind the playing PCM effect. With `append = XR_FALSE`, it clears the queue and starts fresh. The out-parameter `samplesConsumed` says how much of the buffer the runtime took before returning.
- **Device rate.** `xrGetDeviceSampleRateFB` reports it per action and subaction path; **0 means "no PCM on this device"** ([fb_haptic_pcm.adoc](https://github.com/KhronosGroup/OpenXR-Docs/blob/main/specification/sources/chapters/extensions/fb/fb_haptic_pcm.adoc)).
- **On Touch Plus.** Meta states the waveform "drives the motor directly" on Touch Pro, Touch Plus and later. Its example rate is 2000 Hz, but no public source gives Touch Plus's actual device rate ([Meta: Haptic Feedback](https://developers.meta.com/horizon/documentation/native/android/mobile-openxr-haptic/)).

**The amplitude envelope** is a nanosecond duration plus up to 4000 amplitudes in 0..1, stretched over that duration. It has no frequency control, no append, and no published interpolation rule ([fb_haptic_amplitude_envelope.adoc](https://github.com/KhronosGroup/OpenXR-Docs/blob/main/specification/sources/chapters/extensions/fb/fb_haptic_amplitude_envelope.adoc)).

**Parametric** describes an effect as three series: linearly interpolated amplitude points, normalised frequency points (with an optional 1-1000 Hz range), and "clicky" transients.

- **Degradation.** The runtime must degrade gracefully: LRAs ignore the frequency points, and a transient louder than the amplitude curve must stay perceivable.
- **Streaming.** Effects stream in frames. A late frame holds the last values for 50 ms and then goes silent.
- **Limits.** Each series holds at most 500 entries per call ([ext_haptic_parametric.adoc](https://github.com/KhronosGroup/OpenXR-Docs/blob/main/specification/sources/chapters/extensions/ext/ext_haptic_parametric.adoc)).

The runtimes split sharply. The Khronos inventory and VDXR's open source show the following:

| Runtime (version) | `XR_FB_haptic_pcm` | `XR_FB_haptic_amplitude_envelope` | `XR_EXT_haptic_parametric` | Core `frequency` field | Other haptic features |
|---|---|---|---|---|---|
| Meta PC, Link / Air Link (1.205.0) | Listed | Listed | Not listed | Ignored (documented for Quest's runtime; Meta's PC docs say simple haptics are "amplitude only") | Touch Pro and Touch Plus profile extensions |
| VDXR, Virtual Desktop (open-source HEAD, 2026-10) | No | No | No | Passed into `ovr_SetControllerVibration`; 0 becomes 160 | Only paths ending `/output/haptic`; 20 ms floor; re-sent each `xrSyncActions` |
| SteamVR Windows (2.19.0) | No | No | No | Passed to the driver in Hz | `XR_VALVE_analog_threshold` and `XR_EXT_dpad_binding` with `onHaptic`/`offHaptic` |
| WMR (112.2211.2002) | No | No | No | Undocumented | Removed in Windows 11 24H2 |
| Meta XR Simulator (205.0.0) | No | No | Listed | n/a | Not a headset runtime |
| Pico standalone ("project Swan") | No | No | Listed | n/a | Standalone only; the Pico Connect PC runtime is experimental and undocumented |

Sources: [meta_pc.json](https://github.com/KhronosGroup/OpenXR-Inventory/blob/main/runtimes/meta_pc.json), [valve_steamvr_windows.json](https://github.com/KhronosGroup/OpenXR-Inventory/blob/main/runtimes/valve_steamvr_windows.json), [microsoft_pc.json](https://github.com/KhronosGroup/OpenXR-Inventory/blob/main/runtimes/microsoft_pc.json), [meta_xr_simulator_windows.json](https://github.com/KhronosGroup/OpenXR-Inventory/blob/main/runtimes/meta_xr_simulator_windows.json), [OpenXR-Inventory runtimes](https://github.com/KhronosGroup/OpenXR-Inventory/tree/main/runtimes), [VDXR action.cpp](https://github.com/mbucchia/VirtualDesktop-OpenXR/blob/main/virtualdesktop-openxr/action.cpp), [VDXR instance.cpp](https://github.com/mbucchia/VirtualDesktop-OpenXR/blob/main/virtualdesktop-openxr/instance.cpp), [Meta Unreal Haptics SDK](https://developers.meta.com/vr/documentation/unreal/unreal-haptics-sdk-get-started/).

Meta says it plainly: on PC, "high-fidelity haptics are supported with Meta's OpenXR runtime using Meta Horizon Link"; other runtimes such as SteamVR get "lower fidelity haptics with a fixed vibration frequency" ([Meta Unreal Haptics SDK](https://developers.meta.com/vr/documentation/unreal/unreal-haptics-sdk-get-started/)). One oddity: Quest 3's standalone v205 listing omits parametric, although Meta's documentation describes it and calls it the recommended route. Either the listing misses the provisional `XR_EXTX1_haptic_parametric` name or the documentation runs ahead of the runtime; nothing settles which. Parametric is therefore the right authoring model and a future runtime path, but on PC today it exists only in Meta's simulator.

The core rules frame everything else:

- **Frequency.** `XR_FREQUENCY_UNSPECIFIED` (0) leaves the frequency to the runtime, and duration and frequency "may be clamped".
- **Replacement.** A new event on an action cancels the previous one, so a hum and a hit must be mixed by the app.
- **Focus.** Output is discarded while the session is not focused ([input.adoc](https://github.com/KhronosGroup/OpenXR-Docs/blob/main/specification/sources/chapters/input.adoc)).

## Virtual Desktop reduces every cue to frame-rounded amplitude

VDXR's haptics live in about a page of `action.cpp`, and that page fixes the mod's ceiling on the owner's machine ([VDXR action.cpp](https://github.com/mbucchia/VirtualDesktop-OpenXR/blob/main/virtualdesktop-openxr/action.cpp)):

- **What it accepts.** Only `XR_TYPE_HAPTIC_VIBRATION`, and only on hand paths ending `/output/haptic`.
- **Duration floor.** It sets **duration = max(20 ms, requested)**, citing "General recommendation is 20ms for short pulses", so `XR_MIN_HAPTIC_DURATION` also becomes 20 ms.
- **Frequency.** It maps an unspecified frequency to **160 Hz**, citing "Haptic Reactor's ideal resonance". Amplitude 0 means stop.
- **Start.** It calls `ovr_SetControllerVibration(frequency, amplitude)` at once.
- **Expiry.** Inside every `xrSyncActions` it re-asserts each active vibration, and **only there** checks whether the duration has elapsed and sends the final stop.

The start is immediate, but the end is rounded up to the next synced frame. At 90 Hz a 20 ms pulse lasts 20-31 ms of commanded time, and a gap between two pulses shrinks or grows by up to a frame. The beats the mod schedules are already placed on frame ticks: the host plays at most one pulse per hand per frame, stepped after the action sync in `plugin/XrHost.cpp`. A planned 20 ms gap therefore lands at **11-22 ms of commanded silence**, before the actuator's own stopping time is counted.

The frequency is the bigger unknown. LibOVR's documented contract for `ovr_SetControllerVibration` says frequency "Supported values are: 0.0 (disabled), 0.5 and 1.0. Non valid values will be clamped" ([LibOVR OVR_CAPI.h at VDXR's pinned commit](https://github.com/mbucchia/LibOVR/blob/3621783c2540db1ad0f68f85d9d30fafa3f7e8b7/Include/OVR_CAPI.h)). VDXR hands it raw hertz (160, or whatever the mod asks for), and Virtual Desktop's own LibOVR implementation and headset app are closed.

The two readings lead to opposite designs, and nothing published settles which holds:

- **The contract holds.** Every value from 60 to 340 Hz clamps to the same 1.0 setting. On the Rift that setting meant 320 Hz ([Meta PC Touch haptics, legacy](https://developers.meta.com/horizon/documentation/native/pc/dg-input-touch-haptic/)).
- **VD reads hertz.** The 160 Hz default suggests it might, and then the hints arrive intact.

The cheapest experiment in this whole report answers it: one 80 ms pulse sent at 60 Hz, at 320 Hz, at 0.5 and at 1.0, compared blind by the owner or with a phone accelerometer taped to the controller.

Until that runs, treat frequency on VDXR as a no-op and design for amplitude and rhythm. That is also what Meta's runtime does with plain vibrations on every controller, so one design serves both Quest paths.

No source gives haptic latency over Virtual Desktop. The figures that exist are motion-to-photon: 35-50 ms in third-party guides ([ovrdoz guide](https://ovrdoz.com/en/virtual-desktop/)). The legacy Rift needed 33 ms to respond to a haptics change ([Meta PC Touch haptics](https://developers.meta.com/horizon/documentation/native/pc/dg-input-touch-haptic/)). Cues should therefore never depend on landing within a few tens of milliseconds of a visual event.

There are two ways past the ceiling, and neither is in the mod's hands:

- **Switch to Meta's runtime.** The owner, and any Quest player, can run the game on Link or Air Link to get PCM.
- **Ask Virtual Desktop.** VDXR is MIT-licensed open source maintained with Virtual Desktop's own developers ([VDXR README](https://github.com/mbucchia/VirtualDesktop-OpenXR)). LibOVR's header also describes a buffered `ovr_SubmitControllerVibration` with a per-device `SampleRateHz` ([OVR_CAPI.h](https://github.com/mbucchia/LibOVR/blob/3621783c2540db1ad0f68f85d9d30fafa3f7e8b7/Include/OVR_CAPI.h)). An `XR_FB_haptic_pcm` in VDXR is therefore not far-fetched, but whether VD's streamer implements or transports that buffered path is unknown.

A Quest 3 over Steam Link lands in SteamVR's row. How Steam Link's driver treats frequency is not documented anywhere the research reached.

## SteamVR forwards hertz, and the Index answers near 170 Hz

SteamVR's OpenXR layer sits on OpenVR's driver interface, where each haptic event carries exactly `fDurationSeconds`, `fFrequency` and `fAmplitude` ([openvr.h](https://raw.githubusercontent.com/ValveSoftware/openvr/master/headers/openvr.h)). Valve tells drivers to:

- trigger nothing when frequency or amplitude is ≤ 0;
- clamp duration to 0-10 s, where 0 is a single pulse;
- clamp frequency to **15.26-3333 Hz**.

Valve also describes an optional pulse conversion: period = 1/frequency, pulse width set by amplitude, pulse count = duration × frequency. In Valve's words, "the lower the frequency, the more the device should 'rumble'" ([OpenVR Driver API documentation](https://github.com/ValveSoftware/openvr/blob/master/docs/Driver_API_Documentation.md)). Nothing richer than that triple crosses SteamVR's public interface, so PCM and envelopes cannot exist there without a new extension. Calling OpenVR alongside the OpenXR session would gain nothing.

The **Valve Index controller has one "HD LRA"** ([Valve Index controllers](https://www.valvesoftware.com/ko/index/controllers)), and developers report it honours frequency: "170hz feels like a proper vibration on these controllers", while zero frequency produced nothing ([Unreal Engine forum, 2022](https://forums.unrealengine.com/t/valve-index-and-haptic-feedback-with-openxr/509213)). The same thread has a 2023 Beat Saber-derived claim that "anything above 80hz would cause haptics to cut out", and reports of haptics working only once per session until SteamVR restarted ([forum p.3](https://forums.unrealengine.com/t/valve-index-and-haptic-feedback-with-openxr/509213?page=3)). The evidence is old, anecdotal and partly contradictory. Two things are firm anyway: an explicit frequency near the actuator's resonance is safe, and **frequency 0 must never reach SteamVR**. The mod's host still maps a requested 0 to `XR_FREQUENCY_UNSPECIFIED` in `core/xr/Input.cpp`.

SteamVR's Unity plugin documents the useful range as 0-320 Hz, "the lower end being more useful" ([SteamVR Unity plugin](https://valvesoftware.github.io/steamvr_unity_plugin/api/Valve.VR.ISteamVR_Action_Vibration.html), search snippet). The mod's 320-340 Hz hints sit at or past that edge. An LRA's output also drops steeply a few hertz off resonance (next section). On the Index, then, a 60-340 Hz sweep reads mostly as **loudness falling away from about 170 Hz plus coarser rumble at the low end**, not as distinct pitches.

The other SteamVR controllers carry less:

- **Vive wands** have one actuator that users report as an LRA. The legacy pulse API capped each call near 4 ms, and frequencies up to 320 Hz were reported felt ([Steam community](https://steamcommunity.com/app/358720/discussions/0/405693392914144440/)).
- **PS VR2 Sense on PC.** Sony states that Sense "haptic feedback" and adaptive triggers are unsupported there and that only "basic controller vibration" remains ([PlayStation support](https://www.playstation.com/en-au/support/hardware/ps-vr2-console-pc-difference)). The community PSVR2Toolkit advertises "improved controller haptics through PCM haptics", but through its own API, labelled MIT yet "intended for NON-COMMERCIAL use only", and some of its features need a headset jailbreak ([PSVR2Toolkit](https://github.com/BnuuySolutions/PSVR2Toolkit)). That is a niche opt-in for the owner to decide on, not a default.
- **WMR motion controllers** use a "standard haptics motor" on which "short haptic pulses (5-10 ms) are less noticeable"; Microsoft recommends 40-70 ms clicks ([Microsoft Learn](https://learn.microsoft.com/en-us/windows/mixed-reality/develop/porting-apps/updating-your-steamvr-application-for-windows-mixed-reality)). WMR no longer works on Windows 11 24H2 ([UploadVR](https://www.uploadvr.com/windows-11-24h2-kills-windows-mr-support/)).
- **Pico on PC** has no documented haptic behaviour. Its PC runtime is an experimental "PicoStreamingXR" ([DCS forum, unverified](https://forum.dcs.world/topic/372463-pico-headsets-pico-connect-built-in-experimental-openxr-runtime)). Only the standalone "project Swan" lists parametric.

SteamVR has two genuinely SteamVR-only features:

- **Runtime-fired haptics.** `XR_VALVE_analog_threshold` and `XR_EXT_dpad_binding` let the runtime fire an `onHaptic`/`offHaptic` event itself at a threshold crossing, with no app latency ([openxr.h](https://github.com/KhronosGroup/OpenXR-SDK/blob/main/include/openxr/openxr.h)). The click is bound to the input, not to game state. It would fire on every left-trigger pull, not only when biotics take the focus, so it fits unconditional clicks only.
- **Per-game disable.** SteamVR 2.19.4 (2026-11-20) added per-game haptics preferences and lets users disable controller haptics per game ([TwistedVoxel](https://twistedvoxel.com/steamvr-update-2-19-4-patch-notes/)). A bug report of "no vibration" on SteamVR should check that setting first.

## Actuators smear ticks under 40 ms and flutter above about 12 Hz

What a controller can render depends first on its motor.

| Controller | Actuator | Frequency behaviour | What reaches it on PC |
|---|---|---|---|
| Quest 2 Touch | One narrowband LRA | One fixed resonant frequency (unpublished; VDXR's comment says 160 Hz) | Amplitude and duration only |
| Quest 3 Touch Plus | One wideband VCM ("TruTouch") | Up to 500 Hz; slightly weaker than Touch Pro's VCM | Link: PCM or envelope. VDXR: core vibration, frequency effect unknown |
| Quest Pro Touch Pro | VCM plus trigger and thumb LRAs | VCM up to 500 Hz; LRAs fixed frequency | Link: PCM on the VCM; LRAs simple only. VDXR: `/output/haptic` only |
| Valve Index | One "HD LRA" | Resonance unpublished; about 170 Hz reported best | Duration, Hz, amplitude per event |
| HTC Vive wand | One actuator, reported LRA [unverified] | Unpublished | Same triple |
| PS VR2 Sense | One wideband actuator plus adaptive triggers | Unpublished | "Basic controller vibration" only |
| WMR / HP Reverb G2 | ERM-like motor | n/a | Needs 40-70 ms clicks; platform removed in 24H2 |

Sources: [Meta: Haptics technology](https://developers.meta.com/horizon/design/haptics-technology/); [Meta: Haptic Feedback](https://developers.meta.com/horizon/documentation/native/android/mobile-openxr-haptic/); [VDXR action.cpp](https://github.com/mbucchia/VirtualDesktop-OpenXR/blob/main/virtualdesktop-openxr/action.cpp); [Valve](https://www.valvesoftware.com/ko/index/controllers); [Sony](https://www.playstation.com/en-au/support/hardware/ps-vr2-console-pc-difference); [Microsoft](https://learn.microsoft.com/en-us/windows/mixed-reality/develop/porting-apps/updating-your-steamvr-application-for-windows-mixed-reality).

No vendor publishes rise or brake times for any of these controllers, so the best numbers available are datasheet-class LRA figures. Texas Instruments measured three LRAs under a closed-loop DRV2605 driver at 3.6 V ([TI SLOA207A](https://www.ti.com/lit/an/sloa207a/sloa207a.pdf)):

- **start times of 43-93 ms and brake times of 17-37 ms**;
- ringing that "can last hundreds of milliseconds" without braking;
- a high-Q response that falls off "at small offsets from the resonant frequency (typically of 3 to 5 Hz)".

Those figures fit the Index and the Quest 2 Touch, both LRAs. They do not describe Touch Plus's voice coil, whose response is unpublished. VCMs are the wideband class, so the LRA limits overstate its sluggishness, but by how much is unmeasured.

Perception adds its own floor. Onset-order thresholds on the hand average **58 ms (± 31)**, and the skin is about **27 dB more sensitive at 250 Hz than at 50 Hz** ([Moallem, Reed and Braida 2010](https://pmc.ncbi.nlm.nih.gov/articles/PMC2896411)). That matters for every "heavy, low" cue, which on a frequency-true path will feel weaker, not deeper.

The most directly relevant study used Touch Plus itself. Meta's Haptics SDK "does not allow direct specification of vibration waveforms" there, so Igarashi and colleagues produced fine textures as amplitude fluctuations of about 100 Hz or below on a 150-300 Hz carrier ([Igarashi et al., arXiv:2411.07408](https://arxiv.org/abs/2411.07408)). That is the mod's own amplitude-modulation idea, and it says a VCM renders AM textures well when the path carries them at sample rate. Meta's design guidance agrees qualitatively: use rhythm, silence and "short pauses where the skin can rest", and favour "familiar cues and repetitions" ([Meta: Haptics best practices](https://developers.meta.com/vr/design/haptics-best-practices/)).

Put together, LRA and ERM controllers and every per-frame path impose three limits:

- **Pulse length.** A pulse shorter than about 35-40 ms reaches only part of its commanded strength.
- **Silence.** A silence shorter than about 50 ms merges into the beats around it.
- **Modulation.** AM whose period is comparable to the 43-93 ms rise, which is anything past about 12 Hz, flattens toward a steady buzz.

The 20 ms floor that VDXR enforces is a minimum, not a recommendation for crisp ticks.

## Meta's MIT renderer is the one SDK a GPL mod can ship

Meta open-sourced both halves of its haptics stack under MIT:

- **The runtime, `meta/meta-haptics-sdk`.** A dependency-free C/C++ library: `core/haptic_data_parametric` parses `.haptic` files, `core/renderer_parametric` renders them in real time, `core/renderer_c` is a lightweight C renderer that "generates output samples according to the ACF at a target sample rate", and the JSON5 actuator profiles include `MetaQuest.acf` and a generic VCM profile ([meta-haptics-sdk](https://github.com/meta/meta-haptics-sdk); [README](https://raw.githubusercontent.com/meta/meta-haptics-sdk/main/README.md); [ACFs](https://github.com/meta/meta-haptics-sdk/tree/main/resources/acf)).
- **The authoring app, `facebook/haptics-studio`.** It turns audio into amplitude and frequency envelopes and exports `.haptic`, `.ahap` and rendered `.wav` ([haptics-studio](https://github.com/facebook/haptics-studio); [Meta April roundup](https://developers.meta.com/horizon/blog/vr-developer-roundup-april)).

The renderer has two modes: Synthesis Mode, which produces PCM for platforms such as Quest, and Amplitude Curve Mode, for amplitude-only platforms. It is driven from an update loop "preferably running at a fixed clock rate". It does not touch OpenXR itself, so the mod would submit its output through whichever path the runtime offers.

The `.haptic` format maps one to one onto `XR_EXT_haptic_parametric`: amplitude breakpoints with optional "emphasis" transients, plus normalised frequency breakpoints ([haptic-file-spec.md](https://github.com/meta/meta-haptics-sdk/blob/main/resources/haptic-file-spec.md)). MIT is GPL-3.0-compatible and matches the project's rules: an `external/` submodule, its notice in `NOTICE.md`, and our files keep their MIT SPDX line.

| SDK / engine | What it is | Reaches PC VR controllers | Licence fit | Verdict |
|---|---|---|---|---|
| Meta Haptics SDK (open, `meta/meta-haptics-sdk`) | C/C++ `.haptic` parser and PCM / amplitude-curve renderer | Through the mod's own OpenXR calls | MIT, GPL-compatible | Use when clips come from Haptics Studio; optional for procedural cues |
| Meta Haptics Studio | Electron authoring app with a Rust core | Preview via a Quest companion app | MIT | Use for authoring |
| Meta Haptics Native SDK (closed `haptics_sdk.dll`) | C API over `xrApplyHapticFeedback` and PCM | Same | No visible licence; Meta's SDK licence bars open-source combination [applicability unverified] | Avoid; the MIT core replaces it |
| Razer Interhaptics CoreSDK | `.haps` engine with device "providers" | No OpenXR provider found | Closed x64 binaries; licence unreadable | Avoid |
| bHaptics | Vests, visor, gloves via bHaptics Player | No controllers | Bars modification and open-source use; bHaptics hardware only | Out of scope |
| Lofelt / Nice Vibrations | Mobile and Unity haptics; Rust core | None (its core "does not generate haptics") | MIT, archived 2025-08-12 | Reference only |
| MPEG-I haptics reference, Syntacts | Format converter / audio-interface synthesis | No | BSD (no patent grant) / MIT | Reference only |
| OpenVR / SteamVR Input | Duration, frequency, amplitude events | SteamVR | BSD-style headers | Nothing beyond OpenXR's core |

Sources: [native SDK](https://developers.meta.com/horizon/documentation/native/experimental/exp-haptics-native-get-started); [MPT SDK licence](https://developers.meta.com/horizon/licenses/oculussdk/) (search snippet); [Interhaptics CoreSDK](https://github.com/Interhaptics/InterhapticsEngine_CoreSDK); [bHaptics licence](https://bhaptics.gitbook.io/license-sdk); [NiceVibrations](https://github.com/Lofelt/NiceVibrations); [MPEG reference](https://github.com/MPEGGroup/HapticReferenceSoftware); [Syntacts](https://github.com/mahilab/Syntacts); [openvr.h](https://raw.githubusercontent.com/ValveSoftware/openvr/master/headers/openvr.h).

The biotic patterns are procedural: beats, a hum, a glide and an AM rate. A small oscillator of the mod's own renders them into PCM just as well as Meta's renderer would. Meta's library earns its dependency only when the project wants Haptics Studio clips, or the actuator modelling its ACFs encode.

Either way, the authoring model should be parametric-shaped:

- the hum becomes amplitude and frequency points;
- the 20-35 ms ticks become transients;
- the longer beats become amplitude segments.

One description then feeds PCM on Link, parametric on any future runtime that reports `supportsParametricHaptics`, and frame-stepped core vibration everywhere else.

## What the biotic patterns keep on each path, and what to change

The current patterns live in `core/vr/BioticHaptics.cpp`. game/PowerWheel plays them through the host's `hapticPulseHz` and `hapticContinuous`, and `core/vr/Haptics.hpp` turns the hum into 100 ms chunks. A chunk is re-sent when an amplitude change reaches 0.02 or a frequency change reaches 5 Hz, which under AM means nearly every frame. The table judges each element per path. The verdicts come from the evidence above; the PCM and VDXR feel is unmeasured.

| Element (where it occurs) | Link, PCM | Link, core vibration | VDXR (owner) | SteamVR Index / Vive | PS VR2 (Sony driver) | WMR |
|---|---|---|---|---|---|---|
| 20-25 ms ticks (Lift, FistLift, focus click) | Survive, sample-exact | Survive as amplitude-only ticks; minimum duration undocumented | Floored at 20 ms and ended a frame late (20-31 ms at 90 Hz); light | Weak: an LRA still rising stops short | Unknown, treat as weak | Lost |
| 20-25 ms gaps (FistPush, FistLift, FistPull) | Survive | Unknown timing | 11-22 ms commanded silence: merge | Merge (17-37 ms brake) | Merge | Merge |
| 40 ms gaps (Pull, Lift, FistSlam) | Survive | Marginal | 33-44 ms: marginal | Marginal | Marginal | Merge |
| 45-120 ms beats | Survive | Survive | Survive (±1 frame) | Survive | Survive | Survive |
| Frequency hints 60-340 Hz | Real on the VCM, but 60-80 Hz feels weak | Ignored | Forwarded, probably clamped (unmeasured) | Real, mostly as loudness around 170 Hz | Unknown | No |
| Pitch glides in hums (Push, Lift, Slam, fist layer) | Real | Lost | Unknown | Glides away from resonance fade | Unknown | No |
| AM at 6 and 9 Hz (FistPull, Pull) | Survive | Survive (10-15 updates per cycle) | Survive | Survive | Survive | Partly |
| AM at 16, 18, 22 Hz (Slam, FistSlam, FistPush) | Survive | About 4-6 updates per cycle: roughness at best | Same, plus network jitter | Shallow, close to a steady buzz | Shallow | Lost |
| Amplitude contours | Survive | Survive | Survive, if not clipped | Survive | Survive | Partly |

Four changes follow on every per-frame path: VDXR, Link's core vibration and SteamVR.

**Open the gaps to at least 55 ms of planned silence.** That is five frames at 90 Hz, above the onset-order threshold and LRA braking. **Keep ticks at 30 ms or more**, rising to 35-40 ms on SteamVR's LRAs, and buy strength with amplitude rather than brevity. **Keep the tugs at 6-9 Hz with smooth cosine modulation.** **Move the trembles to 10-12 Hz with near-square gating at a depth of 0.8 or more**, and to 10 Hz or below on SteamVR. The tug-tremble contrast is then carried by waveform shape and depth as well as rate.

The PCM path can keep the authored numbers as they are. Its schedule is sample-exact, and Touch Plus's VCM is the wideband class.

| Gesture | Commit today (onset/ms/amp/Hz) | On per-frame paths | Hum today | Hum on per-frame paths |
|---|---|---|---|---|
| Push | 0/45/0.85/200 | Keep; 50 ms at 180 Hz on SteamVR | Smooth, 160→240 Hz | Keep; 160→200 Hz on SteamVR |
| Pull | 0/50/0.65/110, 90/70/0.85/90 | Second beat at 110 ms (60 ms gap) | Tug 9 Hz, depth 0.6 | Keep; carrier at least 120 Hz on SteamVR |
| Lift | 0/20/0.35/240, 60/20/0.50/280, 120/30/0.70/320 | 0/30/0.40, 85/30/0.55, 170/35/0.75; 200-250 Hz on SteamVR | Smooth, 220→320 Hz | 200→250 Hz on SteamVR |
| Slam | 0/90/1.0/70 | Keep length; peak 0.85; 110 Hz on SteamVR | Tremble 16 Hz, depth 0.5 | 10-12 Hz gated, depth 0.8 |
| Shield | Chest confirmation | — | Smooth swell, 150 Hz | Keep |
| FistPush | 0/50/1.0/110, 70/30/0.5/80 | 0/50/0.85, 105/35/0.45 | Tremble 22 Hz, depth 0.45 | 10-12 Hz gated, depth 0.8 |
| FistLift | 0/20/1.0/320, 45/20/0.8/320 | 0/30/0.8, 85/30/0.8; add a third tick at 170 ms if it still reads like FistPush | Smooth, 260→340 Hz | 220→280 Hz on SteamVR |
| FistPull | 0/80/0.9/90, 100/100/0.6/70, 220/120/0.35/60 | 0/80, 135/90, 280/100 (55 ms gaps) | Tug 6 Hz, depth 0.7 | Keep; carrier at least 100 Hz on SteamVR |
| FistSlam | 0/80/1.0/70, 120/100/0.8/60 | Second at 140 ms; peaks 0.85/0.7 | Tremble 18 Hz, depth 0.55 | 10-12 Hz gated, depth 0.8 |
| Focus / fist click | 25/0.45/240; 35/0.70/110 | 30 ms and 35 ms; 35-40 ms on SteamVR | — | — |

Several smaller fixes sit next to these tables:

- **Amplitude headroom.** The caller scales amplitudes by `haptic / 0.35` and clamps at 1.0. Several commits already peak at 1.0 at the default strength, so any stronger setting flattens FistLift's 1.0/0.8 and FistSlam's 1.0/0.8 into equal beats. That erases the main carrier on VDXR. Author peaks at 0.85 or less, or scale each pattern so its peak hits 1.0 with its ratios preserved.
- **The hum's quiet window.** The window after a commit (`kQuietAfterCommitS`, 0.3 s) is shorter than the lengthened FistPull commit. Because the host resumes the buzz between pulses, a hum could fill the new gaps. The window should be at least the pattern's length plus 0.1 s.
- **Frequency per runtime.** Link's core path ignores the frequency, so send the authored value. VDXR's effect awaits the experiment above. On SteamVR, compress the open-hand layer into roughly 160-250 Hz and the fist layer into 100-130 Hz, so the open-hand gestures stay lighter and smoother and the fist gestures rougher. Cap at 300 Hz, and have the host substitute about 170 Hz whenever a request carries 0 and the runtime name is "SteamVR/OpenXR". The research found no data on PS VR2's frequency handling, so give it the SteamVR mapping and let amplitude carry it.
- **Heavy cues on PCM.** The 60-70 Hz "thuds" will feel weak on a frequency-true path, given the skin's 27 dB deficit at 50 Hz. Render them as a 90-120 Hz carrier at full amplitude, or Igarashi-style as a 150-200 Hz carrier with a 40-70 Hz amplitude envelope for roughness.

Finally, rhythm should separate gestures within a layer. Today four fist-layer commits share one or two beats, and two of them differ only in sub-25 ms gaps that will merge. The motions differ too, but the haptic signature should not depend on pitch anywhere except the PCM path.

## A Link PCM path takes ten bounded steps

The plan below adds PCM and envelopes where Meta's runtime lists them and keeps the core vibration as the universal fallback. Everything runs on the host's frame thread, after the action sync, where `ApplyPendingHaptics` already runs. That respects the rule that XR work stays on that thread.

| Step | What | Where | Check |
|---|---|---|---|
| 1 | Enable `XR_FB_haptic_pcm`, `XR_FB_haptic_amplitude_envelope` and `XR_EXT_haptic_parametric` (also `XR_EXTX1_haptic_parametric`) only when enumerated. Hand the result to the host. | `[MEVR]` seams in `src/halcyon/le1/xr_session.cpp` (beside the HP and depth extensions) and `src/halcyon/le2`, `le3` `me2_xr.cpp` | Log line `haptics: the runtime offers ...` under Link, VDXR and SteamVR |
| 2 | Resolve `xrGetDeviceSampleRateFB` (and `xrHapticParametricGetPropertiesEXT`) by `xrGetInstanceProcAddr`. Chain `XrSystemHapticParametricPropertiesEXT` into `xrGetSystemProperties`. | `core/xr/Input` | Function pointers non-null only where listed |
| 3 | Query the rate per hand with `XrHapticActionInfo{haptic_, hands_[hand]}` after action attach and on every interaction-profile change. A rate of 0 means fall back. | `core/xr/Input::DeviceSampleRate` | Log the real Touch Plus rate, today an unpublished number |
| 4 | A pure, unit-tested synthesizer per hand. A phase-continuous sine at the hum's frequency, with the glide and AM applied at sample rate, mixed with the beats as short bursts (1-2 ms edges for crisp, 5-10 ms for soft) and limited to [-1, 1]. Optionally Meta's `renderer_c` with `MetaQuest.acf` for Studio clips. | New `core/vr/HapticSynth`, tests in `mevr-tests` | Deterministic sample snapshots; a WAV dump for inspection |
| 5 | A scheduler that keeps about 30-40 ms queued (three frames at 90 Hz). Each frame it renders from the queue's end to now + lead and submits with `append = XR_TRUE`, advancing by `samplesConsumed` and keeping the remainder for the next frame. Time is kept in `XrTime` or QPC, because GetTickCount64's resolution is 10-16 ms ([Microsoft](https://learn.microsoft.com/en-us/windows/win32/api/sysinfoapi/nf-sysinfoapi-gettickcount64)). | `plugin/XrHost` | Counters: submits, short consumes, underruns |
| 6 | Interrupts: a commit, a release or a click re-renders from now and submits with `append = XR_FALSE`, which clears the queue at no added latency. Stop is `xrStopHapticFeedback`. | `plugin/XrHost` | Commit onset jitter under one frame |
| 7 | Mix rather than interrupt: one stream per hand replaces the "pulse interrupts the buzz" rule, so a hum continues under a beat. | `core/vr/HapticSynth` | Hum-plus-beat test case |
| 8 | Envelope tier, for Link when PCM's rate is 0 but envelopes are listed: each commit or release `Pattern` as one `XrHapticAmplitudeEnvelopeVibrationFB` at 1 kHz amplitudes, giving exact gaps. The hum stays on the core call. | `core/xr/Input::VibrateEnvelope` | Gap test on Link |
| 9 | Path selection and observability: per hand parametric, then PCM, then envelope, then core with an explicit Hz. A `[Haptics] path = auto | simple` key for A/B tests; logs and a snapshot field. HostServices can stay unchanged while the mod's `hapticPulseHz`/`hapticContinuous` API carries the requests. A richer pattern request needs a version bump, with host and mod deployed together. | `plugin/XrHost`, settings | Snapshot shows the chosen path |
| 10 | Testing: offline tests cover chunk accounting with simulated short consumption. The fake headset (SteamVR's null driver) lists no PCM, so the real check is a `notes/headset-checklist.md` line: Quest 3 on Link, the A/B against the core path, and the rate read in step 3. | tests, checklist | The owner's verdict once; numbers logged |

Three unknowns bound this plan:

- Touch Plus's device sample rate. Step 3 reads it.
- Link's haptic latency, which no source gives.
- How the runtime reports a full queue: the spec leaves `samplesConsumed < bufferSize` on a non-append call undefined.

Meta's own sample streams a 10 s clip by sleeping 1000 ms between appends on a detached thread ([Meta-OpenXR-SDK XrControllers](https://github.com/meta-quest/Meta-OpenXR-SDK/blob/main/Samples/XrSamples/XrControllers/Src/main.cpp)). That cadence suits playback, not interactive cues; the per-frame top-up with a short lead is the right shape here. If Meta's PC runtime later lists parametric, steps 4-7 collapse: the same description goes out as amplitude points, frequency points and transients, with the runtime's 50 ms late-frame hold as the safety net.

## Conclusion

The question "which haptic engine?" turns out to be a question about the runtime: on PC only Meta's Link runtime accepts a waveform, and the owner's daily path accepts amplitude and time alone. That reverses the natural design order. The biotic patterns should first be made fully distinguishable as rhythm and amplitude contour: counts, lengths, gaps of 55 ms or more, and slow, deep modulation. Frequency should then be layered on as enrichment where a path proves it delivers it. The deeper payoff of a parametric-shaped pattern description is that it lets the mod adopt each better path as runtimes add it, without re-authoring.

Three cheap measurements would collapse most of the remaining uncertainty:

- what VDXR does with 60 Hz against 320 Hz, and with 0.5 against 1.0;
- the Touch Plus sample rate that `xrGetDeviceSampleRateFB` reports on Link;
- whether the Index still falls silent at 0 Hz and tolerates a fresh event every frame.

A phone accelerometer taped to a controller would turn all three into numbers rather than impressions, which is how this project prefers to judge changes.

## The probe of Virtual Desktop's LibOVR (2026-11-29, open)

The first of those measurements, and whether VD can carry more than the core vibration at all, does not need a feature request:
VDXR loads Virtual Desktop's own LibOVR implementation, and LibOVR's public API already has a buffered path
(`ovr_GetTouchHapticsDesc`, `ovr_SubmitControllerVibration`, `ovr_GetControllerVibrationState`). `tools/vd-haptics-probe`
(`mevr-vd-haptics-probe`) loads that DLL the way VDXR does (`VirtualDesktop.LibOVRRT64_1.dll` in the folder named by
`HKLM\SOFTWARE\Virtual Desktop, Inc.\Virtual Desktop Streamer\Path`) and asks it through those public calls only: no
disassembly, no decompiling (CLAUDE.md's rule for closed binaries).

1. With the headset connected through Virtual Desktop and no game running: `mevr-vd-haptics-probe.exe query`. It prints which
   of the eleven calls the DLL exports, the session's status (`HasInputFocus`), the connected controllers, each hand's
   `ovrTouchHapticsDesc` (`SampleRateHz`, `SampleSizeInBytes`, the queue sizes) and the left hand's playback state.
   A `SampleRateHz` above 0 means VD reports buffered haptics; 0 means it doesn't.
2. Then `mevr-vd-haptics-probe.exe feel`, the left controller in hand. It narrates six steps, 0.8 s each, 1.2 s apart:
   basic vibration at frequency 1.0 (LibOVR's high), 0.5 (LibOVR's low), 60 Hz and 320 Hz (as VDXR sends it), 160 Hz at half
   strength, each re-asserted every 50 ms as VDXR does each frame; then, only if step 1 reported a rate and 1-byte samples,
   a buffered pattern: three 40 ms taps 80 ms apart, a 0.3 s pause, a 0.5 s swell. The owner says which steps felt different.

What it found so far (2026-11-29 and 11-30, headset not connected): the DLL loads, all eleven calls are exported (the
buffered three included), `ovr_Initialize` succeeds, and `ovr_Create` returns -1007 (`ovrError_NoHmd`), so neither the
descriptor nor the feel has been read. Exported is not implemented: only step 1's descriptor and step 2's sixth step answer
that. What follows from each answer:

- **Steps 3 and 4 feel different from each other**: VD reads hertz; the frequency hints carry on VDXR as the PCM table
  above assumes for Link, and the SteamVR compression of the hint ranges applies to VDXR too.
- **Steps 1, 3 and 4 feel the same, 2 different**: VD keeps LibOVR's contract; send 0.5 or 1.0 deliberately (VDXR passes
  the mod's Hz through raw, so that needs a VDXR change or an `[MEVR]` mapping in the host's call).
- **All the same**: frequency is a no-op on VDXR; rhythm and amplitude carry everything (this note's first recommendation).
- **A rate above 0 and the taps felt crisp**: VD's LibOVR plays buffered haptics. VDXR would need an `XR_FB_haptic_pcm`
  (or envelope) mapping onto it to give the mod sample-exact gaps; a concrete, small request to VDXR's maintainer (MIT,
  open source), with this probe as the evidence.
