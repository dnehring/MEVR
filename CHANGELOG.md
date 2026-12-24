<!-- SPDX-License-Identifier: MIT -->
# Changelog

What changes for players from one release to the next. Newest first; each release is tagged `v<version>` in git, and
`tools/package-release.ps1` copies its entry into the release notes (`.github/release-notes-template.md`). The version
itself is written in one place only: `project(MEVR VERSION ...)` in `CMakeLists.txt`.

## Unreleased

## 0.5.7 (2026-12-24)

- **Two-handed guns point where your hands point.** With both hands on a rifle, shotgun or sniper rifle, the barrel now follows
  the line between your two controllers. Before, taking hold could swing the gun well away from it, and letting go swung it
  back. If you calibrated, the gun points the way you calibrated it with both hands on, and the shoulder no longer pulls it out of your hand
  when you hold it out in front of you.
- **Mass Effect 3's Atlas is driven with your hands.** You see its two arms. The cannon points where your right hand points and
  its shots land there; before, you couldn't aim it up or down. The claw follows your left hand, and a real swing strikes. The
  left trigger fires the rocket, which couldn't be fired from the controllers at all.
- **The Reaper on Rannoch can be fought in VR.** The targeting laser follows the gun in your hand, and letting go of the grip no
  longer puts it away. The fight is also a little easier: the weak spot is larger and the Reaper's beam turns more slowly. Set
  `easier = 0` under `[TargetLaser]` in settings.ini for the original difficulty.
- **Climbs and vaults work in more places in Mass Effect 2 and 3.** You can start one anywhere along a ledge, not only at its
  middle, and climbs and vaults in Mass Effect 3's opening that showed their prompt but did nothing now work.
- **Mass Effect 3 powers.** Biotic Charge casts from your hand again; every hand cast was refused. The power wheel and the icons
  on your arm now show the game's own icons.
- **Punches reach enemies at arm's length, in all three games.** Mass Effect 3's first husk couldn't be hit from close up.
- **The Mako's cockpit drives only by its lever and stick.** The left thumbstick could steer it until you first took hold of a
  control, and it felt backwards in corners. The triggers and grips no longer fire or boost while your hands are off the
  controls. The chase view is unchanged.
- **The Hammerhead's zoom camera is taller and looks like a screen.** The picture now runs from the roof's edge down over
  the dash instead of filling only the windshield, behind a blue display film with faint scan lines, corner brackets, a
  FWD OPTIC label and the zoom (FOV 30°, 12°, 5°), as in the Mako's cockpit. It sits in a dark housing, the overhead display
  and your hands stay in front of it, and its blue light falls on the roof, the dash and the walls around it, fading in and
  out with the zoom. MEVR Setup updates the cockpit on Install or Repair.
- **A hint of each power's gesture on your arm.** Beside each power's icon, a faint moving mark shows the way your hand moves to
  cast it. Turn it off with `armGestureMarks = 0` under `[PowerWheel]` in settings.ini. The card that explains the gestures now
  goes away at your first cast, or after 8 seconds.
- **The 3D cinema screen opens in front of your body,** not wherever you happened to be looking. In first-person conversations the
  dialogue wheel does the same, and Comfort > Conversations > Dialogue wheel size changes its size.
- **Prompt size.** A new slider sets how large the prompts over people, doors and terminals are, and they stay in place better.
- **Mass Effect 2's tutorial hints name the VR controls** for your squad's powers and orders.
- **First-person scenes in Mass Effect 3** (experimental, off by default): when the balcony falls on Earth, your view falls with
  Shepard, and a scene no longer waits for you when you can't reach the person walking.
- **Stability and smoothness.** A large clean-up across the three games: less work on every frame, and many places that could
  crash the game are now guarded.
- **The game in your language.** If you chose your language in Steam (the game's Properties > Language), Mass Effect now
  starts in it with MEVR too; before, MEVR started it in English unless the Legendary Edition launcher's own settings named
  a language. **Still in English?** With the EA app, or with ME3Tweaks' loader
  (LEBinkProxy) in the game's Launcher folder, MEVR can't read Steam's choice: choose your language once in the settings of
  the game's own launcher, and it stays.
- **MEVR's menu in Italian, Spanish, French and German.** It follows the game's language by default; Comfort > This menu >
  Language changes it. The translations are first drafts: corrections are welcome.

## 0.5.6 (2026-12-17)

- **Mass Effect 2 and 3 are back in the download.** MEVR 0.5.5's ZIP had only Mass Effect 1 by mistake, so MEVR Setup
  didn't offer the sequels. This release has all three games again: pick Mass Effect 2 (a beta) or Mass Effect 3 (an alpha)
  at the top of MEVR Setup's window, then Install. Your settings and calibration carry over.

- **The Hammerhead's windshield has a zoom camera in Mass Effect 2's Firewalker mission.** In the cockpit, click the right
  stick: the windshield shows a magnified picture along the cannon's aim, with a crosshair. Click again for 12° and 5°, and once
  more to see out of the window again, as in the Mako. MEVR Setup adds it to an installed cockpit on Install or Repair.
- **Your hands work in Mass Effect 3's pause menu.** Mass Effect 3 froze Shepard's arms while the game was paused, so the menu
  on the omni-tool stayed where it opened and couldn't be touched. The arms now follow your controllers there, as in Mass
  Effect 1 and 2.
- **Submachine guns and heavy weapons get a sight and your calibrated hold in Mass Effect 2 and 3.** Mass Effect 2's SMGs and
  both games' heavy weapons were not recognised as guns of a kind, so they had no red dot and ignored your calibration. They
  now use the assault rifle's. (Mass Effect 3's SMGs already did.)
- **A quick pull of the left trigger no longer casts a power in Mass Effect 2 and 3.** It opens the weapon wheel, as a longer
  pull does.
- **More settings can be changed in Mass Effect 2 and 3's VR menu.** Body holsters, grip holds, holster buzz, physical melee,
  steady view, draw speed, sights, prompts at the object and the game screens in the room worked there but were greyed out.
  In Mass Effect 3, changes on the Voice page are now saved too.

## 0.5.5 (2026-12-13)

- **DLSS Super Resolution is now a separate download.** DLSS used to come as a full, separately built copy of each game's
  mod. It is now a small add-on (`MEVR-DLSS.zip`) with its own release, which every version of the mod loads. Nothing changes in
  how you get it: select **DLSS Super Resolution** under *What goes in* in MEVR Setup, and Setup downloads, checks and installs
  it. Installs that already use DLSS move to the add-on automatically at this update, and keep their DLSS settings. Without
  the add-on, the DLSS rows stay hidden in the VR menu and the game renders as before.
- **More reliable releases.** The release build no longer waits on openal-soft.org, which didn't answer GitHub's servers;
  it downloads OpenAL Soft's source from MEVR's own copy (checked against the same SHA-256).

## 0.5.4 (2026-12-12)

- **Smooth head-turning in Mass Effect 1.** Fixed a race between the game thread and render thread where fast frames could
  stamp a finished eye pair with the next frame's head pose, causing severe jitter when turning your head left and right even
  at a locked frame rate. Each rendered eye-0 view now resolves its exact pose arm directly from the scene renderer's camera.
- **Clean reflective floors and working in-world shops from conversations in Mass Effect 1.** Turning planar reflections off
  (the default) now skips the reflection render completely and clears the floor's reflection texture to black, eliminating
  single-eye hologram reflections and mismatched character reflections on reflective floors like the Presidium Emporium.
  Opening a shop straight from a conversation now keeps stereo rendering, removes the 16:9 letterbox bars and close-clipping,
  and stands the purchase screen in physical space as a kiosk instead of falling back to a head-locked full-screen display.
- **Stereo rendering stays intact with wider capture targets (all three games).** Fixed a bug where widening UE3's shared
  depth buffer (such as when using a 16:9 capture camera on headsets with tall eye aspect ratios) caused eye depth clears
  to be missed and dropped VR rendering to mono.
- **Stabilized 16:9 Streamer desktop view (all three games).** Display > Streamer desktop now reprojects both rendered VR eyes
  directly into a 16:9 picture with minimal frame-rate cost (no third scene render), keeping genuine first person in vehicles
  (Mako, Hammerhead, Skycab), on foot, and with omni-tool screens, and passing 3D cinema screen cutscenes and flat menus
  straight through. New **Streamer desktop view** (`Full`, `Wide`, `Tight`; `Full` captures both eyes' width and vertical
  perspective with a 1:1 centre) and **Streamer desktop stabilization** (`Off`, `Gentle`, `Strong`; levels head roll and
  smooths small shake without black borders) rows replace the old FOV picker.
- **Drive the Skycab in first person in Mass Effect 2.** Releases with cockpit assets include the cabin for the
  Lair of the Shadow Broker chase. Grip the holographic wheel to steer, use the right trigger to accelerate and
  the left to brake. Liara sits beside you and your other squadmate rides in the back. Setup installs and repairs
  the cabin without replacing the mission. To keep the original chase camera, set `SkycarFirstPerson=0` under
  `[Experimental]` in settings.ini.
- **Clearer VR picture: vignette, depth of field, bloom, and film grain off in VR (all three games).** Turns off the game's
  screen-edge vignette (including across level/chain rebuilds), depth of field blur, bloom glow, and camera-mode post-process
  film grain while keeping the game's colour grading and tonemapping intact, and sharpens the in-world shop window. Set
  `[Display] depthOfField = 1` or `bloom = 1` in `settings.ini` to restore the game's.
- **Opt-in Hybrid stereo on Mass Effect 2 and 3, and optional DLSS 5 Neural Rendering.** Hybrid stereo (alternate-eye warp) is
  available in all builds (off by default), works alongside DLSS Super Resolution, keeps power effects aligned per eye, and
  stays steady while our menu is open. Optional DLSS 5 Neural Rendering with live pass tuning is also available when installed.
- **DLSS is sharper, and DLAA is gone.** DLSS Super Resolution now sharpens its result and lets the game use the sharper
  texture detail DLSS needs, so Quality keeps as much fine detail as DLAA did while rendering under half the pixels and holding
  90 Hz. DLAA is no longer offered: at a full-size target it missed 90 Hz and blurred more than having DLSS off. A saved DLAA
  becomes Quality the next time you turn DLSS on. On all three games with the DLSS download.
- **DLSS Ultra Quality.** A new DLSS quality step above Quality: the game draws 77% of your resolution in each direction
  instead of 67%, for a sharper picture at a little more GPU time.
- **DLSS no longer doubles what ME2 draws when you turn your head.** Its work made the game give up hiding what's behind walls
  for the second eye. Now each eye waits for its own answer, so at a high resolution with DLSS Quality, missed frames drop
  from about 2% to under 0.5%.
- **Weapon sight picture: one grip for every gun.** Controls > Weapon drawn has a new **Weapon sight picture** row. **Fixed
  grip** holds every gun at the same angle in your hand, the way most VR shooters do, so the sights come up where you expect
  without looking down them; a **Gun angle** slider tilts the barrel to suit your wrist, and **Use my pistol calibration**
  copies the angle of your calibrated pistol hold. **Calibrated** keeps the holds your guided calibration measured. If you
  have never calibrated your controllers, you now start on Fixed grip (before, the gun followed the controller's own pointer,
  which sits well above a natural pistol grip); if you have, nothing changes until you pick. On all three games.
- **Two hands on a gun hold it the same way every time.** Grab anywhere on the gun: your left hand goes to the foregrip and
  the gun swings to line it up with your hand, so the gun sits at the same angle between your hands on every grab and stays
  put while you hold it. Before, each grab ended at a different offset. With a calibration (Calibrated), every grab now takes
  your calibrated rifle hold, not only a grab near where your hand was when you calibrated. On all three games.
- **The sniper rifle no longer jolts your body and view on each shot.** With Running sway off (the default), the game's own
  camera shake still shoved Shepard's whole body, the gun and your view about 4 cm back for a tenth of a second on every
  sniper shot (about 1 cm on an assault rifle), even with gun kick off. The body now stays where you are. ME1.
- **Every gun drawn in one hand sits where the pistol does (Calibrated).** An assault rifle or a sniper rifle in one hand now
  takes your calibrated pistol hold, as the shotgun already did, and eases onto the shouldered rifle hold as your left hand
  takes it. Before, a rifle drawn one-handed pointed well off where the pistol's sight had taught you to look.
- **Squad placement arc aims cleanly from your hand and drops to the floor at walls.** The placement arc now leaves along your
  hand's aim consistently on every controller and drops to the floor at the foot of a wall when you point into one.
- **A render resolution slider.** Display > Render resolution is now a slider from 50% to 120% of your headset's own eye
  size, in steps of 5%, on all three games. Quality, Balanced and Performance still pick 100%, 85% and 75%; any other
  value shows as Custom. Mass Effect 2 and 3's **Maximum resolution per eye** row and its 3200-pixel ceiling are gone.
  Restart the game after moving the slider.
- **Bug reports say what your frame rate was.** Every report made in the game now carries the last 30 seconds of frame
  timing, in all three games, with nothing to switch on first. REPORT.md says who set the pace: full rate, SteamVR
  throttling the game, the render thread, the game thread, or something outside the game (the GPU, the compositor, a frame
  limiter). A report that says "it was laggy" now arrives with the lag in it.
- **First-person conversations (experimental):** speakers and listeners in Mass Effect 2 and 3 keep eye contact when the game
  leaves an NPC without a look-at target (matching Mass Effect 1), bystanders glance at the speaker, characters holding a pose
  can glance toward you without turning their bodies, looks aimed at Shepard always track your VR eyes in all three games, and
  fixed a facing drift and walk-jitter/leg-animation issue in Mass Effect 2 and 3.

## 0.5.3 (2026-12-11)

- **Corrected Enhanced Squadmates downloads for Mass Effect 1 and 2.** Setup now downloads packs that apply to verified
  stock game files. The corrected packs preserve the reviewed appearance. Use **Download again** if Setup has an older
  pack cached.
- **Optional downloads are pinned to your release.** MEVR Setup (and the copy in the game's ASI folder) now downloads DLSS,
  Enhanced squadmates and the voice model only as the exact files your MEVR release names, checked against their size and
  SHA-256, without asking GitHub which files are newest. The install record lists which add-on files are installed.

## 0.5.2 (2026-12-06)

- **DLSS in Mass Effect 2 and 3 starts from your render resolution.** Turning DLSS on keeps the game's render resolution as
  the full-size target: DLAA renders at all of it, Quality at about two-thirds, Performance at half, Ultra Performance at a
  third, and turning DLSS off puts the resolution back. A new **Display > Maximum resolution per eye** (2400, 2800 or 3200
  pixels, 3200 by default) caps the size per eye, keeping its shape. Restart the game after changing either.
- **The DLSS files are a download of their own.** They now come from a separate release page (`dlss-v0.5.2`), so the main
  download no longer carries them. MEVR Setup still fetches them only when you tick DLSS, and checks each one.
- **Mass Effect 1 draws the second eye with less work** and keeps small distant objects it used to drop (the new defaults:
  objects down to 4 pixels drawn, repeated draw state skipped in the second eye). **Advanced > Performance > Experiments**
  lets you try the right eye's edge, the view shape and the frame wait from the menu.
- **MEVR Setup recognises your game by its contents.** An up-to-date game whose version number reads differently is no
  longer refused; the mod checks the same at start. **Enhanced squadmates** downloads are smaller (shared data stored once),
  and **Download again** repairs a cached pack.
- **MEVR Setup downloads voice models in one click.** Tiny, Small and Medium each have a Download button and show their progress.
  Additional models queue while a download runs. A failed download shows the error and offers Retry. Speech recognition can
  be installed independently of the fine-tuned order model.
- **Voice downloads are shared across the trilogy.** Each recognizer and the fine-tuned order model need one download per
  Windows account. Setup automatically shares verified files from earlier per-game installs.
- **The new biotic arm on every install.** MEVR Setup fits the biotic arm's effects to your armour at every install, update
  and Repair, even when the moving bodies are left out or fail to build. Before, such an install kept the old floating
  badges and the glow at the hand.

## 0.5.1 (2026-12-05)

- **Mass Effect 3 melee: the strike lands as you swing.** Punching with your weapon away now hits at once from your arm
  instead of playing the heavy melee's lunge, and so does the melee with a gun drawn. Vanguards and Adepts see their biotics on
  the fist; the other classes draw an orange omni-blade out of the omni-tool past the fist, with the game's own omni-blade
  sounds. A strike that lands thumps the striking hand. `[Throwables] meleeInstant = 0` brings back the game's lunge,
  `meleeHandLook = 0` the bare fist.
- **New, off by default: the squad's idle looks.** With `[Squad] idleGaze = 1` (or `mevr gaze on`), squadmates at ease glance
  about: at you, at each other, round the room, and look back when you look at one of them. It doesn't work in Mass Effect 2 yet.

- **MEVR Setup checks for updates when it opens, and the game's menu tells you when one is out.** Setup used to look for a
  newer release only when you pressed Check on its Welcome page. It now asks GitHub each time it opens and offers Download
  and install right there. The in-game menu shows "MEVR x.y.z is out: quit the game and open MEVR Setup to update" (on the
  left under the status chips, and in Diagnostics > About) while a newer release than the one you play exists. The game
  itself never goes online: it reads what Setup last found. `checkOnStart = 0` in `MEVR-Setup.ini` turns the check on
  opening off.
- **MEVR Setup: voice orders for Mass Effect 2 and 3.** Setup's Optional content page offered the voice orders only for Mass
  Effect 1 and said they weren't available for the sequels, though the mod has them in all three games. Each game now gets the
  voice orders' DLL with the mod, and Optional content downloads the recognizer and its models into that game's own
  `ASI\voice`. The texture packs stay Mass Effect 1's.
- **New, all three games, off by default: "I am a biotic god" mode.** Your biotic powers recharge four times as fast, pistols
  and shotguns shoot where you point, a shotgun's spread is halved and Barrier protects three times as much; squadmates and
  enemies keep the game's rules. Turn it on in the menu (Controls > Combat) or with `[BioticGod] on = 1`; every number is a
  setting in `[BioticGod]`.
- **First-person conversations, Mass Effect 2 and 3: you follow a scene that walks Shepard elsewhere, and are not sent where it
  hides him.** Mass Effect 3's elevator scene walks Shepard through the halls to Anderson, Kaidan and James: you stayed 39 m
  away for its last 15 seconds and were dropped once 51 m down a shaft. You now end beside them; a place with no floor and
  nobody near (where a scene parks Shepard out of its camera) keeps you where you are, and a short step where the scene's
  people stand is a walk-in (the floor marker) rather than a fade: the elevator's fades went from 8 to 1 (where a door stands
  between).
- **First-person scenes, Mass Effect 2 and 3: a cutscene between two conversations stays in first person.** After a load,
  Mass Effect 3's opening chains conversations and cutscenes with no walking on foot in between. Each cutscene went to the 3D
  screen, and each conversation after one opened from the screen with a fade. Now the walk to the elevator and the elevator's
  exit play in first person, and the walk to the hearing goes on in the world with no screen and no fade. In the walk to the
  elevator a floor marker shows where Shepard walks, so you can walk with Anderson, and the elevator's conversation starts
  where you are. A conversation that follows a cutscene starts where you stand, with no fade, unless a lift carried Shepard
  away from you during it or he ended on another floor.
- **First-person conversations, Mass Effect 2 and 3: someone the scene faces toward another person keeps talking to them.** A
  speaker staged facing someone else (Udina addressing the Council) no longer turns his body to you just because the game names
  you the listener; people speaking to you still turn to face you.
- **First-person conversations, all three games: walking in a conversation no longer climbs onto furniture.** A step up past a
  stair's height (a bench, a booth, a kiosk's counter) stops you at its edge; in Mass Effect 3 the walk had lifted Shepard half a
  metre to a metre onto them.
- **First-person conversations, Mass Effect 2 and 3: a conversation that opens right after a load now moves into first person
  in a new place too.** Mass Effect 3's opening on Earth (the walk to the hearing, the elevator, the hearing) stayed on the 3D
  screen because a new game has no place you walked in before it; it now goes into first person once the world has loaded and
  been on screen for 3 seconds, as conversations after a cutscene already did. `[Cinematics] worldAfterLoad = 1` brings back the
  old rule. With `worldNoPlace = presence`, a recording or a voice with nobody to see (a log, an intercom) is heard where you
  stand.
- **Mass Effect 2 and 3: loading a save while playing no longer holds its opening scene in first person.** A save that starts
  in a conversation or cutscene (Mass Effect 3's shuttle ride to the Citadel), loaded while you walked around, was taken for a
  scene you had walked into: it was held in first person and the load after it never finished. It now goes on the 3D screen
  until the new place has loaded, then into first person.
- **First-person conversations, Mass Effect 2 and 3: a call from someone far away no longer flickers between the 3D screen and
  first person.** A conversation the game opened right after a cutscene or load, whose speaker turned out to be far away (the
  Illusive Man's call after Veetor), was handed into first person and sent back to the screen on every frame for as long as it
  played. It now stays on the screen.
- **First-person scenes: two experiments, off by default.** `[Cinematics] worldWatch = 1` (all three games) lets a cutscene in
  which Shepard doesn't move (an enemy's entrance, a ship landing, the others acting) play around the player where they stand
  instead of on the 3D screen. `[Cinematics] worldNoPlace = presence` (Mass Effect 2 and 3) lets a conversation the game never
  places Shepard in be overheard in first person when one of its people stands near and in sight.
- **First-person conversations, all three games: people who walk into a scene now really walk, never on the spot.** A character
  whose line starts with a walk is moved to where the scene sends them in step with their own walk, turning onto the way and
  ending facing as the scene has them. One with nowhere to go stands still until the walk is over instead of stepping in place,
  and one you can't see plays the walk as the game made it. Fixed (Mass Effect 1): Ashley stayed at the door of Shepard's quarters
  in the romance scene instead of walking over; she now reaches Shepard, walking where a person can get through, and otherwise
  put in her place once you look away (never moved while you watch). `[Cinematics] worldPoseWalkIn = lock` brings back the old
  behaviour.
- **The squad's power wheel (the right stick click) now switches your squadmates' weapons too.** Each squadmate's weapons sit
  in a band of their own beyond their powers, marked differently from the powers, with the one they hold edged in orange.
  Reach out to one, or push the right stick all the way toward it and hold a moment, and press A: the weapon stays lit when you
  let the stick go, and the stick picks powers again once it has been back to the centre. The wheel now leans back like the
  left hand's instead of standing upright in front of you. The wheel's light now comes
  from an omni-tool watch lit on the armour of Shepard's right wrist, the same light as the left arm's tech powers, as the
  left hand's wheel comes from the omni-tool.
- **MEVR Setup now fits the arm effects to your armour.** After the moving bodies it cuts both arms of Shepard's armour out of
  your own game files, so the biotic arm is drawn on the armour you wear and the squad wheel's omni-tool watch on your right
  wrist. It takes about half a minute to a minute a game and changes nothing in the game folder; if it fails, the
  install still finishes and the biotic arm keeps its old overlay. Optional content's Build runs it again.
- **Mass Effect 3 now draws the biotic arm.** With the Biotics tile equipped, the power badges run down your left forearm's
  armour and the biotic strands wrap the arm, as in Mass Effect 1 and 2.
- **No more stutter the first time the biotic arm or a power wheel shows.** Their power icons are now drawn in the background
  instead of in the middle of a frame, which held up the headset's picture for about a tenth of a second (longer on slower
  processors). An icon may now appear a moment after its badge or tile.
- **Mass Effect 2 and 3, first-person conversations: a conversation that starts right after a movie now continues in first
  person.** It used to stay on the 3D screen to its end (Lazarus's shuttle ride with Miranda and Jacob). It now starts on the
  screen and moves into first person under one fade once the world is drawn and nothing is still loading. You sit in Shepard's
  seat. `[Cinematics] worldAfterLoad = 0` keeps the old behaviour.

## 0.5.0 (2026-12-03)

- **Fixed (Mass Effect 2): the galaxy map in the CIC.** Its disc is now Mass Effect 1's size (it was a small circle), objects
  near the map's camera (a mass relay) no longer go cross-eyed, and the CIC around the galaxy map is no longer washed out: the
  depth of field stays on throughout.
- **Mass Effect 2 and 3: Biotic Charge has its own effect in the headset.** The Vanguard's charge now winds up around you, streaks
  across to the target and bursts where you land, drawn for your eyes instead of on a body you no longer see. `[Vfx] dash = 0`
  turns it off.
- **Fixed (Mass Effect 3): grabbing a ladder's bars did nothing; only the sides worked.** A grip anywhere on the ladder now
  climbs it, bars or sides, and the label at the ladder says "Grip ladder" (A doesn't climb ladders in VR). Your drawn hand no
  longer stops on bars that aren't there.
- **All three games, first-person conversations: a kiss or a blow no longer sends the whole conversation to the screen.** A
  conversation with a line where someone acts on Shepard (a kiss, a hug, a punch, a grab) used to play entirely on the 3D screen,
  so Ashley's, Liara's and Kaidan's chats on the Normandy were never first person. Now it stays first person until that line, then
  fades once to the 3D screen for the rest, with Shepard put back where the scene wants him. Built and tested offline; not yet
  checked in a game or headset.

- **Mass Effect 2, first-person conversations: a conversation right after a wheel stays first person.** Opening the power or
  weapon wheel just before a conversation (First Aid on Wilson after the medi-gel tutorial on Lazarus) left that conversation on
  the 3D screen, as if a load had opened it. The wheels now count as time on foot. Built; not yet checked in a game or headset.

- **Mass Effect 2 and 3, first-person conversations: a scene that sits or crouches Shepard puts you there.** When a conversation
  has Shepard crouch or sit somewhere other than where you are standing (meeting Jacob behind cover on Lazarus), the fade into the
  seat now also takes you to that place, at Shepard's eyes beside the people of the scene. Before, you crouched where you stood,
  away from the scene, and could not walk while crouched. Within a step and a half of the place nothing changes. Setting
  `worldSeatAtMark` in `[Cinematics]` (on). Checked on a test headset in ME2; not yet in ME3 or the headset.

- **All three games: tech powers by gesture.** Your left-hand power wheel now has a **Tech** tile next to Biotics. Equip it and
  the same motions you use for biotics (left trigger held, hand off the gun) cast your tech powers: push for Overload, punch
  with a fist for Incinerate, pull for Energy Drain, yank with a fist for AI Hacking or Sabotage, raise your palm to launch a
  Combat Drone, a fist raised for Cryo Blast, slam down to set a Sentry Turret or Decoy, and the grip on your chest for Tech
  Armor (Mass Effect 1: Overload, Sabotage, AI Hacking, Neural Shock, Damping and Shield Boost). A Sentinel switches between
  Biotics and Tech on the wheel. The how-to card says TECH and your hand glows the omni-tool's orange. Each motion's power is a
  setting (`techPush` and the rest in `[PowerWheel]`); `tech = 0` hides the tile. Checked by tests; not yet in a game or headset.

- **All three games: your squad's powers at your right hand.** The right stick click no longer opens the game's own power wheel.
  It opens a wheel of your squad's powers at your right hand, in the look of your own power wheel: the first squadmate's powers
  down its left side, the second's down its right, each named at the top, and the game pauses as it did under the game's wheel.
  Move your right hand (or the right stick) to a power; the enemy it would go to is marked just as for your own powers (point your
  left hand at another enemy, or look at one, to change it; the gun in your right hand doesn't pick, since that hand is on the
  wheel); press A and your squadmate uses it, the game runs again and the wheel closes. A power still cooling down, or one with no
  enemy marked, flashes red and the wheel stays open. On both power wheels a power cooling down now fills its tile from the bottom
  as it recharges, like the game's own power icons. Click the stick
  again to close it without an order. Checked by tests and by script on Mass Effect 2 (Jacob's Pull at a drone); not yet on
  Mass Effect 1 or 3 with a trained squad, nor in a headset.

- **Mass Effect 2 and 3: no stagger when you're hit hard.** A blast at close range (a mech blowing up next to you after a Biotic
  Charge, say) used to stagger Shepard: the game carried you and your view about a metre back over two seconds, and your body
  vanished meanwhile. In VR first person the stagger is now refused like the flinch: you stay where you stand, your body stays
  yours, and a short buzz in both hands tells you that you were hit; the damage is the game's. Being knocked off your feet,
  ragdolled or grabbed still hides your body under a short fade. `[Body] hitReactions = 1` brings the game's reactions back.
  Checked by tests, not yet in the game.

- **MEVR Setup: a game that is just closing no longer blocks an install.** Clicking Install, Repair or Uninstall right as the game
  (or its launcher) closed could be refused with "close it first" for a moment, because the closing game was counted as still
  running. Now only a game that is actually running refuses them. Checked by tests, not yet on a player's machine.

- **All three games, first-person conversations (experimental): you no longer end up looking over a ledge's edge.** Walking with
  the left stick in a conversation used to stop only once your body stood right at the edge of a drop, so your view could hang out
  over it (on Mass Effect 1 your view sits a little behind your body, so walking backward toward an edge put you looking down from
  a metre or more above the floor below). Now the walk stops a short step before the edge, with your view still over the floor.
  Small steps and stairs are walked as before. Checked by tests on a made-up ledge and by script on Mass Effect 1 and 2 (walking
  elsewhere is unchanged); not yet seen at a ledge in the game or in a headset.

- **Mass Effect 2 and 3, first-person conversations (experimental): everyone keeps one place for the whole conversation.** The
  game moves people between marks at its camera cuts and lines to frame each shot; standing in the scene you saw someone turn
  toward a spot they never went to, or step aside for no reason. Now a person stays where they stand and, when the scene turns them
  toward someone, turns toward that person from where they actually are (and still turns to you when you talk, wherever you stand),
  unless the scene really sends them somewhere: across the room, out of the group or through a door. Then they walk there, or go
  while you're looking elsewhere, and never through you or the way you're walking. Checked by script on Mass Effect 2, not yet in a
  headset.

- **Mass Effect 1, first-person conversations (experimental): people no longer jump from pose to pose, and walking follows the
  sequels' rules.** As on Mass Effect 2 and 3: a line that starts someone in a new pose blends in from the one before (the gestures
  and the lip sync keep playing), a line that would start someone away from where they stand plays in place, a new facing becomes a
  turn at a natural pace (little turns that only framed the game's camera are dropped, and bigger changes happen while you're
  looking elsewhere when they can), and a small shuffle the game makes is a walk, not a hop. Walking around a conversation now keeps
  you out of closed doors as well as walls, only stops at the triggers the level's script is waiting on, and holds while the screen
  is black, while a lift or ride you stand on moves, and while your hands are busy with the scene; when a conversation walks Shepard
  along, the area you can walk in goes with it. Checked by script, not yet in a headset.

- **Mass Effect 2 and 3, first-person conversations (experimental): people no longer jump from pose to pose.** The game re-stages
  everyone at each camera cut and starts every line from a new pose; the flat game hides that behind its cut, but standing in the
  scene you saw Jacob snap to a new facing, or start a line two metres away and walk backward to where he stood. Now a new pose
  blends in from the one before (the gestures and the lip sync keep playing), a line that would start someone away from where they
  stand plays in place, and a new facing becomes a turn at a natural pace; little turns that only framed the game's camera are
  dropped, and a bigger change happens while you're looking elsewhere when it can. Someone talking to you no longer swings away from
  you at a cut. Checked by script on Mass Effect 2, not yet in a headset. The menu's Report a bug now also keeps the last 30 seconds
  of where the people of the scene stood and turned.
- **First-person conversations and scripted scenes: you stay at your own height.** In a conversation or a scripted walk shown in
  the world (the Council hearing, the walk with Anderson and the ride up to the chamber), your eyes are now exactly as high over
  the floor under Shepard as your own eyes are over your floor, every moment, as when you walk around yourself: no jump up at a
  scene's start or when the scene cuts to Shepard's place, no slow sinking back afterwards, and crouching lowers your view. Where
  Shepard sits, the seat still sets your view. Mass Effect 1, 2 and 3. Checked by script on Mass Effect 1 (and once on Mass
  Effect 2), not yet in a headset.
- **Mass Effect 2 and 3, first-person conversations (experimental): walking around a conversation keeps to the floor.** The
  left stick no longer walks you through walls or closed doors, off ledges or out of a seat in a scripted scene, and never into a
  trigger the level's script is waiting on (which could start the next scene mid-conversation); you stop a little further from the
  person you walk up to. You also don't walk while the game's screen is black, while a lift or a ride you stand on moves, or while
  your hands are doing something the scene asks of them, like a drink at the bar; and when a conversation walks Shepard along (a
  walk-and-talk), the area you can walk in goes with it, so you can keep up. While the replies are up the stick still only
  chooses a reply. Checked by script on Mass Effect 2 and 3, not yet in a headset.
- **Mass Effect 2 and 3, first-person conversations (experimental): you start walking from where Shepard stands in the scene.**
  When a conversation places Shepard a few steps from where you pressed the button, a pale ring on the floor shows his place and
  the area you can walk in is around it, so you walk in yourself; scenes that begin past a doorway (meeting Miranda on Lazarus) are
  now reachable. A place in another room still takes you there under a short fade.
- **Mass Effect 2 and 3, first-person conversations (experimental): people walking up to talk no longer stop in your face.**
  Someone of the conversation or your squad who stopped short on the way to their place in the circle could end up right in
  front of you or between you and the one speaking (Jacob and Wilson at Miranda's door on Lazarus); now they carry on to their
  place, or step aside where they can't get there. Checked by script on Mass Effect 2, not yet in a headset.
- **Mass Effect 2 and 3, first-person conversations (experimental): a group the scene arranges stays as arranged.** When a scene
  places people on purpose (the quarian guards around Tali when you meet her again on Freedom's Progress), nobody, your squad
  included, is walked into a circle around you any more; they stay where the scene put them, as in Mass Effect 1. And a video
  call with someone far away (the Illusive Man after Freedom's Progress) now plays on the 3D screen instead of leaving you facing
  an empty room. Not yet checked in the game.

- **Mass Effect 2 and 3, as a beta.** The sequels now play much more like Mass Effect 1: casting a power no longer moves the
  body you see, Mass Effect 3's melee and hit cameras stay in first person, your shields and ammo ride on your wrist and gun in
  Mass Effect 3 too, the squad and loadout screens stand in the room with Shepard in them, and both games keep running when
  their window loses focus. On PC headsets other than a streamed Quest they also take frame timing from Mass Effect 1, which
  halves their heaviest work. Some of this has been checked only by script so far, not yet in a headset.
- **The menu's Holster button is gone, on all three games.** Let go of the gun at its holster to put it away (the grip holds
  it while squeezed); the menu's top bar keeps Game menu and, on Mass Effect 2 and 3, Leave.
- **Mass Effect 2 and 3: the squad record and the mission's weapon loadout stand in the room with Shepard behind them, as Mass
  Effect 1's equipment and squad screens do.** They opened on a flat screen floating in a black void; now the screen stands on
  your wrist or in the room like the game's other screens, the game's own picture of Shepard (or his armour) behind its buttons,
  the place you stood held around it, and the ray and your fingertip work on it. The armour locker is meant to open the same
  way but hasn't been tried yet. `[WorldUi] figure = 0` (as on Mass Effect 1) shows them without the picture, the level behind.
- **Mass Effect 2: an experimental first-person cockpit for the Hammerhead in the Firewalker mission, off by default.** The
  Hammerhead drives from the game's chase camera as before; **Controls → Hammerhead cockpit → Sit in the cockpit** puts you in
  Shepard's seat with the Mako's throttle and stick in your hands. MEVR Setup fits the cockpit to that mission's files (Repair
  puts it back after a file check, Uninstall restores the original). Not yet tried in a headset.
- **Mass Effect 2 and 3 wait for the headset's next frame as Mass Effect 1 does, on every headset but a streamed Quest.** On a
  PC headset (an Index, a PS VR2, a Pimax...) the game now starts each frame's work as soon as the last one is shown, so the
  graphics card is never a frame behind: at the heaviest places measured the render thread's work halves and frames over the
  90 Hz budget all but disappear. A Quest over Link, Air Link, Steam Link or Virtual Desktop keeps today's timing until it has
  been checked in the headset. `[Performance] earlyFrameWait = 0` keeps the old timing everywhere.
- **Thespian mode (experimental, off by default) on Mass Effect 2 and 3: a reply you read aloud is no longer read again by
  Shepard.** His recording of that line is skipped as it starts, as in Mass Effect 1, so the other person answers you at once
  (its first moment may be heard: the sequels' sound can't be silenced ahead of the skip). A reply picked with the stick
  still plays his line.
- **Mass Effect 3: a melee strike and a knockback no longer throw the view behind Shepard.** For half a second a strike (and a
  second or two a knockback) the view jumped a metre and a half behind your body; it now stays at your eyes, as on foot.
- **Mass Effect 2 and 3 keep running when the game's window loses focus, as Mass Effect 1 does.** A click beside the window,
  an alt-tab or the headset's dashboard froze the enemies and your squad until the window had the focus again. `[Game] pauseUnfocused = 1` brings the game's own pause back.
- **Mass Effect 3: your shields and health on your left wrist, your ammo on your gun.** As on Mass Effect 1 and 2, a look at the
  back of your left wrist shows the shield and health bar, and the ammo counts with the gun's picture ride on the gun itself
  (beside the pistol's slide), instead of at the bottom of the floating HUD. Raise the gun to your eye and its panel steps back to
  the HUD so the sights stay clear.
- **Mass Effect 2 and 3: a quick grab right after a power still draws your gun.** Grabbing a holster while the game was still busy
  (a power's cast, a weapon switch) used to click as if the gun came out while nothing did; now the grab waits until the game lets
  the gun out, and the click comes with the gun, as on Mass Effect 1.
- **Mass Effect 2 and 3: casting a power no longer moves your body or your view.** On ME2 a cast threw the view back a metre
  behind Shepard (his back and arms in front of your eyes for half a second); on ME3 it swung the rifle out of your right hand and
  across the view. The game's cast animation is now kept off the body you see, while the power itself fires exactly as before
  (same moment, same projectile from your left palm). Shepard's still body pose also no longer waits for you to put the gun away
  once: a saved one is used until your armour's own is learned. On Mass Effect 1, Throw no longer moves the gun in your hand.
- **Mass Effect 3: double-tap A at a low wall or ledge to vault or climb up, as on Mass Effect 2.** VR has no cover snapping,
  so ME3's walls and ledges that only a vault or a climb crosses (the prologue's first ledge, Mars and Menae) had no way over.
  A "Vault" or "Climb up" label shows over the wall where a double tap acts; a step or two away, Shepard walks to it first (your
  stick takes over at once). It works with the gun in your hand. The controller guide names it on Mass Effect 2 and 3.
- **Mass Effect 2: squad powers ordered by voice now cast.** "Jacob, pull" queued the order where the squadmate never took it;
  it now goes the way the game's own power wheel gives it, so Lazarus's Pull tutorial moves on (and the game's power wheel, the
  right stick click held, orders a squadmate's power too).
- **Mass Effect 2: First Aid on the hand wheel is cast on yourself.** It counted as a power aimed at a place: a push with
  nothing under your hand was refused, and with an enemy near it aimed the medi-gel at the enemy.
- **Mass Effect 2 and 3 no longer pull you into the game's cover when a level script puts you there.** Some scenes (Lazarus's
  Pull tutorial, Freedom's Progress's heavy mech) move Shepard to a cover spot and snap him into the game's cover, even while
  loading a save made there; in VR you now stay standing where the scene puts you, and the scene goes on.
- **The Performance modes on Mass Effect 2 and 3.** Display's Performance row (Quality, Balanced, Performance) works on the
  sequels too, over the settings they have: the render size, FSR, the grass distance and ambient occlusion (they have no
  small-object culling, and their dynamic shadows stay off). Balanced is what you have now; the other two are untested there yet.
- **A Quest stuck at half rate after a load recovers on Mass Effect 2 and 3 too.** Mass Effect 1's fix comes to the sequels: on a
  Quest streamed over Link or Steam Link the mod notices when the headset has dropped to half its rate with the
  game easily fast enough, and asks the headset's runtime to refresh its rate (at most three tries a level). Nothing changes
  on other headsets.
- **Recenter with the right stick on Mass Effect 2 and 3 (double-click it), as in Mass Effect 1.** The sequels' recenter needed
  the menu button with the left grip, which a Quest over Link may not give the game.
- **Fixed: MEVR Setup's Launch waiting a minute and then saying Steam isn't running, while Steam was running.** Steam leaves its
  old process number in the registry when it doesn't close cleanly; Setup now looks for Steam itself.
- **Climb ME3's ladders by grabbing them (Mass Effect 3).** Reach out and close your hand on a rung or a rail: a short dip to
  black takes you to the other end, the game's own climb running fast underneath, so its doors and triggers still fire. From the
  top, grab the ladder's head or its rails just above the landing. Walking into a ladder no longer climbs it by accident in VR.
  `[Traversal] climb = ride` lets you watch the game's climb at its own pace instead, `use` keeps the game's own start, and
  `paced` (experimental) climbs at the speed you pull yourself up.
- **Mass Effect 1's climbs and drops keep your view steady.** Climbing onto a ledge or dropping off one with A (Feros, the
  uncharted worlds, the finale) now holds your floor and body through the move, and a small "Climb up" or "Drop down" label
  shows where A will do it.
- **Fixed: Shepard's wrist wrung thin when you turned your palms up (all three games).** Turning your wrist, the whole turn
  happened at his wrist joint, and the skin there twisted down to a point like a sweet wrapper. Now his forearm turns along its
  length with your hand, as a real forearm does, and the wrist keeps its shape palms up, palms down and anywhere between. Your
  hands, the gun and the fingers are where they were. `[Hands] forearmTwist = 0` brings the old wrist back.
- **Fixed: the cover tutorials held you on Lazarus Station (Mass Effect 2, and ME3's scripts of the same kind).** VR never
  snaps you into the game's cover, and some missions wait until you're "in cover" before they go on: ME2's first mission
  stopped at "press A to take cover". Now taking cover with your body counts for them: stand within about a metre of the
  cover, behind it, and crouch if it's low (a real crouch, or the left stick click). Your real steps and leans count, not
  only where the stick has put Shepard. `[Cover] scripted = 0` gives the scripts the game's own answer again. **The cover
  tutorials themselves are skipped**: the steps that wait for you to take cover (and move along it) go on at once, since VR
  cover is just your body behind something; `[Cover] scriptedTutorials = body` makes them wait for your body instead.
- **The game's power wheel stays up after a right stick click.** Click the right stick once (or hold it) and the wheel with your
  squad's powers opens and stays open while you steer it with the stick; click again to close it. A double click is still the
  recenter.
- **Voice orders: "use your powers" works.** "Jacob, use your biotics" (or "your powers", "abilities") has him use one of his
  own powers, the first one ready; and a power or attack order with no target named, aimed at or looked at goes to the nearest
  enemy instead of being refused.
- **B and Y swapped on foot, every game.** B (the gun hand) reloads the gun in your hand on Mass Effect 2 and 3 (the game's own
  reload; their X is the hand power wheel) and is the medi-gel on Mass Effect 1; a full magazine or no clips buzzes your right
  hand. Y (the left hand) is squad placement now: hold it and throw the arc from your left hand, double-tap it to call the squad
  back. Y keeps its own meaning off foot (getting off a mounted gun or out of an Atlas in Mass Effect 3). `[Reload] bButton = 0`
  turns the reload off. The reload was checked by script on Mass Effect 2; the swap itself not yet in a headset.
- **Mass Effect 2 and 3: an empty gun reloads itself as soon as it's in your hand.** VR has no reload button, and the game
  reloaded an empty gun only when you pulled its trigger, so ME2's first mission seemed to stop at "press X to reload" after
  you picked up the first thermal clips. Now drawing the empty pistol reloads it, and a gun you shoot empty reloads without
  another pull. `[Reload] onEmpty = 0` keeps the game's own behaviour. Checked by script on Mass Effect 2's first mission,
  not yet in a headset.
- **Fixed: your real crouch stopped counting after a few steps with the stick (all three games).** Crouched with the weapon
  away, Mass Effect 1 and 2 stand Shepard up to walk; after two or three short pushes of the stick the mod took that for the
  game insisting and stopped crouching him again, so at a crate he stood while you crouched. Now he crouches again as soon as
  you stop and let go of the stick, however often you push it.
- **Fixed: stepping toward cover while you crouch counts as a crouch (all three games).** A squat taken with a step forward
  was read as leaning toward someone, and Shepard stayed standing. A lean is never deeper than your own (calibrated) crouch now:
  go that low and it's a crouch, wherever your head went.
- **Fixed: crouching behind low cover protects you in Mass Effect 3 too.** ME3 only crouches Shepard's body in its own cover,
  so a crouch with the left stick click or your knees was judged from his standing head and every low wall left you in the open.
  VR cover now judges a crouched ME3 Shepard from the head of the game's own low-cover pose.
- **Shepard is your size straight away after a load or a cutscene (all three games).** Coming back to first person, the body used
  to start at the game's size and grow to yours over about a second, with your eyes above his collar meanwhile; now it's your
  size from the first frame.
- **No jump of the body or hands while you turn on the spot (all three games).** Turning with the right stick while standing,
  Shepard's body no longer swings to the other side once you've turned half a circle from where he faced: it goes on turning
  with you, and your arms and hands stay steady through the whole turn.
- **Fixed: tapping your wrist didn't open the omni-tool menu (Mass Effect 3).** In ME3 the tap's target and your fingertip
  were placed at the controllers, not on Shepard's arm and finger as you see them, so a tap on his wrist stopped a few
  centimetres short of counting. The target now sits on his drawn forearm and the tap is his drawn index fingertip, as in
  ME1 and ME2, and a drawn gun keeps the tap off as there (holster first). Fixed with it: a game screen opened with the
  controller's menu button (the Mission Computer, Save, the War Terminal) stood on your wrist in front of a flat, still copy
  of the same menu; the world now stays around you in VR while the screen is up.
- **No flinch when you're hit (all three games).** In VR first person, Shepard's hit reaction no longer plays on your
  body: the gun stays at your eye and the view stays still when you're shot. Knockdowns, damage and shields are the game's as
  before; a short buzz in both hands tells you that you were hit. `[Body] hitReactions = 1` brings the game's flinch back,
  `[Body] hitHaptic = 0` turns the buzz off.
- **Throw your biotics like a ball (all three games).** You can let go of the left trigger partway through a biotic motion,
  the way you let go of a ball: if you held it as the motion began and let go no more than a quarter of a second before the
  motion counts, the power still casts. The same goes for a fist you open as you punch. `[PowerWheel] bioticFocusGraceS = 0`
  brings back holding the trigger through the whole motion.
- **Every biotic gesture has its own feel (all three games).** Your left hand feels a biotic before it casts: a hum builds as
  your motion closes in on a gesture, each gesture snaps in its own rhythm as it casts, and a thump follows when the power
  leaves your hand. A push hums smoothly, a pull tugs, a slam trembles, and fist gestures feel heavier and lower than
  open-hand ones. Pulling the trigger clicks, and closing your fist clicks harder. The hum only plays when the power is ready
  and has a target, so it means the cast will happen. `[PowerWheel] bioticHaptics = 0` brings back the old ticks.
- **Fixed: drawing your fist back before a biotic punch could stop the punch (all three games).** Pulling your fist back
  counted as the fist pull gesture even with no power on it, and the punch right after was held back as the arm's return. A
  gesture with no power now gets its "Nothing assigned" buzz and holds nothing back. And Mass Effect 2 and 3's Biotic Charge
  only goes at an enemy: with none in sight it says "No target" instead of doing nothing.
- **Quick grabs at your holsters draw the gun (all three games).** A grab that misses the holster by a moment still
  draws: squeezing the grip just after your hand left it, or a moment before your hand got there. `[Holsters]
  grabBufferS = 0` turns it off.
- **Fixed: a grab right after casting a power with your weapon away drew nothing (Mass Effect 1).** The controller buzzed
  as if the gun came out, but the game kept you busy for 3 seconds after any power cast with your weapon away, waiting for
  a casting animation that never plays without a gun. That wait is gone: you can draw about half a second after the cast. If
  the game is still busy when you grab, the gun comes out as soon as it can while you hold the grip; the click in your hand
  comes with the gun, and if it never comes you feel the refusal buzz instead.
- **The gun toss is gone (all three games).** Letting go of your gun away from a holster no longer throws it or flips it:
  it goes back to its holster as it did before 0.4.1, however fast your hand moves. `[GunToss]` in the settings file does
  nothing now.
- **No more cross-eyed flash after flat screens (Mass Effect 1).** Coming back to the world from a flat screen (the galaxy
  map's travel movie, a menu, a flat cutscene), the first frames showed the screen's last picture as a 3D world with the
  eyes pushed apart. Those frames are now black, under the usual fade.
- **Shorter hitches after menus, maps and cutscenes (Mass Effect 1).** Returning to gameplay no longer re-sends the shadow
  settings when the game hasn't turned shadows back on; each of those cost the game a tenth to half a second.

## 0.4.1 (2026-11-25)

- **Barrier by gesture no longer gets in the way of your other biotics (all three games).** Barrier now comes only from the
  grip alone: squeeze it with your hand resting on your chest and hold it a moment, with the left trigger off. A push or a
  punch you start from your chest stays a push or a punch, even if you squeeze the grip a moment before the trigger. The chest's
  marker and its tick in your hand show only when Barrier is on offer, not while you hold the trigger. A Barrier no longer
  holds back the push that follows it.
- **Your powers go for the enemy you're shooting (all three games).** With a gun in one hand and a power in the other, a cast
  (a push, or any biotic gesture) now takes the enemy your gun is aimed at, unless your other hand points at a different one. With
  no gun aimed, a nearby enemy a little off your line now beats a far one straight ahead. The marker shows which before you cast.
  `[PowerWheel] lockGunDeg = 0` turns the gun's part off.
- **Biotic gestures follow your motion's main direction (all three games).** A punch that rises or falls on its way is a
  punch: on Mass Effect 1 it no longer comes out as Stasis (the fist lift) or as nothing (the fist slam). A lift or a slam,
  with an open hand or a fist, counts only when your hand goes up or down more than it moves forward.
- **Your gun no longer goes through people and walls (all three games).** Push the muzzle into a wall, a crate or someone's
  chest and the gun stops at the surface and slides along it while your hand goes on, with a buzz, like your empty hand does
  with people. Your shots leave the gun where you see it. Your other hand rests on the barrel instead of passing through it,
  and still takes the foregrip when you squeeze. `[HandContact] gun = 0` (or `walls = 0`, `otherHand = 0`) turns it off.
- **Hold your gun in either hand (all three games).** With your weapon away, squeeze the left grip at a holster to draw with
  your left hand. To swap hands, hold the gun with both hands and let go with the one holding it: the other keeps it. While
  your left hand holds the gun the controls mirror: the left trigger fires, X uses, Y sends the squad, the right trigger is
  the squad's weapon wheel and the biotics' focus, A opens the power wheel at your right hand, and the grenades and the voice
  radio move to the right hand; walking and turning stay on their sticks. Holster the gun and everything is as before.
  `[Controls] eitherHand = 0` keeps the gun in your right hand.
- **Toss, flip and catch your gun (all three games).** Let go of the gun with a throw or a flick of the wrist and it flies,
  spins and bounces; squeeze either grip as it comes to your hand to catch it (the hand that catches it holds the gun from then
  on), or pick it up from where it fell. Nothing fires while it's out of your hand. Left lying, it goes back to its holster
  after 4 seconds or once you walk 2 m away. A gentle let-go puts the gun back in its holster as before. `[GunToss] on = 0`
  turns it off.
- **Fixed: Thespian mode's switch in the menu jumped back to off.** Turning on Speak Shepard's lines on the Voice page turned
  the mode on but showed the switch off again a moment later. The menu now shows every setting as the game uses it.
- **Biotics you see leave your hand (all three games).** When you cast Throw, a bolt of biotic light gathers in your left palm
  and flies to the target. `[Vfx] boltPowers = throw, pull, warp` gives Pull, Warp, Lift, Lash, Flare and Singularity theirs too,
  each in its own colours (Pull's and Lift's ribbon stays on the target while it floats). On Mass Effect 2 the game's own
  projectile now starts from your left hand, not from Shepard's body. `[Vfx] bolt = 0` turns it off.
- **Biotics curve round cover (all three games).** Throw, Pull, Warp and the other aimed biotics now find their own way to an
  enemy behind cover: round the side, over the top or hooking in behind it, the gentlest way the level leaves. On Mass Effect 2
  and 3 the game's own projectile flies that way too, so it hits. An enemy you had locked stays locked for 3 seconds after ducking
  out of sight, and a push with nothing locked now goes for the enemy nearest your hand's line (within 25 degrees) instead of
  being refused. `[PowerWheel] arc = 0` and `seekDeg = 0` give the games' straight lines back.
- **One aiming rule for every power, and you see the target before you push (all three games).** Every aimed power goes to the
  enemy you have locked; else to the enemy nearest your hand's line (within 25 degrees), even one behind cover; only when no
  enemy is there does a power that can land on a spot (Singularity, Stasis, all of Mass Effect 3's aimed powers) go where your
  hand points, and a power that needs an enemy is refused with a buzz. The marker always sits on what your push will hit: solid
  brackets on an enemy you can see, broken brackets with an arch over them on one behind cover, a dashed ring on a spot. To put
  an area power on empty ground, point away from enemies. (Before, the same aim could hit the wall on Mass Effect 3 and the enemy
  on Mass Effect 2, and an enemy behind cover had no marker until you pushed.)
- **A streamer desktop for recording and streaming (all three games).** Display > Streamer desktop turns the game's window on your PC
  into a steady 16:9 picture of what you see in the headset, as wide as your headset's field of view (or 100, 90 or 85 degrees),
  with your hands, the gun, the HUD, the omni-tool's screens and the other things around you in VR drawn where you see them,
  shown at about 60 frames a second. Capture the window with OBS (Game Capture) or any recorder. Cutscenes and conversations on
  the cinema screen show the game's own camera. It renders the game a third time: on ME1 and ME2 the headset keeps its frame
  rate, on ME3 it drops to about 75 fps while it is on (ME3 renders the picture 30 times a second). Off by default.
- **Biotics by gesture (all three games).** The power wheel at your left hand has a Biotics tile. Equip it and cast your
  biotics with your left hand, no tile to pick: hold the left trigger (your hand off the gun) and raise a low, palm-up hand fast
  to lift, push toward an enemy to throw, reach out and yank your hand back to pull, or bring a high, palm-down hand down fast to
  slam; make a fist as well (the grip) and the same four motions cast a second set (Warp, Stasis, Biotic Charge, Reave, Nova,
  Shockwave... by game and class); without the trigger, put your hand on your chest and squeeze the grip for a barrier. Which power each gesture casts depends on the game (Mass
  Effect 1: Lift, Throw, Singularity on the pull, Barrier; Mass Effect 2 and 3: Singularity on the lift, Throw, Pull, Slam,
  Barrier) and can be changed in `[PowerWheel]`. A card shows the gestures when you equip it, and the controller guide in the
  menu lists them. With the hand on the gun's foregrip the left trigger still opens the weapon wheel. Biotics no gesture casts
  keep their own tiles. `[PowerWheel] biotics = 0` brings the separate tiles back.
- **Less shimmer on textures and thin edges (all three games).** The upscale that brings the game's picture up to your headset's
  size now sharpens at 0.5 instead of 0.9: about half the crawling pixels when you move your head, a little softer when you stand
  still. Advanced > Performance has the FSR sharpness slider and a new FSR denoise switch (sharpens less where textures are busy)
  to set your own; a value you set before is kept.
- **Footage from far away plays like a transmission (all three games).** When a cutscene on the 3D cinema screen shows a place
  far from you and Shepard (a flyby, a ship's escape, the ending's bridge shots), the screen shows each of the game's frames
  twice, at half the game's rate, while your headset, the screen and the room around it keep their full rate. Everything else on
  the screen plays as before. `[Cinematics] remoteRate = full` turns it off.
- **No more trips into the clouds (first-person scenes, experimental; Mass Effect 1).** In the comm room's transmission from Eden
  Prime and in Ashley's introduction your view no longer flies off into the sky with Shepard, where the cutscene parks him while it
  films somewhere else: you stay where you stand.
- **Shots of somewhere you can't be play on the 3D cinema screen (first-person scenes, experimental; all three games).** When a
  cutscene in a first-person scene films a place far from you and Shepard (Ashley's fight seen from down the hill, a flyby), it
  plays on the 3D screen in front of you, and you are back in first person where you stood for what follows. The comm room's
  transmission from Eden Prime is filmed in the comm room itself (the footage plays on the room's own screens), so you watch it
  standing there, with no second Shepard in the room and no two-minute pause.
- **Conversations gather into a group where everyone sees everyone (first-person scenes, experimental; all three games).**
  Instead of standing in a line (your squad beside or behind you, someone behind the person you talk to), the people of a
  conversation and your squad walk to places round you and the one you talk to: a triangle for three, a square for four, a ring for
  more. You are never moved; whoever already stands where everyone can see everyone stays put.
- **Conversations cluster round whoever speaks (first-person scenes, experimental; all three games).** The shape follows the
  number of people: two face to face, a triangle, a square, and for five or six two short rows facing each other across the
  middle. Whoever has the most to say stands across from you, nobody stands between you and someone speaking, and people who
  aren't talking (your squad among them) stand a little behind the gaps.
- **Groups a scene arranges on purpose stay as they are (first-person scenes, experimental; all three games).** An audience before
  a speaker (Kirrahe's men, Anderson's crew at the drop) or a rank facing the same way (the Council) keeps every place and facing.
  People who stand facing you, such as Tali's quarians at Freedom's Progress, keep their places and keep facing you.

- **Steadier hands while you walk (all three games).** Shepard's hands no longer jump off your controllers for a frame each time
  the walk changes direction: they were drawn where they belonged a frame earlier, carried round by his body's turn (up to 3-5 cm,
  more at lower frame rates), and briefly off after he stepped up a ledge. Walking straight they were already exact.
- **A seat is a place (first-person scenes, all three games; experimental on ME1).** When a scene sits Shepard down, your view no
  longer rides his sitting-down animation: it stays put while he sits, then moves once to his seat under a short fade, at your
  own seated eye height. You sit as you do in the Mako: Shepard's hips are on the seat right under your head (the seat's place and
  height are the game's, his sitting pose is not), his legs reach the floor, his spine, head and arms follow yours, and leaning
  moves him with you.
  Getting up works the same way back.
- **Vaulting keeps your body (ME2).** Through a vault Shepard's body stays your still body under the level view, its legs tucking
  up over the obstacle, instead of playing the game's vault animation; the game still moves you over and ends the vault itself.
- **Stepping legs, an option to compare (all three games, off by default: `[Body] baseMovingLegs = steps`).** Instead of the
  game's walking animation, Shepard's feet stay planted where they land and step when his body has moved far enough from them,
  whether you walk with the stick or take a real step in the room: regular, alternating steps at your walking speed, a shuffle
  when you turn on the spot, the feet never crossing, each placed on the floor under it. The default is still the game's walk.
- **Shepard's body holds still under you (all three games, `[Body] basePose`).** In first person his body no longer plays the
  game's idle sway, fidgets, the run's bob, the combat stance or the bends of drawing, firing and casting: it takes a still
  standing pose of its own (learned once from the game's idle, standing still with the weapon away; with a weapon drawn, the grip
  learned for that weapon), and only your head and your controllers move it. While you walk with the stick his legs still play the
  game's walk. Without tracked controllers his arms hang at his sides.
- **Your body is yours in first person, more of the time.** Shepard's chest and neck no longer turn toward whoever the game has
  him look at while you stand in first person (all three games). In first-person scenes (experimental) his legs stand under you
  instead of playing the scene's animation, including Mass Effect 1's scripted walks once the view is back with him, and on Mass
  Effect 2 and 3 his arms are your controllers' while a scene plays (no more of his own drinking arms at the bar) and his body stays
  under you however far the scene leans him (Kasumi's bar showed his back in front of you). On Mass Effect 2 and 3 his legs no
  longer play the little start and stop steps when you push or let go of the stick.
- **Knocked down, you don't watch your own body fall.** When the game knocks Shepard down, ragdolls him, staggers him or an
  enemy grabs him on foot, a short fade to black hides his body and both controllers buzz; once he is up, another short fade
  shows it again. The view itself still follows the game's (all three games).
- **Mass Effect 3: A no longer rolls you on foot.** As with cover, the game's roll and evade on A are off in VR, so A is the use
  and nothing else.
- **First-person scenes (experimental): scenes where someone else acts on Shepard play on the cinema screen.** A kiss, a hug, a
  punch, a grab or a fall can't be your own movement, so those conversations and cutscenes (found by rule from the games' data:
  15 conversations and 4 cutscenes on Mass Effect 1, 65 and 17 on Mass Effect 2, 122 and 61 on Mass Effect 3) go to the 3D
  screen as the others without a place for you do.
- **First-person scenes (experimental): take the drink yourself.** At Purgatory's bar on Mass Effect 3 the scene waits with the
  glass standing on the bar as near to you as the bar allows: squeeze a grip with your hand at the glass to pick it up, bring it to
  your lips tipped toward you and hold it there a moment, then put it down on the bar. The scene then ends at once: Shepard never
  plays his own drinking animation in first person. B, or 20 s without picking up the glass, ends the scene at once too (the game
  still counts that drink). Kasumi's bar on Mass Effect 2 uses the same rules; there the glass stays where it stands.
- **First-person scenes (experimental): passing out takes you with Shepard.** When a script's black screen moves him (Purgatory's
  fourth drink walks him to a booth), your view goes with him instead of staying at the bar.
- **First-person scenes (experimental): Shepard drinks to your mouth.** In a scene where your head drives Shepard's (a drink at
  a bar), his arms still play the scene: he picks up the glass and brings it to his mouth, which is now at your eyes (Purgatory's
  bar on Mass Effect 3, Kasumi's bar on Mass Effect 2). Before, the glass went to where the animation had leaned his head, a
  metre in front of you.

## 0.4.0 (2026-11-20)

- **Mass Effect 2 and 3, as an alpha.** MEVR Setup now offers all three games: pick one at the top of its window, then
  Install and Launch it. Both sequels run Halcyon's renderer for that game in life-size stereo with Mass Effect 1's systems:
  Shepard's body and arms on your controllers, hand aim, body holsters (only a holster draws), sights and scopes, the gun
  kick, physical crouch and cover, the melee gesture, the power wheel at your left hand, the squad placed with the B arc,
  our menu and the omni-tool rail, the galaxy map, and conversations and cutscenes on the 3D cinema screen (first person
  as an experimental choice). Mass Effect 2 also vaults with a double A. They have been played far less than Mass Effect 1,
  mostly on a simulated headset, and some things aren't there yet: the Hammerhead's controls and cockpit, Mass Effect 2's
  hacking in your hands, the thermal-clip reload by hand, placed sound; Setup doesn't install voice orders, 3D audio or
  texture packs for them yet. Mass Effect 3 has seen the least play, combat most of all.
- **Launch starts Mass Effect 2 and 3 straight away too.** Our loader in the Legendary Edition launcher now starts the
  game Launch asks for, not only Mass Effect 1, so there's no game picker in between.
- **Hair and body physics.** The people near you move as they should: Miranda's hair swings with her head and steps
  (Mass Effect 2 and 3), and every woman's body in the trilogy moves with her steps, turns and jumps: in a bodysuit, casual
  clothes or underwear fully, in armour a quarter as much (Samara half, Kasumi a quarter, EDI not at all). Your hands push
  hair aside. In the clubs (Chora's Den, Afterlife, the Citadel's) the women move twice as much and each dancer has a
  fuller figure of her own, the same every visit; skirts and dresses hang naturally over the shape. Shepard herself isn't
  changed. The rigged bodies are made from your own game files when you install (nothing of the game is in the download).
  Display > Characters in the VR menu turns the physics, the body physics or the clubs' boost off.
- **MEVR Setup builds the moving bodies and hair from your own game files.** After installing the mod for a game, Setup adds
  soft-tissue bones to every woman's body and hair chains to Miranda's hair, built on your PC from that game's own files
  (nothing of the game is in the download), in the background at low priority: about a minute or two per game. The Install
  page can leave it out, Optional content builds them again or takes them out, Repair puts them back after Steam's "verify
  files", and Uninstall removes them. If the build can't run, the install still finishes and the mod runs without them.
- **Mako: your head aims the turret in the cockpit.** Both hands drive, so riding in the cockpit the cannon and machine gun
  fire where you look (the reticle sits in the middle of your view); the stick's trigger and A still fire them. The toggle
  nearest you on the stick's base is the **auto-turret switch**: flip it with a fingertip and your squadmate aims and fires
  instead, its light turns blue; flip it back to aim with your head again. Outside the cockpit the right controller aims as
  before. `[Mako] headAim = 0` keeps hand aim in the cockpit; `autoTurret = 1` starts with the switch on.
- **Your squad moves only when you place it.** A squeeze of the left grip no longer sends the squad somewhere (it did on
  every game when nothing else took the squeeze, and on ME2 it kept happening in fights): place them with the right hand's
  B arc, or by voice.
- **First-person scenes (experimental): your head drives Shepard's.** When a scene's animation moves Shepard's head away from
  you while he stands where you are (a drink at Purgatory's bar leaned him a metre onto it, so you saw his back), his body stays
  under you as on foot: his head where yours is, his body leaning with you, the glass still in his hand. Where his body can't
  reach that far it is hidden until it can. On all three games.
- **First-person conversations on Mass Effect 2 and 3 (experimental): whole subtitles, the right eyes after a cut.** A long
  line's subtitle under the speaker is whole on Mass Effect 3 (its first and last words stayed on the panel). A conversation that
  opens somewhere else puts your eyes at Shepard's head once his body has arrived there (on Mass Effect 3 they could open 4 m
  behind it). Someone who walks up to the conversation and stops a little short still turns to face you. (Mass Effect 3 shows a
  conversation's lines only with its subtitle option on, as without VR.)
- **First-person conversations on Mass Effect 2 and 3 (experimental): the circle, the squad, subtitles and the wheel as on
  Mass Effect 1.** Whoever is about to speak with you and stands too far walks up into a loose circle around you (the one you
  came to talk to stays put, people who can't walk or sit take part where they are, Mass Effect 3's hub characters keep their
  places); your squad gathers beside you, a little behind. The speaker's line shows under their face and the dialogue wheel
  in front of you where it opens, instead of both on one panel. A small ring on the floor marks a place a scene waits for you
  at. On all three games, when a conversation ends you keep looking where you looked (Mass Effect 1 turned the view to Shepard's
  old facing after a conversation that had turned you).
- **First-person conversations on Mass Effect 2 and 3 (experimental): scenes with nobody to see go to the 3D screen.** A
  conversation whose other people are all hidden when it opens (Khalisah's interview on the Citadel, a voice from off screen)
  plays on the 3D cinema screen, as do Mass Effect 1's scenes where Shepard is hidden or far from whoever he talks to. On Mass
  Effect 2 and 3 the mod no longer changes graphics settings while a loading screen is up (one such change left a Citadel
  rapid-transit ride on its loading picture).
- **First-person conversations on Mass Effect 2 and 3 (experimental): more of Mass Effect 1's rules.** People who look at
  Shepard look at your eyes when you step or lean away from where his body stands; your view sits down with Shepard when a
  scene seats him and the stick doesn't walk then; a cutscene that walks Shepard with someone beside him waits for you if you
  fall behind; on Mass Effect 3 your eyes start a conversation where they were on foot (not 30 cm lower), and the hub's
  characters count as the scene's people. When a conversation ends you keep looking where you looked (the view no longer
  turns to Shepard's own facing). A small ring on the floor shows where the game's fade to black wanted Shepard when you are
  not moved there.
- **People leave first-person conversations on Mass Effect 2 and 3 too (experimental).**
  The same rule as Mass Effect 1's below: in the first-person conversation mode, someone the game takes away at a scene's end
  while you can see them walks away first and is gone once out of your sight, when you look away, or under a short fade. On
  Mass Effect 2 they take the game's own path out of the room (Tali and Prazza after you meet her on Freedom's Progress leave
  through the room within a few seconds, no fade). On Mass Effect 3 the Citadel's people can't walk (the game has no AI for
  them), so they go when you look away or under a short fade; your squadmates there go as the game has them go. Same settings
  (`[Cinematics] worldExit`).
- **A floor marker where a scripted walk ends (first-person conversations, experimental).** When a scene walks Shepard
  somewhere while you stay where you stood (the walk with Anderson to the council), a small pale ring on the floor shows where
  his walk ends, and fades once you stand in it. Nothing pauses or walks you there.
- **People leave a first-person conversation instead of vanishing (Mass Effect 1, experimental).** In the first-person
  conversation mode, when the game takes someone away at a scene's end while you can see them (Udina after the council
  hearing's aftermath), they now walk away with the game's own walk first and are gone once out of your sight; with nowhere
  to walk to they go when you look away, or after a few seconds under a short fade. Squadmates and
  anyone the next scene needs stay as before, and the story is unchanged. `[Cinematics] worldExit = hold` keeps people where
  they stand until you look away; `off` lets them vanish as before.
- **First-person conversations on ME2 and ME3: your eyes where you left them (experimental).** A conversation shown in the
  world keeps your view where it was on foot, never turned at its start, and at your own height over Shepard's floor. A lift
  or shuttle carries you with Shepard instead of leaving you where the ride began, and when the game fades to black to move
  Shepard, you move with him.
- **First-person conversations on ME2 (experimental).** Comfort > Conversations now offers First person on Mass Effect 2 and
  3, as on Mass Effect 1: you stand where you engaged the conversation, in stereo, with your own body; the left stick walks
  while the dialogue wheel is down and chooses a reply when it is up, the right stick turns you, and the scene's near plane no
  longer cuts away the floor or your arms. The 3D
  cinema screen stays the default. Walking scenes such as Tali's meeting play their cutscene around you in first person too:
  you stay where you stood while the scene walks on, and join Shepard (a short fade from black) when the conversation begins.
  Conversations with no place for you (a radio call, the Illusive Man's holo calls, a squadmate's comment over the comm) stay
  on the 3D screen.
- **A stick-click crouch while you stand keeps your hands on your controllers.** In all three games, when the left stick
  click crouches Shepard while you stay standing, his body now rises to your view, his legs straightening, so his hands reach
  your controllers; before, it stayed more than half a metre under you and his arms fell short. The game still has him
  crouched, and cover still counts from his crouched head. A settings file that says `crouchBodyUp = 0` under `[Hands]` (the
  old default) moves to 1 once; set it to 0 again to keep the old look.
- **Crouching behind low cover protects you, seated players too.** In all three games, while Shepard is crouched (by your
  own crouch, or by the left stick click, the way seated players crouch), the cover rule judges from Shepard's crouched head
  instead of your real eyes: behind a low wall you count as in cover even when your real eyes stay above it. Standing,
  nothing changes.
- **Vaulting works from where you stand** (Mass Effect 2). The game lets Shepard vault only from about half a metre in
  front of the obstacle, facing it squarely, so a double A at a barrier often did nothing. Now a double A within about
  1.5 m of something you can vault, roughly facing it, walks Shepard up to it and vaults; push your own stick to stop him.
  A small "Vault" label over the obstacle shows where a double A will work (`cue = 0` under `[Traversal]` hides it,
  `stepTo = 0` keeps the old reach).
- **Reloading the same save again and again no longer crashes the game.** On Mass Effect 2 the third load of the save you
  were playing (after a death, say) could crash: the mod put a camera setting back into memory the game had already handed
  to something else. Fixed for all three games.
- **A save written with your gun out starts with the gun in its holster** (Mass Effect 2). It used to stay in Shepard's
  hand with your hand open; as with every other gun the game draws by itself, it goes back, and you draw from a holster.
- **The left trigger always opens the game's own weapon wheel.** On Mass Effect 2 and 3 a pull with your left hand open
  brought up a menu of our own for the squad's weapons, and with both hands on the gun the game's wheel. That menu is
  gone: on all three games the trigger opens the game's weapon wheel at your left hand, whatever your left hand is doing.
  On Mass Effect 1 nothing changes (the game's wheel at once, point at a squadmate to pick them). A settings file that
  chose our menu (`style = custom` under `[Squad]`) is switched to the game's wheel by itself.
- **Your hands stop at other people.** In all three games Shepard's hand no longer passes through a squadmate, an NPC or an
  enemy: it stops at their body and slides along it while your controller goes on, and the controller buzzes on contact
  (`[HandContact]` in the mod's ini; `on = 0` turns it off). Nobody is pushed.
- **The shoulder lock takes both hands.** A gun at your shoulder snaps the sight on only with both hands on a two-handed
  gun (an assault rifle, a shotgun or a sniper rifle); held one-handed it no longer locks in.
- **No more pull toward cover when you crouch.** In all three games, crouching behind something (or standing up again) could
  make Shepard's body snap half a metre to where the game had him and back, which felt like being pulled into cover: the
  body now stays under you through the crouch, and your hands stay on your controllers.
- **Running no longer drops the body.** In and right after a run (most of all when backing up on ME2), Shepard's body could
  sink 12-18 cm with bent knees while you stood straight; it now goes down only as far as your own head does.
- **One set of settings for all three games.** What you change in our menu in ME1, ME2 or ME3 now applies to the other two
  as well. The settings live in `%LOCALAPPDATA%\MEVR\settings.ini` (next to your calibration); the first start after the
  update makes it from your ME1 settings and adds what only ME2's or ME3's had. Where a game had a different value of its
  own, that game keeps it until you change it in the menu once (the game's log lists each one). A few things stay per game
  by design: the render size and performance settings, debugging switches and paths. The old `ASI\LE1MEVR.ini`,
  `LE2MEVR.ini` and `LE3MEVR.ini` stay for an older version; a value you edit there by hand applies to that game only.
- **Shadows stay off in all three games.** Cinematics, conversations and menus turned the shadows back on (on ME2 since
  today's motion-blur fix), and they differ between the eyes in VR; they now go off again every time you're back in the
  game, and Shepard's and the characters' shadows are off on ME1 too.
- **ME2: walking starts at once.** After a turn, Shepard's first steps came about a third of a second late (his start
  animation moved him), and a stop slid him on; now he runs where the stick points at once and stops at once, as on ME3
  and ME1. Headset verification pending.
- **The crouch follows you.** When the game stands Shepard up while you are crouched (ME2 does when you walk with the weapon
  away) or crouches him while you stand, he goes back to your posture as soon as the game allows; the left stick click is still
  yours to change it until your next real crouch or stand. To keep the game's changes, set `crouchFollow = 0` under `[Hands]`.
- **ME2 and ME3: the left stick click crouches**, as on ME1. It no longer opens the area map or the objective radar on foot
  (the map stays on the omni-tool's Map entry). To give the click back to the game, set `crouchClick = 0` under `[Hands]` in
  `ASI\LE2MEVR.ini` or `LE3MEVR.ini`.
- **ME2: a gun you let go in a fight goes back.** In a firefight the game refused to holster, so a weapon let go stayed in
  your hand; now it goes back as anywhere else (after a reload or a power if one is running). And when the game itself
  pulls your gun out (closing the power or weapon wheel, the start of a fight), it goes back to its holster at once: only a
  grab at a holster draws, except the draw a power needs. To keep the game's refusal in fights, set `combatHolster = 0`
  under `[Holsters]` in `ASI\LE2MEVR.ini`. Game and headset verification pending.
- **ME2: the barriers you must vault can be vaulted.** Double A at a low wall now vaults with your gun holstered and counts
  the way you look, not the way Shepard's legs last walked, so a barrier the mission makes you vault (one at Freedom's
  Progress stopped it) can be crossed. `holstered = 0` and `facing = pawn` under `[Traversal]` give the old rules. Game and
  headset verification pending.
- **ME2 and ME3: ducking behind a barrier protects you from shooters above it.** As the game's own cover does, a crate or
  wall at your eyes' height between you and the shooter now counts, even when a drone hovers higher; your eyes must still be
  below its top. `judge = line` under `[Cover]` in `ASI\LE2MEVR.ini` (or `LE3MEVR.ini`) gives the old rule. Game and headset
  verification pending.
- **Reaching toward someone no longer crouches you.** With a shallow calibrated crouch a lean of 15 cm was enough to crouch
  Shepard; now your eyes must be at least 25 cm under your standing height (your calibrated crouch still counts), and a drop
  that takes your head forward at least as far as down is a lean, not a crouch. Every game; `crouchMinDropM = 0` and
  `crouchLeanRatio = 0` under `[Hands]` bring back the old rule.
- **No more floating at the Council.** After the ride up to the council chamber, Shepard's body (at your size) stood up to
  30 cm above the bridge in first-person conversations, the eyes in its chest or, since the crouch fix, the knees bent with
  the feet in the air. It now stands on the floor it is drawn on in every scene that holds your view.
- **ME2 and ME3: the title and full-screen menus stay where they appear.** They followed your head in small steps as you
  looked left or right; now they stay fixed in the room, as on ME1.
- **Shepard's hands stay on yours.** Holding the controllers upright or turning your wrists in no longer swings his
  hands toward his body: the controller now sits in his closed fist and his wrist behind it, along the forearm. To go
  back to the old placement, set `fistOnGrip = 0` under `[Hands]` in `ASI\LE1MEVR.ini`.
- **See Shepard's hands while you fine-tune them.** With Body & calibration > Advanced calibration open, your hands stay
  visible and follow the controllers (the game runs behind the menu there), so every offset shows its effect at once.
  Adjust live now says why when it can't start.
- **No more looking into your own body when you squat or bend.** Squatting a little, bending to look at the floor or
  kneeling below the game's crouch could put your eyes inside Shepard's collar or chest. His body now goes down with your
  head, his knees bending and his feet staying on the floor, and comes back up when you stand. To turn it off, set
  `crouchBody = 0` under `[Hands]` in `ASI\LE1MEVR.ini`. Headset verification pending.
- **One calibration for the trilogy.** Your body calibration (heights, arms, gun stances, the manual offsets) is now one
  file for Mass Effect 1, 2 and 3, `%LOCALAPPDATA%\MEVR\calibration.ini`: calibrate once in any game and the others use it,
  with no prompt to calibrate again. The first launch after the update takes your existing calibration from the game you
  calibrated in (the newest one per controller type); nothing to do. Uninstall keeps it unless you tick "Also delete the
  mod's diagnostics"; a problem report includes it.
- **More useful startup reports.** Setup distinguishes an installed mod from a headset check. Launch logs record the
  runtime and process startup, and reports can identify an OpenXR instance creation that started without returning.

## 0.3.2 (2026-11-15)

- **First-person conversations (experimental): no more floating at the Council.** With a body scale above 1, opening the
  hearing could put your view about 0.7 m too high, as if you floated above the floor. Your place at a scene's start now
  stands on the floor under Shepard's mark. Headset verification pending.
- **First-person conversations (experimental): you go where the scene goes.** When a conversation opens under the game's
  own fade to black, or the fade moves the person you are talking to, you now move with Shepard to his new place instead
  of being left metres away or held at an invisible edge. Shorter steps are still walked. Headset verification pending.
- **No flash of the 3D screen when the game stalls.** A long frame in a first-person conversation (Virmire, for one)
  could show the cinema screen for a moment; the view now stays in the world through stalls of up to 10 seconds.

## 0.3.1 (2026-11-14)

0.3.0 was tagged but never released: its build drew character shadows in the right eye where the left eye sees them.
Everything below is new since 0.2.0.

- **Character shadows are off in VR for now.** With the faster one-render stereo (the default), the right eye drew
  the shadows of Shepard and other characters where the left eye sees them, so the two eyes disagreed. Until that
  is fixed they are off; the level's own lighting and shadows stay. To bring them back, set
  `LightEnvironmentShadows = True` under `[SystemSettings]` in `ASI\LE1MEVR.ini`. Headset verification pending.
- **Quitting the game no longer crashes.** Every quit, from the menu or by closing the window, ended in a crash in the
  game's own shutdown (no progress was lost), and the next start offered "The game crashed last session". The game now
  closes cleanly, and Windows no longer records a crash for it.
- **First-person conversations (experimental): your body stays with you.** After walking up to the Council with Anderson,
  Shepard's body could stay several metres from you for the whole hearing and the conversations after it. Your body now
  stands where you do in every first-person conversation, and a stick you are still pushing through a fade no longer walks
  you away from your place until you let go of it. Headset verification pending.
- **First-person conversations (experimental): the Council is there when you walk up with Anderson.** Udina and the
  councillors used to appear only when the screen went black at the top of the stairs; they now stand in the chamber as you
  climb, and the hearing starts as before. Saren's transmission still begins with the hearing. Headset verification pending.
- **Walking in VR follows the stick.** On foot you start moving the moment you push (the game held Shepard for about 0.15 s
  while a start animation played) and stop the moment you let go, with no coasting; the game's third-person speed ramp and its
  start, stop and skid steps are replaced in VR. Your speed is in proportion to how far you push: half a push walks, a full
  push runs (the game made anything under 70% a slow walk and anything past it a full run). In first-person conversations and
  scripted walks you walk faster (1.4 m/s), so you keep up with the people you walk with.
- **Thespian mode (experimental, off by default): speak Shepard's lines.** With it on (the menu's Voice page), a
  conversation's replies stand as a script in front of you: read one aloud, or just say its short label, and it is
  taken; the words you have said light up as you go. Shepard's recorded voice is skipped, so the other person answers
  you. No button: the microphone listens only while the replies are up, on your PC, with the same recognizer as the
  squad orders. You need not be word-perfect or finish the line (Relaxed, Performer and Method set how much of it
  counts), and the stick still picks as before. The game's names (Saren, Eden Prime, Benezia...) are listened for
  wherever they stand in a line, and a reply is never taken when the word that tells it from another was only half
  heard: the panel says "Not sure which" and you read it again or say its label. Replies that lead to the same answer
  under different labels show as one row. English game text only. Headset verification pending.
- **No more camera shake in VR.** Firing no longer shakes the world around you, nor do the Mako's jump jets and
  boost; running and sprinting no longer sway your view with Shepard's stride. Both are on the menu's Comfort page
  (Camera shake: Off, Low, Full; Running sway) if you want the game's effects back. Headset verification pending.
- **First-person conversations (experimental): scripted walks wait for you.** When Anderson (or your squad) walks beside
  Shepard and you fall about 3 m behind, the walk and its lines wait until you catch up, instead of the scene going on
  without you. You can also walk the whole way now: the conversation's 4 m boundary no longer stops you a few steps into
  such a walk. And walking during a conversation slides past a squadmate standing close instead of sticking.
- **The 3D cinema screen no longer crosses your eyes.** The dialogue wheel, subtitles and the title's menus used to sit
  deep behind the screen while drawn over faces and shoulders in front of it; they now stand just in front of the
  screen. Over-the-shoulder shots come out of the screen less, and the first frames of a scene and each camera cut no
  longer flash with too much depth.
- **Puzzle instructions back in view.** The Tower of Hanoi puzzle's instructions (and those of the Quasar machines and
  the toxin cure) were pushed off the HUD, out of sight. They now show where the game puts them. Headset verification
  pending.

- **Live controller adjustment.** Under Body & calibration > Advanced calibration, select a hand and choose
  Adjust live. Use the opposite controller's stick to fine-tune its position and angles while viewing the hand
  or held weapon. Trigger gives fine control; Done applies the offsets and Cancel restores the starting values.
  Rounded, translucent orange and cyan controller guides show raw grip positions and forward directions beside
  the corrected hands. Use baseline clears the selected hand's manual offsets to return to guided/runtime alignment.
  Physical-headset verification pending.

- **Clearer guided aiming calibration.** A sightless training pistol provides a visible one-hand reference.
  Rifle calibration keeps the free-moving hand orbs, with instructions to choose your own hand spacing and wrist
  angles so weapons follow your natural pose. The aiming dot appears in the final check. Headset verification pending.

- **Manual calibration.** Body & calibration now offers height offset and separate left/right controller
  position, pitch, yaw and roll adjustments. They save alongside the automatic calibration for each headset/controller
  setup; Reset offsets returns them to zero without erasing the measured calibration. These controls are hidden
  under Advanced calibration until you choose Show. Headset verification pending.

- **3D audio for headphones.** Every sound the game places in the world (gunfire, footsteps, explosions, voices near
  you) now reaches your ears as it would from where it is, including from behind, instead of only being panned left and
  right. It comes from OpenAL Soft, which MEVR Setup installs in the mod's own folder; no game file is changed.
  The menu's new **Sound** page chooses Headphones 3D, Speakers or the game's own sound, and its loudness (both from the
  next start).
- **People talking near you sound from where they stand**, on foot too: a conversation you overhear, people arguing in
  front of you, a squadmate's remark, no longer play inside your head. It can be turned off on the Sound page.
- **Conversations in first person (experimental).** Comfort > Conversations has a fourth choice: you stand where Shepard
  stands, people stay where they are, and you can walk during the conversation. A scene opens without a cut when it is
  where you already stand or a short walk away; leave the stick alone and you are walked there after a few seconds.
  Scenes made for the camera, and scenes Shepard isn't in (a voice far away, out of sight), go to the 3D screen. People no longer swivel on the spot toward whoever speaks:
  whoever speaks to you turns head and shoulders to you, bystanders only glance at the speaker when he is in front of
  them, and a body re-faces only for you, when you stand beside or behind someone who is talking with you. A scene no longer begins
  with a flash of the cinema screen, and a scripted walk (the walk to the Council) plays out whether you walk along or
  stand and watch. Your own body, the floor under you and people standing close no longer vanish from shot to shot.
  Voices come from where people stand when they are near you (within 8 m) and stay with them as you turn your head;
  someone far across a hall, like the Council, still sounds from the middle.
  When a scene moves someone to another spot during a conversation, they now walk there with their own walk (turning,
  stepping, stopping) instead of jumping. A short scripted scene on foot that walks Shepard with its own camera (Chellick
  bumping into you on the Citadel) is seen from your own eyes too, instead of from behind Shepard with black bars, and so is
  a scripted walk that follows a conversation at once (Benezia's entrance on Noveria), instead of the cinema screen.
  Scenes that play out around you as you walk keep their subtitles (when the game's subtitles are on).
  When people are brought round into view at a scene's start, those who talk to each other stand where they can see each
  other. A scripted scene that fades to black before it moves you no longer flashes the cinema screen first, and a cut to
  another place inside one leaves you facing the scene. Riding Eden Prime's tram, you ride along.
  Experimental: off unless you choose it.
- **The Council's hearing stays first person when you walk along with Anderson.** Walking during his walk up the stairs
  could leave the view behind and above Shepard for the whole hearing. You now stay at your own eyes and walk on to the podium.
- **Conversations happen where you start them** (first person, experimental): nothing walks you anywhere, and the person you
  talk to stays where they are. Others who take part walk over to join you, setting off a few lines before they speak; people
  who don't take part, or can't walk (a hologram, someone seated), stay put. You can walk around a little during a conversation
  (more slowly, within a few metres, not while choosing a reply) and turn with the right stick. Staged scenes (the Council,
  Kirrahe's camp on Virmire, now in first person) keep their own places, with a short fade to put you where the scene needs you.
  Nods and gestures play as the game has them.
- **Your squad gathers beside you in conversations** (first person): instead of being moved to the scene's marks next to where
  Shepard's script wanted him, your squadmates stay with you and stroll into a loose formation at your sides, each on their own
  side, facing whoever you talk to. When a scene needs a short fade, they are simply there when it clears. They follow you again
  when the conversation ends, without a word.
- **People look at you** in first-person conversations where the scene keeps Shepard's body on its own mark away from you
  (Girard on the Presidium, Khalisah's interview): their heads used to turn to that empty spot instead of to you.
- **Scenes that rearrange everyone behind a fade** (Kirrahe's speech on Virmire): the others are in their new places when the
  fade clears instead of walking there in front of you, and you are walked the step or two to where the scene wants you, as if
  with your own stick (push it to take over); you are never moved by force.
- **People in first-person conversations look you in the eye in scripted scenes too.** In scenes that open at Shepard's own
  spot (the Council, Kirrahe's camp on Virmire) your eyes were placed a third of a metre behind Shepard's, so everyone talking
  to you looked just past you, at where his hidden head was. Turning with the right stick no longer swings you round a point in
  front of you, and people who join the conversation stand round you, not round a spot half a metre ahead.
- **Long dialogue choices are shown whole** in first-person conversations: the end of a long reply was cut off the wheel and
  floated elsewhere in view.
- **The view stays at your eyes beside walls.** Standing close to a wall, a pillar or someone in front of you could drop the
  view to Shepard's knees, behind his legs (the game's own camera pulling itself in). It now stays where your eyes are.
- **A conversation that ends in a shop no longer flickers** (first person, experimental): talking to a merchant
  such as Opold on Noveria could flash the flat screen for a moment before the shop stood in the room.
- **Hackett's calls at the galaxy map**: the map that opens after a call no longer flashes the flat screen, and the call
  starts where you stand at the console instead of cutting to Shepard 1 m away.
- **First person stays first person after many loads.** Loading saves 16 times without opening the pause menu (say,
  quickloading after deaths) left the view behind Shepard, as the game's own third-person camera, until the pause menu was
  opened. It now stays at your eyes however often you load.

## 0.2.0 (2026-11-09)

- **One VR mode: life-size stereo in first person.** Advanced no longer offers the original MELE-VR renderer's choices
  (Mono and Depth modes, hand-set eye distance, convergence and eye swap, third person, lean, the field of view fill,
  fixed render sizes, the classic menu). An old `MELEVR.ini` that still sets them is ignored at launch, and the game
  log lists what was put back. *Reset VR settings* now returns to these standard settings, not the original mod's.

- **Reachable seated holsters.** Seated play raises and moves the hip grab zones forward over the thighs, with larger
  zones and independently adjustable shoulder/chest reach points. Standing placement is unchanged. The native weapon
  wheel can draw while seated as a button alternative; `[Holsters] seatedWeaponWheel = 0` disables that fallback.

- **Shepard's size is right from the first frame.** The mod remembers Shepard's standing height for each body model, so
  after a load your calibrated size applies at once instead of after standing holstered for a second and a slow resize.

- **Update directly from Setup.** Welcome > Updates can download, verify and install a newer release without opening
  a browser. It waits for the game to close and preserves game settings, VR profiles and calibration. Older installers
  need one manual upgrade to gain this feature.

- **Powers: the target on your gun only when it would work.** Overkill's target shows on the assault rifle only (Marksman
  the pistol, Carnage the shotgun, Assassination the sniper rifle), and no gesture target shows while the power cools down
  or while your left hand holds the gun.
  The power wheel's last tile, **No power**, puts your powers away until you pick one again.

- **Omni-tool:** the rail of the game's screens now stands to the right of a wrist screen, where your right hand reaches
  it, and slides out of the screen's edge after the screen unfolds. While a wrist screen is up, the rail, the screens and
  the hacking puzzle's d-pad answer Shepard's own fingertip. The gauntlet comes on like a light, dim to full.

- **Weapons after a crouch:** with a gun drawn, the weapons no longer stay low after you crouch and stand up again.

- **Galaxy map and landing:** the map stays on the CIC table through travel, movies and radio calls, its planet buttons
  and travel question answer the pointer, and a new planet's party screen opens in the room you land in.

- **Smoother start and play:** the game no longer resets its graphics four times while starting, each a stall; motion
  blur stays off; the right eye keeps the game's anti-aliasing; a first Automatic install starts at a lower resolution.

- **Squad voice orders:** a weapon named with an order is equipped first ("sniper, take the ones on the bridge"), and the
  recognizer's past tenses and fillers ("switched to", "took them out", "yeah") no longer stop an order.

## 0.1.1 (2026-11-07)

- **Seated play.** Choose *I play seated* at the calibration's height or crouch step, or later in *Body & calibration >
  Play position*. Lowering your head never crouches Shepard (the left stick click still does), Shepard keeps his standing
  height with your head movement on top, and the holsters and grenade slot are measured from your head. Saved for each
  controller type.
- **Your height without the crouch-and-recenter trick.** The floor lock is on again: the view sits at your real eye height
  above Shepard's floor, and the omni-tool's screens (Computer and the rest) no longer lift the arms above where they are
  on foot.
- **Arms no longer vanish** when you hold them out and turn with the stick: Shepard's body is no longer culled by a box
  that only covered his torso.
- **Galaxy map:** the system and cluster names sit on their stars and stay there when you move your head (they were
  projected through the headset's wider field of view), they no longer flicker, and leaving the map no longer stutters.
- **Omni-tool:** the rail closes by itself when you load a save, a cutscene or conversation starts, or you get in the Mako.
- **Smoother on Virtual Desktop:** less work on the render thread on a timer (a player saw a judder every 10 seconds),
  and the automatic frame-rate recovery stays off on Virtual Desktop's own runtime.
- **Updating keeps your settings:** installing a new version over an old one no longer resets your render resolution
  and the other game settings.
- **Launch:** if Windows refuses to start Steam (for example Steam set to run as administrator), Setup tries the other ways
  and says what failed; each attempt goes into problem reports. You can always start the game from Steam's library.
- Fixes from a code review: a power push started at your chest now casts once your arm is out; sprinting through a level
  change could touch a destroyed Shepard; the voice talk key survives a recognizer restart and the key picker works with
  the menu open; the controller guide follows your power-wheel settings.

## 0.1.0 (2026-11-07)

- Fixed a Quest over Link dropping to half rate after a level load and staying there: after a load the game rendered both
  eyes in full for about 11 s before going back to one render a frame, which the headset's compositor answered with half
  rate. It now goes back within about half a second. A detector logs the stuck state and asks the runtime to recover.
  The optional full OpenXR frame order (`[Performance] frameLoop = full`) is there for testing.
- Display: SteamVR players can turn motion smoothing off for the Steam version of this game, or return it to SteamVR's global setting, through MEVR Setup. No change until requested.
- Galaxy map: opening it at the CIC's console no longer closes it at once; the game's own projector hologram shows on
  approach, and the open map lies where that hologram is, at 0.7 of its size (`[Galaxy] windowScale`).
- Omni-tool rail openings reserve world UI before the game's opening call, preventing the intervening flat-menu decision.
  Rail Equipment and its related panels use the wrist even when a nearby useable was recently selected; use-opened screens keep their anchors.
- Optional conversation walking prototype: in First person conversations, `worldWalk = 1` requests an AI walk (slide fallback),
  or `2` slides NPCs toward lasting stage marks after a wait. Off by default (`0`); not yet checked in the game.

- Hide the game's centre reticle throughout VR gameplay with the hand reticle on, including holstered weapons and Mako controls; park the cockpit's orange aim marker on exit and refresh its eye-hidden ownership on possession changes. Native sniper scope and non-gameplay screens keep their presentation; `mevr reticles` diagnoses both reticle paths.
- First-person eye height follows your real floor height, through recentering, drawing weapons and crouching. Physical crouch
  lowers the view once; button crouch keeps its game effect while your real head controls the camera. Automatic body sizing
  uses a fixed standing reference. Off by default in this release (with it on, the arms sit too high in the omni-tool's
  screens); file setting `[Body] floorLock = 1` turns it on.

- Fixed X throwing a grenade while selecting powers: on foot with the hand power wheel on, taps and holds of X only
  use that wheel. Grenades: grab one at the left of your chest with either hand (the left while the right holds the gun) and throw; release slowly to put it back.
  An old `grenadeButton = 1` and the old right-hand-only grenades move once; X keeps its game meaning in the Mako, menus and conversations.
- Powers on yourself now show where to touch and a ring while you hold: gun powers such as Overkill use the gun's top.
  A flash, the power's name and a pulse in both hands confirm a cast; a red message explains a cooldown, unavailable power
  or holstered weapon.

The first public release, a **development preview**: **Mass Effect 1 (Legendary Edition) in VR**, played with motion
controllers. Built on Halcyon's MassEffect1-VR renderer, with our hands, body and menus on top. LE1 only; Mass Effect 2
and 3 come later. Much of it has been tried in a headset only a few times so far: reports are very welcome.

### Seeing the game
- Stereo 3D and head tracking (6DOF) in first person, at life size: each eye is rendered from where it really is, and
  your steps, leans and crouches move you one to one.
- Conversations and cutscenes on a large 3D cinema screen (16:9, 2.9 m wide at 3.5 m) at your headset's full frame rate.
  It stays where the scene began when you lean or look around, stands over a dim floor with a horizon behind it, and the
  switch to it and back dips from black. Or play them in VR, or on a flat screen: Comfort > Conversations and cutscenes.
- Motion blur stays off (in VR it smears each eye its own way), after level loads and cutscenes too.
- The HUD on a panel that follows your body; your health and shields on your left wrist, your weapon's heat and
  grenades on the gun.
- The game's own screens (shop, loot, journal, codex, map) as panels in the room, used with a laser pointer.
- Your omni-tool: tap your left wrist with your right index finger and a menu of the game's screens (squad, equipment, map,
  journal, codex, the mission computer) appears on your wrist; touch one and it's projected from your wrist, the menu
  beside it to switch. The hacking screen comes from the omni-tool too.
- The galaxy map as a hologram on the Normandy.
- Colour presets per headset (brightness, contrast, saturation), and a render resolution sized to your headset: 85% of
  its eye size, sharpened back up by FSR 1, for frame rate. When MEVR Setup can't tell your headset's size yet, the first
  VR start sets it for the launches after it.
- Each frame renders the scene once and builds the second eye from it, about a fifth less work per frame than two full
  renders.

### Performance
- A Performance setting on the menu's Display page: **Quality**, **Balanced** (the standard) and **Performance**. Each sets the
  render resolution, FSR and the settings that decide the frame rate together; the line under it says what it trades. Change
  one of those settings yourself and it shows **Custom**. Everything applies at once except the render resolution, which
  applies after a restart (the row says when one is waiting).
- The individual settings are in Advanced > Performance: small-object culling, grass distance, dynamic shadows, ambient
  occlusion and FSR sharpness, with the original fixed render sizes (2048 to 6144 wide).

### Your squad
- Point and order: squeeze the left grip away from the gun, point at an enemy, a spot or a squadmate, let go: attack, move
  there, or regroup. Pointing at a squadmate as you squeeze orders them alone. Your squad answers with the game's own
  lines.
- Send them somewhere: hold B and an arc leaves your right hand like a thrown ball; let go and your squad goes where
  it lands and holds that spot. With two squadmates, a small wheel at your right hand picks who goes (move your hand
  toward one, or up for both). Double-tap B to call everyone back.
- Say it: hold the left grip at your left ear, speak ("Garrus, take out those troopers on the bridge", "Wrex, hold the
  line", "Liara, lift the big one", "everyone on me", "get behind that crate"), let go. Call them by first name, surname,
  short form or rank ("Vakarian", "Ash", "Chief", "Alenko"), or "everyone". The recognizer's spelling is understood as
  said ("Wrex rushed them", "Garrus switched to your sniper rifle", a "yeah" or "mm" first). Recognized on your own machine, nothing leaves it; no
  microphone, no voice, the rest of the mod is unchanged. Needs the speech recognizer: MEVR Setup's Optional content
  page downloads it (about 70 MB from Moonshine Voice's GitHub release and Hugging Face, each file checked against its
  SHA-256; Remove and Uninstall take it out again). A line the rules can't place ("Ash, the thresher maw is yours") goes to
  a small language model trained for the squad (also on your machine, under a second): the same page's model tier adds it
  (llama.cpp and the model, about 665 MB). Until the model's own release is published, the setup installs the recognizer
  alone and the orders run on the built-in rules.
- The menu's Voice page: pick your microphone by name, watch its input level move as you speak, see whether the
  recognizer is ready, choose its size, the radio hum's strength and a keyboard key to hold for talking.

### Your hands
- You aim with the controller, not your head. Your arms, hands and fingers follow the controllers; the gun is in
  your hand.
- Only reaching a holster draws your weapon: the trigger, melee, grenade and holster buttons no longer pull it out
  when it's away (medi-gel and powers still do, they need it).
- On Quest (Touch) and Index controllers your fingers follow the touch sensors too: lift your finger off the trigger
  to point, lift your thumb off the stick for a thumbs-up, and keep your finger off the trigger along the gun's frame.
- Hold a rifle with both hands: the left hand grabs the foregrip.
- Red dots and holo sights on the guns, and a real zoomed scope on the sniper rifle when you bring it to your eye.
- The gun kicks in your hand when you fire, muzzle up and back, harder for a shotgun or a sniper rifle and less with
  both hands on it; your view never kicks, and your aim and the shots stay where you point (Controls > Weapon drawn).
- Body holsters: the pistol at your right hip, the shotgun at your left, the rifles over your shoulders. Reach there
  and squeeze the grip to draw; let go there to put the gun away.
- Throw real grenades (take one from your chest), strike in melee with a fast swing, and vent an overheated gun by
  racking it with your left hand.
- When you rack a hot gun, a part of the gun itself (the pistol's slide, the assault rifle's receiver cover) moves
  back with your hand and snaps forward when you let go. Guns without such a part (the sniper rifles so far) stay
  still.
- Give your squad weapons from the game's weapon wheel at your left hand: pull the left trigger, point at a squadmate,
  let go.
- Use doors, lockers and people by looking at them and pressing A; the prompt appears at the object.
- Your powers on a wheel at your left hand: hold X and it opens around your palm with your biotic, tech and combat
  powers; move your hand toward one (or push the left stick toward it) and let go of X to equip it. Tap X instead and
  it stays open until you pinch the left trigger. Its light comes from the omni-tool on your hand.
  X no longer throws a grenade the game's way on foot (throw real ones from your chest).
- Cast with your hand: with the wheel closed, raise your left arm and point it at an enemy; orange brackets lock onto the
  one nearest your hand's line (they stay on it while you sway, and through a moment behind cover). Point roughly and the
  lock finds the enemy your hand and your eyes agree on. Push your open left
  hand toward it to cast the equipped power at it. Singularity and the other placed powers land where your hand points
  when no enemy is locked.
- The game's own power wheel: hold the right stick click and steer with the same stick, let go to close it. A quick
  click no longer casts a power by accident; a double-click still recenters the view.
- Melee is a real strike only: B no longer melees on foot. With your weapon away, punch with your right fist (squeeze
  the grip and the trigger). Strikes come no faster than the game's own melee allows, so flailing doesn't spam them.

### Your body
- A guided calibration (about a minute) measures your height, arms and how you aim, and is saved per controller type.
- Crouch for real to crouch in the game; no automatic cover snapping.
- Cover protects you as it does in the game: with your head down behind cover, hits from enemies in front of it are cut
  as the game cuts them for Shepard in cover (all of the damage on Casual and Normal, 90% above). Raise your head over it
  to shoot and you're in the open again.
- Shepard's body stays under you as you turn and lean.
- Shepard's legs run where he runs: when you strafe, only his upper body turns toward you, so his feet no longer
  skate sideways (backing up, his legs still turn part of the way).

### Comfort
- Smooth turning (the game's own), or snap turns of 30, 45 or 60 degrees.
- An optional vignette while turning or moving; walk toward where your head or your left hand points.
- Recenter with R or a double-click of the right stick; a badly tilted start is fixed by recentering.
- Sprinting is a faster run: the camera and your gun stay as they are, you can still shoot, and it lasts about 6 seconds
  before it needs a rest (`[Hands] sprint = game` gives the game's own sprint back).

### The Mako
- When the Mako's hull is badly damaged, the cockpit's lights turn red and flash like a warning beacon until it's repaired.
- The Mako's cannon sits over the cockpit's roof: you see its barrels at the top of the windshield and the shots come from them.
- A squadmate runs the Mako's guns while you drive: they aim at the nearest enemy they can see, fire the machine gun, and
  switch to the cannon for heavy targets and groups. Push the stick's thumbstick or aim with your free right hand to take the
  guns yourself; they take them back a few seconds after you stop.
- Drive it with a throttle lever and a flight stick in the cockpit: grab them, tilt the stick to steer (twist it to turn on
  the spot; the stick turns in your hand), fire with the trigger and A, and tilt the stick while the jump jets fire to drift
  the Mako forward, back or sideways in the air.
- Repair it with the button on the desk, or by clicking the left thumbstick while your left hand holds the throttle. Pull
  the handle overhead down to call for extraction.
- The turret follows your right hand.

### The menu and the setup
- Our own VR menu: hold both sticks (or press `\`) to open it. Comfort, Controls, Body & calibration, Display,
  HUD & sights, and Advanced settings, with the game's pause menu and holster one click away. It pauses the game
  while it's open.
- **MEVR Setup** installs everything in one click, without ME3Tweaks Mod Manager, sets the game up for VR, and
  uninstalls exactly (the game's files and your settings are put back, including the copy the game keeps in its engine
  settings). Its Launch button starts SteamVR, then Mass Effect 1 straight past the game's launcher. Its Optional content
  page installs texture packs (ALOT and others) that you download from their own pages.
- **Report a problem** (in the setup, or the VR menu's Advanced > Diagnostics) saves a zip with the logs and a summary
  on your Desktop, with your user and computer names taken out. Nothing is uploaded.

### Known issues
- Needs `MassEffect1.exe` version 2.0.0.48602 (Steam or the EA app); on any other version the mod stays off.
- Tested on a Quest 3 (Steam Link) and a PS VR2, both through SteamVR. Other headsets and runtimes may work.
- The heaviest scenes don't hold 90 frames a second everywhere; a lower render resolution helps.
- Walking more than about 0.75 m around your room from where you recentered leaves Shepard behind: recenter (R or a
  double-click of the right stick) to stand over him again.
- Steam's "verify files" can remove the ASI loader: run MEVR Setup's Repair.
- The binaries aren't code-signed yet: Windows SmartScreen or your antivirus may warn about them.
