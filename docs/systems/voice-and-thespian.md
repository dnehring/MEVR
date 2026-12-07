<!-- SPDX-License-Identifier: MIT -->
# Voice and Thespian mode

Spoken squad orders and spoken replies. Moved verbatim from CLAUDE.md on 2026-11-27 (its "Systems" table is the map of these files); keep it current when the system changes.

## Voice orders

- LE1 voice orders ([research/54](../../research/54-voice-squad-commands.md) "The voice path built", 2026-11-05; HostServices v31): **hold the
  LEFT grip at the left ear (the radio), speak, let go;** the open left hand hums in the radio zone, stronger nearer the ear
  (`[Voice] earCue`, `earCueStrength`; the holsters' contact buzz, `game/Voice` `EarCue`), so the spot is found by feel. The host owns the microphone and the recognizer: `ASI\voice\MEVR-Voice.dll`
  (`src/voice`, our C interface `VoiceApi.h` over Moonshine Voice's prebuilt MIT library and ONNX Runtime; `tools/fetch-voice.ps1` fetches
  them into `external/moonshine-voice` and the models into `models/voice`, both gitignored; `tools/deploy-asi.ps1` copies them to
  `ASI\voice` for development installs. MEVR Setup downloads ONNX Runtime and the models into `%LOCALAPPDATA%\MEVR\voice`
  for all three games): WASAPI capture, a Moonshine stream per listen with `tailMs` after the release, partials every `intervalMs`, key-term
  biasing from the roster, word timestamps, the game's audio ducked; **the recognizer on one thread** (`[Voice] threads = 1`, Moonshine's `MOONSHINE_ORT_SINGLE_THREAD` set by the DLL before the models load; ONNX Runtime's default pool of every core, spinning, stalled the game 2 s per spoken order on 2026-11-06, gotchas/recognizer-on-every-core; the listen switch is applied on the DLL's worker, never under its lock on the render thread); `plugin/Voice` loads it on a worker (no DLL or models: voice off, one
  log line), listens on the mod's request or `[Voice] key`, reads `%LOCALAPPDATA%\MEVR\voice.request` (`wav <path>`, `listen <s>`,
  `keyterms`, `stop`). The mod (`game/Voice`, rules `core/vr/VoiceGesture`, unit-tested) claims the squeeze before the flat orders, joins a
  listen's lines and gives them to `squad_orders::Say`; a settled partial that parses whole is given early (`earlyDispatch`, `settleMs`);
  a refusal is two buzzes. **The squad's answer is the game's own line** (`game/SquadAck`: `BioPawn.OnChatterLinePlayed` on the squadmate's pawn is the
  answer, `SquadHandleChatterEvent` / `HandleChatterEvent` / `PlaySoundSet` heard too; traced 2026-11-05: a follow's bark is Shepard's own, a
  hold is answered by the squadmate through the HOLD formation, a `QuickCommandMoveTo` by nothing, so the order's sound set is played by us
  after `ackFallbackS` when no line came; `[SquadOrders] ack*`); power orders through `powerRoute = tactical | ai` [verify]. **The model tier**: `core/voice/Grammar` (per-scene GBNF, unit-tested), `core/voice/Llm`
  (llama.cpp's shared build loaded by name, the prefix cached, greedy under the grammar; compiled only with `external/llama-cpp`),
  `plugin/VoiceModel` (`[Voice] llm`, a GGUF in the shared voice library's `llm` folder), asked by the mod when the rules say "not sure"; data and fine-tune in
  `tools/voice-model` (`pipeline.py`: one config per run, resumable steps, sweeps, `runs.tsv`; research/54 "The fine-tune": the
  first LoRA on Qwen3-0.6B, 20,000 synthetic lines, 58 min on the 4090, 939 of 1,000 held-out lines exact; its q8_0 GGUF is
  `models/voice/llm/model.gguf`, which deploy-asi ships; under llama.cpp 285 of 300 exact at 0.62 s median on 4 quiet threads,
  **only with the chat template around the prompt** (`Llm`'s `Settings::chatTemplate`, the trainer's `SYSTEM` line; `[Voice]
  llmChat`) and `-` allowed as the grammar's order: without them 2% and 81%). Benches: `mevr-voice-bench` + `tools/voice-bench.py` over `tools/voice-tts-corpus.ps1`'s WAVs,
  `mevr-llm-bench`. **The menu's Voice page** (research/54 "The menu's Voice page", 2026-11-06): the microphone by name
  (the DLL's `MevrVoiceDevices`, interface v2: host and `ASI\voice` deploy together), a live input level bar, the recognizer's
  status, size, the radio hum and the hold-to-talk key; a new microphone, size or the switch restarts the recognizer on
  `plugin/Voice`'s worker. Logs `voice:`, `voice model:`, `squad orders: ... answered`; snapshots `"voice"` (host), `"mod"."voice"`,
  `"mod"."squadAck"`. Run in the game on the fake headset with a file feed (research/54 "In the game"); a real microphone and the
  fine-tuned model's answers in play are the checklist's (section 1).

## Thespian mode

- LE1 Thespian mode ([docs/thespian-mode-plan.md](../../docs/thespian-mode-plan.md), [research/70](../../research/70-thespian-mode.md):
  the log and the step-by-step guide; built 2026-11-13, **off by default**, `[Thespian] on`, the menu's Voice page >
  Thespian mode (experimental); HostServices v39 `setThespian`, the voice DLL's interface v3: host, mod and `ASI\voice`
  deploy together): in a conversation the player reads a reply aloud and it is taken; Shepard's recording is skipped.
  **The mod** (`game/Thespian`): while a wheel is up it reads the live replies as cards (every reply function of
  `BioConversation` takes a POSITION in `m_lstCurrentReplyIndices`; investigate topics are in that list, category 5; GUI
  style 4 is an unavailable reply; a later reply of a category an earlier one has can't be picked), asks the host's
  recognizer for an **open listen** (`setVoiceListen(2)`: no button, the game's audio not ducked; `game/Voice` stands
  down, `thespian::OwnsMicrophone` / `OwnsListen`), gives it the wheel's rare words as key terms, matches every update of
  the transcript against the cards (`core/voice/ScriptMatch`: in-order alignment with each card's line and label, decided
  while speaking or at the end; unit-tested) and lets **the turn's rules** (`core/vr/Thespian`, unit-tested,
  `tests/ThespianTests.cpp`) say when: a line read to its end after `endMs` (200) of quiet (`vr::voice::State::silentMs`,
  the DLL's clock over a noise floor), one stopped part-way after `pauseMs` (900) if the matcher is sure at the end and
  the strictness allows it (`strictness = relaxed | performer | method`: decided; half the line or the label; nine
  tenths), never on a guess, never while the other person still speaks (`m_fRemainingVOLength`: the wheel comes up about
  2.5 s before their line ends), talk nobody can place dropped after `staleMs`. **Never on a misheard word** (research/70
  section 10, after the owner's first session): cards with the same reply are one choice (`Card::reply`; the panel shows
  them as one row, the labels joined); words match Exact, Close or Loose (`Quality`: "Cairns" for "Saren's") and a lead
  that rests on a word only heard alike is not decided (`Result::doubtful`: `Mic::Doubt` "Not sure which: read it again or
  say its label", the words dropped for a second reading; log `thespian: not sure which:`); the key terms take a name at a
  sentence's start too (`core/voice/GameNames.inc`, generated: `tools/thespian-census.py --names`) and a name of several
  words as one term ("Eden Prime"). **A reply is taken as the wheel takes
  it**: `BioConversation.QueueReply(position)` (no wheel location, no sub-menu), only while `m_bDisplayingWheel`; then the
  player's actor is named to `engine/VoicePlace` with gain 0 (`Publisher::Thespian`) and `SkipNode()` is called once
  `m_pSpeaker` is the player and `m_nSelectedReply` names the reply (a tick earlier the skip is refused), unless the
  reply is `bUnskippable`; measured: the next line 125-140 ms after the commit. **The sequels** (lane BETA13, 2026-11-28,
  research/95 section 3): the same skip (`SkipNode` is the player's own skip of a line on ME2 and ME3 too), with no mute before it
  (their audio is Wwise, not ME1's ISACT voice place), so a line's first tick or two may be heard. A pick by hand ends the turn and plays
  Shepard's voice (`handPick = silent`: silenced and skipped too). Stand-downs: no recognizer, a wheel whose text isn't
  English, a menu wheel (every reply a label only, `th::MenuWheel`: the rapid transit's `sta00_cab`). **The host** (`plugin/Thespian`, `assets/menu/thespian.rml` / `.rcss`; the layout is the owner's concept art):
  the panel the mod sends each tick (`vr::thespian::Panel`: rows, lit words, the microphone's mark, the other person's
  line and head) as one quad 0.90 m wide, 1 m from the eyes, under the line of sight to the speaker (ahead of the head
  on the 3D screen), placed once per wheel, its rows `vr::thespian::RowsRml`'s markup. **The game's own wheel is hidden
  while the panel stands** (the movie's Flash `HideWheel` through `oPanel.InvokeMethod`, `m_bDisplayingWheel` untouched, so
  the handler still takes the stick and hides it after a pick); **the left stick brings it back** (the handler's own
  `UpdateConversationOptions`) and the panel folds away; a turn ending with nothing taken shows it again (`[Thespian]
  hideWheel = 0` keeps it; `mevr thespian wheel show|hide`). Console `mevr thespian [cards | watch on|off | say <words> | pick <position> | on | off | auto |
  status | feed <wav> | stick <position>]` (`feed`: a WAV heard in the microphone's place by the open listen, the test
  without a voice; `stick`: the card taken as the stick takes it; the plot after spoken replies equalled the stick's in two
  conversations, saves compared);
  logs `thespian:`, `thespian panel:`; offline look `mevr-menu-preview`'s `thespian-*.png`. Offline tools (phase 0):
  `tools/conversation-scan --wheels` / `--vo-extract`, `tools/thespian-census.py` (3,072 wheels, 4,493 distinct lines,
  none said without a wheel), `mevr-thespian-bench` (text: 11,771 of 11,774 right, 0 wrong), `tools/thespian-vo-bench.py`
  (the recognizer over 1,200 of Shepard's recordings: 99.3% right, 0 wrong); their outputs are game text and audio:
  `scratch/thespian/` only. Not planned: "said in your own words" (the owner, 2026-11-14: ROADMAP.md "Not planned"). Not built: a hover look from gaze. [verify] in the
  headset: a real microphone's quiet clock in a noisy room, the panel's place and legibility (notes/headset-checklist.md).
