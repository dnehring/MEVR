<!-- SPDX-License-Identifier: MIT -->
# Audio

The game's audio for two ears and the sounds placed on foot. Moved verbatim from CLAUDE.md on 2026-11-27 (its "Systems" table is the map of these files); keep it current when the system changes.

## The game's audio for two ears: OpenAL Soft; people and the gun on foot

**The game's audio for two ears: OpenAL Soft** (`[Audio] spatial = hrtf | soft | game`, default hrtf, read at attach;
research/69 "OpenAL Soft as the mod ships it", 2026-11-10): the game's OpenAL (Creative's router `OpenAL32.dll` and its
software device `wrap_oal.dll`) only pans; `plugin/OpenAlSoft` (host) loads `ASI\audio\soft_oal.dll` at the very start
of attach and detours every router function OpenAL Soft also has to it, **all enabled at once** (MinHook's queue: the game
opens its device during attach, and one-by-one hooks lost that race), the device and context through wrappers that ask for
`ALC_HRTF_SOFT`; Creative's driver loaded by the time of the switch puts everything back. The game's import slots alone
are not its route (GetProcAddress too). **No game file is replaced**: `tools/fetch-openal-soft.ps1` builds it from the
pinned source release (static C runtime) into `external/openal-soft`; deploy-asi copies it to `ASI\audio`; package-release
ships it in `payload\audio` with its licences and the source tarball in `licenses\` (LGPL-2.0-or-later; `-NoAudio`); MEVR
Setup installs, repairs and uninstalls it on the manifest. Logs `audio:` (`[Audio] trace = 1`: every OpenAL/DirectSound
library load and who asked). Measured: a voice 77 degrees to the right reaches the left ear 0.9 ms later. `[Audio] gainDb`
(3) makes up OpenAL Soft's quieter mix through its `volume-adjust` (a config the host writes to `%LOCALAPPDATA%\MEVR\openal-soft.ini`
and names in `ALSOFT_CONF` before loading it) with its limiter on: the same level as the game's own audio, no clipping.
**On foot too: people near the player and his gun** (research/69 "The audio list", 2026-11-11, offline; [verify] in the
game): `engine/VoicePlace` takes three lists (`voice_place::Publisher`: the conversation's, whose old `Set(voices, count)` is
unchanged; `Overheard`; `Gun`) and a voice may be "centred sources only" (the wave's +0x78 after the game's update: 0 is a cue
the game left in the centre; its own placed sounds stay its mix). `game/SoundPlace` (rule `core/vr/SoundPlace`, unit-tested),
game mode 0 with the view the player's: every visible BioPawn but the player's within reach named at its head under
`cw::PlaceVoice` (`[Audio] overheard`, `overheardWithinM` 8 ...; at most 16, those heard in the last 2 s first), and the held
weapon actor at its drawn muzzle (`[Audio] gun`; the weapon's own `oAudioComponent` is the weapon actor's; which actor owns the
shot's source is [verify]: **`mevr voices census [s]`** logs every source's owner, cue and whether the game placed it). The
hook now goes in for every player on foot (`EnsureVoicePlaceHook`). The menu's **Sound** page sets `[Audio] spatial`,
`gainDb` (the host's: "Applies when the game next starts") and the mod's `overheard`, `gun`. Logs `sound place:`, `voice
census:`; snapshot `"mod"."soundPlace"`.
