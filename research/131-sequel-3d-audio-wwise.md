<!-- SPDX-License-Identifier: MIT -->
# 131: Two-ear (HRTF) audio on ME2 and ME3, through Wwise

2026-12-13. The owner: "ideally we'd ... implement 3d audio in me2/3". ME1 has it (`plugin/OpenAlSoft`, docs/systems/audio.md):
the game's OpenAL calls go to OpenAL Soft with HRTF. The sequels have no OpenAL (T50, G37: closed as n/a on 2026-11-27).
This note reopens G37 with a route that works on Wwise, written as an implementation guide. Nothing here is built yet.

## 1. What the sequels' exes give us (checked 2026-12-13, offline)

- **Both exes export Wwise's API by name.** `dumpbin /exports MassEffect2.exe` (and `MassEffect3.exe`): 328 exports, 308 of
  them `AK::...` (the same set on both games). Reproduce:
  `& "<VS>\VC\Tools\MSVC\<ver>\bin\Hostx64\x64\dumpbin.exe" -nologo -exports "<game>\ME2\Binaries\Win64\MassEffect2.exe"`.
  The exe's imports are hidden (the DRM resolves them at run time; `dumpbin -imports` lists only d3d11, dxgi, PhysXLoader64,
  Activation64), but the export table is plain: **`GetProcAddress(GetModuleHandle(nullptr), "<mangled name>")` reaches
  them with no RVA, no byte pattern and no `engine/Addresses.hpp` row.**
- Exports that matter here (mangled names in the dumpbin output; `SoundEngine@AK` = `AK::SoundEngine::`):
  `SetBusConfig`, `SetPanningRule`, `GetPanningRule`, `GetSpeakerConfiguration`, `SetSpeakerAngles`, `GetSpeakerAngles`,
  `SetListenerSpatialization`, `Query::GetListenerSpatialization`, `Query::GetListenerPosition`, `Query::GetPosition`,
  `SetPosition`, `GetListeners`/`SetListeners`/`SetDefaultListeners`, `AddOutput`, `ReplaceOutput`, `RemoveOutput`,
  `GetOutputID`, `GetDeviceSpatialAudioSupport`, `RegisterAudioDeviceStatusCallback`, `RegisterPlugin`, `RegisterPluginDLL`,
  `SetMixer`, `SetBusEffect`, `StartOutputCapture`/`StopOutputCapture`, `GetWindowsDevice` (returns an `IMMDevice`),
  `GetWwiseXAudio2Interface`.
- **Version:** `AddOutput`/`ReplaceOutput` with `AkOutputSettings`, `GetDeviceSpatialAudioSupport` and
  `Query::GetListenerSpatialization` put it at Wwise 2019.1 or later **[verify]**: no version string is in clear text.
- The exe names `XAudio2_7.dll`, `XAudio2_8.dll`, `XAudio2_9.dll`. Wwise 2019's System sink is WASAPI (`GetWindowsDevice`
  hands out an `IMMDevice`); the XAudio2 names are its legacy sink. **Which one the game uses is [verify] (step 1).**

## 2. What two-ear audio needs on Wwise

Wwise already places every 3D sound by its game object around the listener, but it pans to the device's speakers: on a
headset that is stereo panning, as ME1's ISACT did. HRTF needs either each voice before the mix (a Wwise mixer plugin) or a
mix with enough directions to binauralize afterwards (virtual speakers).

| Route | Verdict |
|---|---|
| A. **Virtual speakers.** Wwise renders 7.1 (or 7.1.4) because we present the endpoint as that layout; we binauralize the channels (each a source at its speaker's direction) through OpenAL Soft's HRTF and write stereo to the real endpoint | **Recommended.** No game file, no bank, uses only the device API and OpenAL Soft that ME1 already ships. Horizontal resolution of 7 speakers (4 more above with 7.1.4) |
| B. Ambisonic master bus (`SetBusConfig` with an ambisonic `AkChannelConfig`) and an ambisonic-to-binaural decode | Better sphere, but the System sink then decodes the ambisonics to the device layout itself: we would need the raw field, which needs our own sink (route C). Keep as a later upgrade of A if the sink can be made to pass it |
| C. Our own Wwise plugin (mixer plugin on the master bus, or a sink): `RegisterPlugin` + `SetMixer`/`ReplaceOutput` | Each needs a ShareSet ID that exists in a loaded bank (`AkOutputSettings.audioDeviceShareset`, `SetMixer(bus, shareSetID)`): authored data the game doesn't have. Rejected unless a bank can be injected |
| D. Windows Spatial Sound (Wwise's 3D audio objects, `GetDeviceSpatialAudioSupport`) | Needs the player to turn on Windows Sonic (a player runtime tweak: never), and the authored "Allow 3D Audio" on the device ShareSet. Rejected |

## 3. Route A in steps

1. **Probe (one sequel run, fake headset, skill `sequel-run`, under the run lock).** In the host, log at attach and at the
   first level: which sink opened (`IMMDevice::Activate` of `IAudioClient`/`IAudioClient3` from the game's module, its
   `Initialize` format: channels, mask, rate, period; or `XAudio2Create` and `CreateMasteringVoice`'s channels); the result
   of the exported `GetSpeakerConfiguration(0)` and `GetPanningRule`; and, each second, `Query::GetListenerPosition` of the
   listener (`GetListeners`/default listener) against the HMD pose. Answers: the sink, the master layout, and whether the
   listener already turns with the head (it does if the game's audio listener is the view, and the view carries the head:
   [verify] on Halcyon's LE2/LE3 renderers).
2. **Make Wwise render 7.1.4 (fallback 7.1).** WASAPI sink: wrap the game's `IAudioClient` (host, `plugin/` like
   `OpenAlSoft`): `GetMixFormat` and `IsFormatSupported` answer `WAVEFORMATEXTENSIBLE` 12 channels (`KSAUDIO_SPEAKER_7POINT1`
   plus `SPEAKER_TOP_FRONT_LEFT|RIGHT`, `SPEAKER_TOP_BACK_LEFT|RIGHT`), float 32, the endpoint's rate; `Initialize` opens the
   real endpoint in its own format; the wrapper's `IAudioRenderClient::GetBuffer` hands Wwise a 12-channel staging buffer and
   `ReleaseBuffer` renders it (step 3) into the real buffer. Then `SetPanningRule(AkPanningRule_Speakers, output 0)` through
   the export, so Wwise doesn't fold for headphones. XAudio2 sink instead: `CreateMasteringVoice(InputChannels = 12)` and an
   XAPO on the mastering voice (`SetEffectChain`) that does step 3 in place, output 2 channels.
3. **Binauralize with OpenAL Soft's loopback device** (`ALC_SOFT_loopback`: `alcLoopbackOpenDeviceSOFT`,
   `alcRenderSamplesSOFT`), stereo float, `ALC_HRTF_SOFT = ALC_TRUE`: 12 streaming mono sources, `AL_SOURCE_RELATIVE`, each at
   its speaker's direction (ITU 7.1.4 angles: front ±30°, centre 0°, sides ±90°, backs ±135°, tops ±45° azimuth at 45°
   elevation; LFE at the centre, -inf or low gain), one block queued per channel per `ReleaseBuffer` and the same number of
   frames rendered: one block of latency. The same `soft_oal.dll` ME1 ships (already in every game's `ASI\audio` from MEVR
   Setup? **[verify]**: today it is installed for LE1 only), `[Audio] gainDb` as ME1's.
4. **The head.** If step 1 shows the listener does not carry the head's rotation, rotate the 12 directions by the head's
   rotation relative to the listener each block (the pose from `HostServices`), else leave them head-fixed.
5. **Settings and menu:** `[Audio] spatial = hrtf | soft | game` becomes every game's (today LE1's): `game` leaves the
   endpoint alone. The Sound page (research/le2-menus.md: greyed on ME2) opens on the sequels.
6. **Checks.** Offline (`mevr-tests`): the virtual-speaker renderer fed an impulse on the right-side channel reaches the left
   ear later than the right (ME1 measured 0.9 ms at 77°); silence in gives silence out; block sizes from the endpoint's
   period. In the game: `tools/audio-loopback` records the mix, a known 3D sound (a squadmate's line beside the player) shows
   the interaural delay, and A/B against `spatial = game`.
7. **Placement (G38)** stays separate: Wwise already positions people and weapons by their game objects, so ME1's
   `VoicePlace` (which fixed ISACT cues left in the centre) may not be needed at all: step 1's census of `Query::GetPosition`
   for the speaking pawn answers it.

## 4. Risks

- Wwise may open the endpoint in exclusive mode or through `IAudioClient3` low-latency: the wrapper must cover what it uses.
- If the master bus is authored with a fixed layout (not "same as device"), presenting 12 channels changes nothing: then
  `SetBusConfig(master, 7.1.4)` through the export.
- OpenAL Soft's loopback adds one block (about 10 ms at the shared-mode period); its HRTF is the same as ME1's.
