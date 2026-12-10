# Testing

How each piece was checked, and what still needs a person in a headset.

**Legend:** ✅ checked · 🧪 checked in the simulator only (Monado simulated HMD + synthetic hands, eye
dumps and logs) · ⬜ not checked yet · ❌ known broken / not implemented

## Automated

| Test | How | Status |
|---|---|---|
| Locomotion core: 32 cases (stick, push, launch, cap, history, momentum carried into the next push, climb, walls, slip, ice, two hands, arm reach, water, frozen, reset, landing, head height, game-owned flight) | `tools/test.sh` | ✅ |
| Gestures: 26 cases (adds: no crouch while a hand rows; left-stick flicks for all four actions, one per flick, off when the stick is busy or Tag Anywhere has left / right, still on with gestures off) (idle, slam, punch, head yaw, rowing isn't a punch, punch into a wall, double punch, gun draw at the hip only, fire, orange throw and late release, slow drop, instrument, twirl, duck, climb, left-handed) | `tools/test.sh` | ✅ |
| VR host bridge tests (from astromaddie/dk64-vr), plus the arm-mode stick routing (turn and C-up / C-down on the left stick while the right one does abilities) | `tools/test.sh` | ✅ |
| Core compiles for MIPS with no libc | `clang -target mips ... -nostdinc` in the patch build | ✅ |

## Build and run

| | Status | Notes |
|---|---|---|
| Clean build on Pop!_OS 24.04 with `tools/build.sh` | ✅ | |
| Stock flat game boots and saves | ✅ | 2026-11-24 |
| VR off: no OpenXR, no vr.toml, no `[vr]` log lines | ✅ | flat run after all VR patches |
| `--vr` with no runtime falls back to flat | ✅ | logs `VR mode off` |
| Clean exit from VR (was a segfault) | ✅ | fixed in RecompFrontend patch |
| Testing tab: unlock everything | 🧪 | `diag_unlock`: ran with no crash, logged. Not yet checked in the pause menu by eye |
| Testing tab: warp to all 69 places | 🧪 | `diag_warp_tour`, 2026-11-25: 68 loaded in order with no crash; the tour stops in DK Arcade by design, so Jetpac wasn't reached. A warp waits through cutscenes, pause and arcade games |
| Testing tab renders | 🧪 | panel dump with `diag_vr_menu_tab = 5` |

## Headset path

| | Status | Notes |
|---|---|---|
| OpenXR session, Vulkan device shared with RT64 | 🧪 | Monado, RX 570 |
| Stereo eyes, per-eye asymmetric FOV | 🧪 | eye dumps |
| Menus / title / file select on the panel | 🧪 | from the renderer base |
| Cutscenes in the cinema | 🧪 | intro story dumps |
| SteamVR + ALVR on Quest 3S | ⬜ | needs the user |
| WiVRn on Quest 3S | ⬜ | needs the user |
| Comfort at 72/90/120 Hz | ⬜ | needs the user |
| Touch controller bindings | 🧪 | profile accepted by Monado; buttons not pressed for real |

## Arm locomotion

| | Status | Notes |
|---|---|---|
| Body follows DK, first-person camera | 🧪 | DK Isles |
| Own model hidden | 🧪 | eye dumps |
| Hands drawn in Kong colours | 🧪 | visible at the frame edge in dumps |
| Arms with elbows, hands with fingers and thumb (D37) | 🧪 | eye dumps during the punch routine (2026-11-26) |
| Hands start on the surface after a pause (D40) | ✅ unit test | the old core left them inside the floor, not holding |
| Smack into the ground rises over frames (D40) | ✅ unit test, 🧪 | sim: 5.6 then 3.5 units instead of a 10-unit pop |
| Swimming detected indoors, paddling moves (D40) | 🧪 | Aztec llama temple: `in water (surface 337.4)`, ~90 units of paddling |
| Arm and hand boxes interpolated (D41) | 🧪 | eye dumps during the punch routine |
| Grip climbing (D41) | ✅ unit test | hold, pull up, let go and fall; no tree reached in the sim |
| Hands collect items (D41) | ⬜ | builds and runs; no item reached in the sim |
| Warp sweep with rowing (D41) | 🧪 | 3 runs: 5, 6, 9 and 11 places with arm locomotion driving, 50 throws; 2 crashes (heap: heapFreeDeferred in the resource list, and an animation load) right as a map's intro cutscene began after a warp; also seen once with no warp. Not tied to arm locomotion yet (one run with it off had no crash; too few). A crash in the first headset session predates this work. The crash report is in the log now |
| Tag Anywhere swap under stress (D43) | 🧪 | forced swaps every 15 s during warp tours: 3 of 4 runs crashed before, 0 of 2 after (40 warps, 14 swaps) |
| Trees: the game lets go, grips hold (D44) | 🧪 | the rowing ran into a tree (state 13) and the let-go fired; holding with grips only unit tested |
| Bodies into barrels (D47, D48) | 🧪 | `diag_barrel`: Tag Barrels took the body in 10 maps (DK Isles, Japes, Factory, Galleon, Fungi, Caves, Helm and lobbies); Helm and Castle lobby bonus barrels and a Training Grounds barrel loaded their games, and the body no longer walks straight back in after; Aztec's Strong Kong barrel transformed DK and let go; Baboon Blast's first barrel counts as a barrel. Barrels on ledges not walked into (the test walks straight in) |
| Left eye mirrored on the monitor (D39) | 🧪 | starts (`mirror: left eye on the desktop window`), clean exit; the window itself not looked at |
| Head moves inside the body (D37) | ✅ unit test | head bobbing leaves the body still; crouching puts the hands on the floor |
| Real floor from the STAGE space, world sized to your eye height (D34) | 🧪 | `floor: tracked, eyes 1.62 m above it`; scale 12.9 units/m for DK |
| Rowing along the floor moves DK | 🧪 | after D34: ~900 units in under a minute of synthetic strokes, 62 throws, 117 contacts. Before D34: ~430 units across Training Grounds in hops, plus the fall off the start ledge (2026-11-25). Before D29 the hands stuck to the start ledge and DK only jittered; the old "~240 units" came from runs with snap turns resetting the hands |
| Falling off ledges uses DK64 gravity | 🧪 | treehouse ledge |
| Throws carry DK (flown by the core, D29) | 🧪 | `launch ... m/s` then `throw over (grabbed)` 10-37 frames later; 19 throws in 2 minutes |
| Hands let go of ledge sides | 🧪 | 123 contacts in 2 minutes instead of 2 (D29) |
| Climbing a ledge / step by pulling down | ⬜ | wall contacts from floor-height steps; not exercised by the synthetic hands |
| An opened grip lets go at once (D56) | ✅ unit test, 🧪 | unit test (fails on the old code: the hand stayed on the surface); `diag_climb`: hand over hand on DK Isles' palm to +150-168, the hands on its crown at the top |
| Vines: open hands drop you (D56) | 🧪 | `diag_vine = 60` in the vine training barrel (`diag_warp_tour = 4`, `diag_warp_first = 69`, `diag_warp_stops = 1`, under 80 s: the game crashes in its own code when that round ends): `diag_vine_grip = 3` off 2 frames after the grips open; `= 0` off after 13 frames; before, A jumped vine to vine for 4 s |
| Swimming looking down, gentle push-offs (D56) | ✅ unit test | breaststroke looking down 1.82 m/s (0.97 before), level 1.82, doggy paddle 1.45; a hard push off the floor in water at most 2.5 m/s (10 before) |
| The 2D/3D tap, remembered per cutscene (D56) | 🧪 | `diag_view_tap = 1`: both boot cutscenes went flat 0.04 s after the tap, `cutscene-views.txt` had them; the next run loaded 2 and started both flat |
| Main menu around you (D56) | 🧪 | `diag_menu_eyes`: no cinema, `main menu: around you, its barrels 2.00 m ahead`; the eye dump shows the jungle |
| Cutscene shots' own swing eased (D56) | 🧪 | `diag_camera_log` over the boot cutscenes: the game's 27 degree swing 0.45 s after a cut showed at up to 4 degrees a headset frame, now 1.1; cuts still jump |
| Start DK64 on WiVRn's PC dashboard (D57) | 🧪 | `tools/wivrn-button/test.sh`: the real dashboard on a virtual display, server running, button at 781,752 in the 900x800 window; its link went through the desktop portal to `url-handler.sh` (`test link received`); `gio open 'dk64vr:rm -rf'` is ignored |
| Look around while paused (D57) | 🧪 | `diag_start_at = 60`, `diag_start_again = 12`: `world hold on`, eye dumps 1.5 s and 20 s in show the textured world from moving eyes; Start again: `world hold off`, 334-345 draws, game 30 Hz, no missed frames |
| Climbing a wall hand over hand (D53) | 🧪 | `diag_wall` phase 7: up to +30 units a round, then a fall on letting go (no grips) |
| Pause menu over the held world (D53) | 🧪 | `diag_start_at`: `pause: the menu over the held world, 2.00 m ahead`; the menu layer dump has no screenshot behind it; the stick still reaches the menu |
| Counters along the forearms (D53) | ⬜ | log line only (`HUD: counters side by side along the forearms, 0.072 m`); crops checked against a play HUD dump; placement needs the headset |
| Counters on the drawn forearm (D54) | ✅ unit test, 🧪 | `diag_swing` + `diag_late` + `diag_hud_seconds`: `arm HUD: hand ... within 0.1-0.6 cm` of the shown hand while swinging 3.3 m/s; unit tests for the box arm and the cell poses (on the arm, facing the eyes, reading left to right). Monado's null compositor draws no quads |
| Hand prediction (D53) | ⬜ | needs real controllers; replaced by late-latched hands (D54) unless `late_hands` is off |
| Hands on the controllers, late-latched (D54) | ✅ unit test, 🧪 | `diag_swing` (both hands 3.3 m/s in the air) with `diag_late`: at rest the correction is 0; swinging, the drawn hand was 60-100 ms behind and the correction runs along the motion (cos 0.95-1.0); `RT64_VR_LOG_LATE` shows 10 matrices moved; eye dumps show the arms joined at elbow and shoulder; the game's head point within 6 mm of the view's head. Unit tests for the rigid and skinned matrix math |
| Steep cutscene shots on the cinema (D53) | — | removed in D54: it cut cutscenes between 2D and 3D |
| Cutscenes stay 3D, tilt kept (D54) | 🧪 | new-save intro on a no-save copy of the run folder: 11 steep shots (-82 to +89 degrees), all 3D (`tilted, 3D`), no cinema switch; the only cinema is the main menu (D52) |
| The game's tree and ledge latches dropped (D54, D55) | 🧪 | `diag_climb` (with `diag_gestures = 0`, `diag_tag_anywhere = 0`): `action 0xB queued ..., dropped` every frame by DK Isles' palm, never state 89; the grips climb it +145 units and stop at its top. Before D55 the "undo" hit walking (13) instead, and its "trunk" let the grips climb 395 units through the Treehouse roof |
| Grips hold walls (D54) | 🧪 | `diag_wall` with `diag_wall_grip`, in the Treehouse (D55 settings): up to +44 a round facing the wall, 0 `THROUGH` in 4 rounds; on DK Isles' palm +67 |
| Gestures quiet while climbing (D54) | ✅ unit test | hand over hand with grips by the hip, fast reaches, ducking: no gun, punch, orange, slam, instrument, no Z or B, and a punch works again after |
| Paddle swimming (D54) | ✅ unit test, 🧪 | unit tests with strokes as people make them: breaststroke 1-3 m/s, a faster stroke faster, a reach as fast as the pull still swims, doggy paddle, wiggles under 0.4 m/s, glide, push down lifts, cap. `diag_swim_style = 2` (breaststroke, controllers held normally): 1-2 m/s on the surface, no sinking; `= 3` (doggy paddle): a steady 1.2 m/s; idle floats still |
| Flat walls stop the hands and the body (D53) | 🧪 | `diag_wall` in DK's Treehouse (`diag_warp_first = 2`, `diag_warp_stops = 1`): 0 `THROUGH` lines in 3 rounds; pressing, the hands stop at the face; throws stop 1-3 units short. Before: no wall contacts at all, hands sank into room walls |
| Swimming by the controllers' velocity (D50; replaced by the paddle model, D54) | ✅ unit test, 🧪 | `diag_swim`: the scripted breaststroke reaches 6.0 m/s (cap 6.5), slow sink under water, no hidden sink on the seabed; unit tests for push, threshold, one hand, cap |
| Checklist on the hand (D50) | ✅ unit test, 🧪 | the Checklist tab renders (panel dump, `diag_vr_menu_tab = 6`); ticks save, reload and clear (unit test). The hand-held panel and its stick hold need the headset |
| HUD on the arms (D50) | ⬜ | logged (`HUD: split onto the arms`); Monado's null compositor draws no quads |
| Swimming by the swimming motion (D47, D48) | 🧪 | `diag_swim`, no grips: speed builds to the 6.5 m/s cap and glides; into a wall the speed drops to what slides along it (D48); grips on: the same; Swim strength 0.2 with the smallest settings doesn't move (in the inbox). Unit tests for breaststroke, push down, glide, cap, averaging, look, grip mode, a stroke ending out of the water |
| Fixed standing height, head kept over the floor (D47, D48) | 🧪 | `diag_height`: 7 recentres on tiptoe and crouched, origin always 1.55 m over the floor; eyes never under 0.15 m over the game floor in play (the hands on the floor hold you up first); the limit is measured under the eyes (D48) |
| Slippery surfaces (Caves ice, slides) | ⬜ | surface 0xC slips (D20); not reached in the sim |
| Snap turn in first person | 🧪 | `diag_turn_stick`: turns every 8 s while rowing, no hand drag or false throws |
| Recentre with a hand held | ⬜ | hands reset on a head jump over 35 cm (D25); needs a real recentre |
| Head walking doesn't stop gravity / jumps | ⬜ | fixed by reading the code (D23); only a moving real head shows it |
| Climbing mode (vines, trees, ladders, ledges) | ⬜ | behaviour-based (D24); the sim's rowing never hangs on anything |
| Per-Kong bodies | ⬜ | table in place, only DK tested |
| The Kong's own arms (`real_arms`, D46, off) | ❌ | they draw (eye dumps while climbing, D48), posed wrist within 3 units of the hand; about twice as thick as the box arms and flat in colour, a sliver of the tie left; off until that's sorted |
| Haptics on contact | ⬜ | sent; Monado has no haptics |
| Wrist HUD | ⬜ | placed on the off hand's aim pose; the sim's hands have no real pose |
| Immersive cutscenes (default): stereo, look all round, no letterbox bars | 🧪 | intro cutscene, eye dump with the view turned 150°: the level is drawn behind the camera (2026-11-26) |
| Shop cutscenes through the Kong's eyes, right stick click to switch (D36) | 🧪 | warp tour: Cranky's and Funky's start in first person and go back after; eye dumps of Funky's entrance from DK's eyes. The click itself is untested (the sim has no stick click) |
| Cutscene TV room (option), arcade room | ⬜ | layers submitted; Monado's null compositor shows nothing, eye dumps don't include quads |
| Control modes (arms / third person / barrel) | 🧪 | `[vr-loco] mode` lines: arms on DK Isles; the others need the maps |
| Hands paused under a recomp menu (D48) | 🧪 | `diag_menu_every = 4` mid-swim and inside a Tag Barrel: 16 opens and closes, mode 0 while open, the Kong doesn't move |
| Grip climbing ends at the climbable (D48) | 🧪 | `diag_climb`: no more climbing on into the sky (+1945 before); the scripted grips drop off DK Isles' leaning trunk near +120 |
| Turning keeps the speed and the hands (D49) | ✅ unit test, 🧪 | smooth turn held while rowing: 34 throws (0 before) and normal hand contacts (1158 a run before); swimming while smooth-turning keeps 2-5 m/s (0.0 before); unit tests for a snap turn mid-flight, strokes and a held hand through a smooth turn |
| Heading kept when a menu closes (D49) | 🧪 | `diag_yaw = 60` with `diag_menu_every`: the body's heading stays 348° through every menu close |
| Broken input on purpose (D49) | 🧪 | `diag_abuse`: one hand lost, all tracking lost, both hands in one place, a hand jumping 30 m and 10 km, a 300 ms stall, also while smooth-turning: no crash, no NaN, launches 1.4-4 m/s |
| vr.toml under a comma-decimal locale (D49) | ✅ unit test, 🧪 | `LC_ALL=de_DE.UTF-8`: before, 60 values reset and the file rewritten as `1,15.0`; after, values kept, dots kept |
| Shallow water isn't swimming (D49) | 🧪 | a temporary change to `diag_swim` dropped DK into 9 units of water: before, the depth rule said swimming (and once hopping, the Kong floated); after, it walks (state 12) and deep water still swims at the surface (78) and under it (79) |
| 22-minute soak, everything at once (D49) | 🧪 | rowing with `diag_abuse` and a smooth turn held every 8 s: 1077 broken-input phases, 326 throws (none over the 6.5 m/s cap), no crash or NaN, frame time flat at 1.3 ms in every quarter, memory 215 to 218 MB |
| Pause gets the stick (D51) | 🧪 | `diag_start_at`: `input: the stick reaches the pause (1.00 0.00)`; before, the body's stick lock zeroed it and the menu sat still |
| Climb release at half speed, grip rules (D51) | ✅ unit test, 🧪 | `diag_climb`: hand over hand to +129 (+121 and +127 the last two rounds), releases 0.5 m/s, not a throw |
| Hands slip on steep slopes (D51) | ⬜ | contact lines show the slip; the scripted hands met no slope over 45 degrees |
| Barrels in the hands (D51) | 🧪 | `diag_carry` on DK Isles' boulders and Aztec's vases: takes, throws at 2.3-3.1 m/s (flying, state 3, rolling ~2.7 units a frame), drops when slow (settling, state 2); world_scale 5 and 40 the same; boulders missed until the reach went 20 units under |
| Arm HUD always up, melons after a cutscene (D51) | 🧪 | HUD dumps 36-46 s into play: all counters, and the melons once the letterbox countdown ran again (it sat at 255 after the intro); 7 minutes of play all kept up; `hud_visible = false` keeps nothing |
| No counters as Rambi or Enguarde (D51) | 🧪 | warp tour into the Rambi Arena crashed with the counters kept up (no sprite for Rambi); now skipped, the tour plays through |
| 3D mid-fade into a game map (D51) | 🧪 | main menu into the intro: 3D 1.32 s into the fade, not 2.14 s; `live_transitions = false` waits as before |
| Main menu in 3D (D52) | 🧪 | `dump_frame = 640` lands on the barrel screen: eyes the jungle and DK (eyes differ), `vr-hud` the five barrel ends; `cinema: on` 1.33 s into the fade in, `main menu: barrels 0.75 m out`; `hud_visible = false` still shows them; `live_transitions = false` comes in at the menu; `menu_3d = false` the flat panel as before |
| Switch latches at 90 and 240 Hz (D49) | 🧪 | warp tours with `XRT_COMPOSITOR_NULL_FPS=90` / `240`: one switch per change; the one-game-frame flips the fix is for weren't seen headless either way |

## Abilities

Every ability works on the buttons as before, and has a gesture (docs/DECISIONS.md D16). The
gestures press the same combos, so a gesture "works" when its buttons arrive; whether the move
happens is the game's call (owned move, ammo, pad).

The sim column: `diag_gestures` runs a scripted routine through the host, and the game logs
`[vr-gesture] events`. Seen in the sim (2026-11-24 and 2026-11-25): punch, double punch (Z+B),
gun draw / holster (Z+C-left), orange (Z+C-right), with snap turns and Kong swaps in the same run. Firing needs a gun, which the test save doesn't have yet.

| Ability | Gesture | Unit test | Sim | Headset |
|---|---|---|---|---|
| Simian Slam | both hands down hard in the air | ✅ | ⬜ | ⬜ |
| Punch | fast jab | ✅ | 🧪 | ⬜ |
| Kong special (Chimpy Charge, Primate Punch, Orangstand...) | double jab, or right stick right | ✅ | 🧪 | ⬜ |
| Guns (all five) | dominant hand grip at hip, or right stick up; trigger fires | ✅ | 🧪 draw (gesture and stick) | ⬜ |
| Oranges | off hand grip at hip, throw, release; or right stick down | ✅ | 🧪 | ⬜ |
| Instruments (all five) | both hands up front, both grips; or right stick left | ✅ | 🧪 stick: the game plays it (state 103) | ⬜ |
| Vines, ladders, trees | grip overhead, pull | ✅ | ⬜ | ⬜ |
| Pony Tail Twirl | arms out wide in the air | ✅ | ⬜ | ⬜ |
| Crouch, pads (Baboon Blast, Spring, Balloon, Monkeyport...) | duck = Z | ✅ | ⬜ | ⬜ |
| Rocketbarrel, Baboon Balloon flight | left stick after 0.8 s in the air | — | ⬜ | ⬜ |
| Tag Barrels | jump in, lean to turn, fling up = A | — | ⬜ | ⬜ |
| Tag Anywhere (experimental, off by default) | right stick flick left / right | — | 🧪 12 forced swaps through all five Kongs, clean exit | ⬜ |

## Playthrough

Not done yet; it needs a headset. The step-by-step list (setup, basics, arms, gestures, Kongs and
barrels, vehicles and minigames, bosses, settings) is kept with the project notes and handed over
with each build. Results go here, per level:

| Level | Arms | Gestures | Bosses / minigames | Notes |
|---|---|---|---|---|
| DK Isles | ⬜ | ⬜ | — | |
| Jungle Japes | ⬜ | ⬜ | Army Dillo, minecart | |
| Angry Aztec | ⬜ | ⬜ | Dogadon, beetle race | |
| Frantic Factory | ⬜ | ⬜ | Mad Jack, car race, DK Arcade, Jetpac | |
| Gloomy Galleon | ⬜ | ⬜ | Pufftoss, seal race | |
| Fungi Forest | ⬜ | ⬜ | Dogadon 2, minecart | |
| Crystal Caves | ⬜ | ⬜ | Army Dillo 2, beetle race, ice | |
| Creepy Castle | ⬜ | ⬜ | King Kut Out, minecart, car race | |
| Hideout Helm | ⬜ | ⬜ | Helm barrels | |
| K. Rool | ⬜ | ⬜ | five phases | |

## Climb and swim checks (headless)
- Faster runs: `XRT_COMPOSITOR_NULL_FPS=72` (Monado's null compositor defaults to 20 Hz, which
  held the game to about 16 frames a second). Position-only tests (warps, barrels, height) can
  also run the game faster with a local, uncommitted runtime knob (DK64_TEST_SPEED); scripted
  hand motion is timed in real seconds, so motion tests stay at normal speed.
- `diag_menu_at` + `diag_menu_every`: the recomp menu opens and closes every few seconds.
- `diag_abuse = 120` (after `diag_gorilla`): keeps rowing and, every 12 s, loses one hand's
  tracking, then both, puts both hands in one place, jumps a hand 30 m and 10 km for a few
  frames and stalls the host 300 ms. Look for `diag abuse:` phases, no NaN, sane `launch` speeds.
- `diag_carry = 60` (after `diag_gorilla`): the Kong is stood by the nearest barrel, boulder or
  vase every 2 s; the right hand reaches down, grips, lifts and throws (every other go, drops).
  Look for `hand 1 takes actor`, `throws ... m/s` or `drops`, `let go: at ... state 3` (flying)
  and `grips by ... but misses it` (out of reach).
- `diag_start_at`: Start is held 0.2 s, then the stick pushed right 2 s later. Look for
  `input: the stick reaches the pause`.
- `[vr-hud] keep` every 30 s in play: what the wrist HUD keeps up (each counter's state, the
  melons' mode, the letterbox countdown, which must be 0).
- `diag_climb = 180` (after `diag_gorilla`): each map, the Kong is put by the nearest climbable and
  climbs hand over hand with the grips. Look for `diag climb: y ... holding 1` going up.
- `diag_swim = 150` (after `diag_gorilla`): finds deep water near the start, drops in and
  breaststrokes with the grips closed on the pull. Look for `swimming: ... speed` lines. The warp
  tour's first warp comes only after `diag_warp_tour` seconds, so with the tour off it swims in
  DK Isles' water.
- `diag_height = 120` (after `diag_gorilla`): a scripted head walks 1.8 m off, crouches to the
  floor, recentres on tiptoe and half crouched, over and over (the simulator's head never moves
  otherwise). Look for `diag height: ... origin 1.55 m over the floor` (the same every recentre),
  `eyes ... over the game floor` never under 0.15, and the game's `floor under the eyes` lines.
- `diag_vine = 60` (after `diag_gorilla`), `diag_vine_grip` seconds: 10 s rounds by the nearest
  vine, `[vr-vine]` lines (on, every half second, off). Vines are actors (types 69 and 33) and
  only some places load them: the vine training barrel is warp 69.
- `diag_view_tap = 1`: the 2D/3D tap one second into each cutscene. Delete `cutscene-views.txt`
  in the run folder after.
- `diag_menu_eyes`: the eyes dumped 3 s into the main menu (`vr-dumps/`).
- `diag_start_again`: Start pressed again this many seconds after `diag_start_at` (closes the
  pause). With `diag_start_at` the pause also dumps the eyes a second time 20 s in.
- `diag_swing = 30` (after `diag_gorilla`): both hands swing side to side in the air in front
  of the chest at 3.3 m/s, still every fourth second. With `diag_late` the host logs each late
  hand correction against the hand's motion (`late hands: hand ... along its motion ... ms
  ahead of the drawing`), the game's head point against the view's head, and (with
  `diag_hud_seconds`) how far the forearm HUD's hand is from the shown hand.
- `diag_swim_style = 2` / `3`: breaststroke / doggy paddle with the controllers held normally
  (no palm turned to the water), grips open, strokes anchored where the run starts (the
  simulator's head bob made hands placed from it read as strokes up and down).
- Every diag run: set `diag_gestures = 0` and `diag_tag_anywhere = 0` unless they're the test
  (the run folder's vr.toml has them on, and the gesture script overrides other scripted hands).
- `diag_barrel = 120` (after `diag_gorilla`): looks for an open barrel (sweeping rings round the
  start, barrels spawn within ~550 units), stands 30 units off it and walks the body in. Look for
  `body in a barrel` and `in a barrel: ... it took us`.
