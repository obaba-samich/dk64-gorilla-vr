# Decisions

Every judgement call, newest at the bottom. Each one says what was picked and why.

### D1. Base on DK64 Recompiled v1.0.3
Latest release tag of Rainchus/Donkey-Kong-64-Recompiled at the time of writing. Releases are what
people actually run, and mods target them.

### D2. Build with clang 18 pointed at gcc 13's libstdc++
Pop!_OS 24.04 has gcc 13 and 14 under /usr/lib/gcc, but only 13 has libstdc++ headers. clang picks
14 and fails to link. `tools/build.sh` passes `--gcc-install-dir` for the newest gcc that has them,
so nobody has to install libstdc++-14-dev.

### D3. N64Recomp pinned to the runtime's submodule commit
N64Recomp main (Nov 2026) writes section tables with `std::nullopt` fields that the N64ModernRuntime
pinned by v1.0.3 doesn't have. The runtime carries N64Recomp as a submodule; the build script uses
exactly that commit.

### D4. Test runs use a portable folder
`tools/run.sh` runs from `run/` with `portable.txt`, so config and saves stay in the repo folder and
never mix with an installed copy.

### D5. Build on astromaddie/dk64-vr's renderer instead of writing one
That fork (GPL-3.0) already does DK64 stereo through RT64 + OpenXR: eye passes, late-latched head
pose, interpolation, panels for menus, a cinema for cutscenes, comfort turning, a VR menu. Its
RT64 and Plume changes are public patch files. Rewriting that would cost weeks and land in the same
place. Imported in separate commits with credit; this fork adds the x86_64/Quest port, first person
and the arm locomotion on top.

### D6. OpenXR loader built from source, statically
Ubuntu 24.04's libopenxr-dev is 1.0.20; the host needs 1.1 headers. `tools/build.sh` builds
OpenXR-SDK release-1.1.63 into build-tools/ (no sudo). The distro loader is the fallback.

### D7. VR is opt-in at runtime
The VR host only starts with `--vr`, `DK64_VR=1` or `vr_enabled = true` in vr.toml. Otherwise
OpenXR is never touched and the game is the stock flat one.

### D8. Test without a headset using Monado's simulated HMD
No OpenXR runtime is installed on the dev machine, and nobody can wear a headset during
development here. Monado built locally (no sudo, simulated driver) runs the whole session; the
host's diagnostics (autostart, eye dumps, synthetic hands, self-exit) make unattended runs possible.

### D9. Locomotion runs in the game patches, at the game's rate
The patches can call DK64's own collision functions; the host can't. So the core (pure C) is
compiled into the MIPS patches and stepped once per game frame (30 Hz). The camera doesn't wait on
that: the host interpolates the published body at display rate and adds the live head pose.

### D10. Taking over the player in the movement step
`func_global_asm_806651FC` is DK64's generic "move an actor by its speed" step. Patched so that,
for the player while a hand holds, the move is the hands' displacement. Everything around it
(state machine, wall push-out, floors, loading zones, triggers, cutscenes) runs untouched. With no
hand holding, DK64's own gravity, slopes and landing take over, so falling feels like the game.

### D11. Collision: DK64's floor query, plus height jumps as walls
The decomp exposes a clean "highest floor under x,z below y" query (`func_global_asm_8066635C`, the
one the camera uses) and its surface/water results. Wall triangles are only reachable through
unmatched assembly. So hand sweeps use the floor query: dipping under a floor is a floor contact
(normal from neighbouring samples), and moving sideways into a spot whose floor top is above the
hand is a wall contact (steps, ledges, boxes, platforms, cliff tops). Room walls with nothing on
top are only felt by the body, through the game's own wall pass. A real wall query is in FUTURE.md.

### D12. Releases go through the game's jump
A throw with a real upward part presses A for 0.1 s so the game starts its own jump (animation,
sound, state), then the patch swaps the jump's speed for the throw's. Flat throws go straight into
DK's ground speed and the game slows them down like friction. Speeds are converted with the
movement step's own factor (scale_y / 6 per frame).

### D13. Hide the player by collapsing his model matrix
`renderActor` only builds the model matrix. Scaling its 3x3 part to ~0 for the player in first
person hides him without touching any gameplay flag.

### D14. Bigger world scale in first person
`gorilla_world_scale` (26 units/m) is separate from the third-person `world_scale` (15). At 26 DK's
eyes are about 0.8 m off the floor: you feel small and reach the ground without kneeling, which is
the Gorilla Tag feel. Per-Kong sizes (eye height, radius, arm and launch factors) live in
`vr_kong_bodies` in patches/vr_gorilla.c and scale with the model (Mini Monkey, Hunky Chunky).

### D15. Base patches use RECOMP_PATCH, not hooks
`RECOMP_HOOK` is a mod-loader feature; this repo's patches are the base game's own and only
support whole-function patches. The VR patches copy the decomp's C for the few functions they
change (movement step, renderActor) and add calls inside functions the recomp already patches.
All the game-side VR code sits in patches/vr_*.c, so splitting it into a .nrm later is possible.

### D16. Gestures press the game's own buttons
Gestures (src/vr/loco/gesture.c) never start moves themselves. They turn hand motion into the N64
combos the decomp's input tables already listen for (Z in the air = slam, Z held + C-left = gun,
Z + C-right = orange, Z + C-up = instrument, Z + B = special, B = punch / fire). The game still
decides whether the Kong owns the move, has ammo, stands on the right pad. The buttons keep
working the whole time, so every ability has a button fallback.

### D17. Grips belong to the gestures
With gestures on, the grips are the "hand closed" signal (gun at the hip, orange, instrument,
climbing) and no longer press C-up / C-down. Those moved to right stick up / down, which was
unused in first person. With gestures off, the old mapping comes back.

### D18. A control mode per situation
- Normal play as a Kong: arms.
- Rambi, Enguarde, minecarts, beetle / car / seal races, Pufftoss and the K. Rool Diddy phase
  (Rocketbarrel flight in a fixed arena): the third-person VR camera with the stick. Arms can't
  steer a cart or a rhino in any way that feels right, and these are timed.
- The game's own first-person views (scope, Kremling Kosh, Big Bug Bash, Peril Path Panic): head
  aim from the base port, stick on. Locomotion is off there.
- Tag Barrels: the barrel turns on stick X (states 7 / 0xA / 0xB), so leaning your body left or
  right turns it, and flinging both hands up presses A. The barrel is entered by jumping into it,
  which arm throws already do.
- More than 0.8 s in the air with no hand on anything (Rocketbarrel, Baboon Balloon, the twirl
  glide): the left stick steers, since the game owns that flight.

### D19. Cutscenes and arcades on a TV in a dark room
The cinema screen already sat in black (the projection layer only covers the screen). It now has
a bezel and a dim room of flat quads around it, so it reads as a TV in a box rather than a
floating rectangle. The quads are submitted under the projection layer and none overlaps the
picture, so runtimes that sort quads by depth (SteamVR) can't put a wall over it. DK Arcade and
Jetpac use the same room around the floating panel. `cinema_room` turns it off.

### D20. Slippery floors from the surface id
Surface 0xC is the game's own slippery floor: it gets the slide sound and keeps a slide going
(decomp playerStateEnterSlideBrake / playerUpdateSlopeSlidePhysics). Hands slide on it with a
slip of 0.85 (some grip left, so you can still claw along ice). Other surfaces grip fully.

### D21. Wrist HUD on the off hand
In arm locomotion the HUD (bananas, coins, health) is drawn as a watch face on the back of the
non-dominant wrist, 16 cm wide by default, so it never blocks the view and a glance shows it.
Third person and the cinema keep their own HUD placement.

### D22. No Tag Anywhere yet
The game's swap (`playerSetKongByActorType`) works on the "current actor" globals and allocates new
model buffers each time; it has to run inside the player's own update with the right checks
(Kong freed, on the ground, nothing held, no cutscene). Calling it from the frame hook risks a
broken actor or a bad save, so it isn't in this pass. Tag Barrels work. FUTURE.md has the plan.

### D23. Head walking adds to the game's move, it doesn't replace it
With no hand holding on, the tracked head's room-scale motion used to replace the whole movement
step, which also skipped gravity, jump speed and throws whenever the head moved at all (always,
in a real headset; the simulator's head is still, so it never showed). Now the head's motion is
added and the game's own move runs after it. Only a holding or paddling hand replaces the move.

### D24. Climbing found by behaviour, not by state numbers
The newer DK64 decomp names its player state table, but the names don't hold up: state 0x0C,
called "climb tree" there, is the plain movement state (the recomp's own decomp sets it after a
Kong swap, after Mini Monkey ends and after the Ice Tomato game, each followed by "resume
movement"), and 0x1E ("fall damage land") is ordinary falling. So no state lists from those names.
- **Climbing** (vine, rope, tree, ladder, ledge hang): off the ground, no vertical speed, no hand
  held, for 6 frames. First person stays, the arms stop driving and gripping, and grip-overhead
  hand-over-hand (or the left stick) climbs.
- **Scripted moves** (Baboon Blast flights and the like) are left to the game: with D23 the arms
  only replace the move while a hand holds on.
- **Swimming**: the head under the water, or the body in it with the head just above (surface
  swimming, where paddling only moves along the water).
- **Tag Barrel**: states 7 / 0xA / 0xB come from the barrel's own input handler (stick X turns
  7 into 0xA / 0xB), so leaning stays.
- Tag Anywhere only runs in state 0x0C.

### D25. Recentre and snap turn start the hands fresh
Both move every hand position at once. A holding hand would drag the body, and the jump looked
like a throw. The locomotion core is reset on a turn or a head jump of more than 35 cm.

### D26. Tag Anywhere, experimental and off by default
Ported from the DK64 Randomizer's own (MIT): hand models, HUD Kong, the character swap, resume
movement. It runs only in plain standing play: on the ground, normal state, no cutscene, no gun
out, nothing held, normal size, no Strong Kong / sprint / Gorilla Gone, not in Helm, K. Rool,
Troff 'n' Scoff or vehicle maps, and only to freed Kongs (the pause menu's flags 6 / 0x46 / 0x42 /
0x75). Trigger: flick the left stick left or right (unused in arm mode). This replaces D22.

### D27. A controls page written for the Quest, shown once
The VR menu's controller map showed the third-person Xbox layout. With arm locomotion and
gestures on it now lists the Quest buttons by name and every gesture. The first time arm
locomotion takes over, the VR menu opens on that page once (`arms_intro_shown`).

### D28. A Testing tab instead of a shipped save file
Testing every part of the game needs every Kong, every move and a way to any map. A 101% save
file would be data out of the game's save format and someone's playthrough, and it would need a
download, so there's none in the repo. Upstream's debug warp menu (R + D-pad up) needs a D-pad,
which Quest controllers lack. The VR menu gets a Testing tab instead:
- **Place** + **Warp there**: 69 places (hub, levels, lobbies, rooms with water or vines, animal
  buddy arenas, vehicles and races, bosses, every K. Rool phase, bonus barrels, shops, DK Arcade
  and Jetpac), each the game's own map transition to the map's default exit.
- **Unlock everything** (asks for a second press): the freed-Kong and training flags, all
  Cranky / Funky / Candy upgrades for every Kong, full ammo, oranges, crystals, film, three
  melons. Keys, Golden Bananas and blueprints stay as they are, so the file's progress isn't
  rewritten. It saves with the file the next time the game saves.
- Requests are counters the game acts on once each, at upstream's warp-menu point in the frame,
  and wait while there's no player (loading, title, the arcade games).

### D29. Throws are flown by the arm physics
The first headset test: "I could barely move". Two causes, both fixed:
- A hand that touched the side of a step or ledge never let go. The collision sweep gets a
  side's normal from the way the sphere moved, so from inside a side every move read as "further
  in". A sweep that starts inside a side now moves out freely. In the simulator the hands had
  been stuck at the start ledge in every run since the first day, which hid the next problem.
- A release only handed the game a hint: a flat throw set the game's run speed, which it brakes
  to zero with the stick centred; an upward one became the game's jump with our speed swapped in.
  Now the locomotion core flies the body after a release (momentum, gravity at 9.8 m/s² times the
  world scale, ground friction, its sweeps against floors and steps) and the game's own wall pass
  takes away the speed that went into a wall. The flight ends on landing slower than 0.35 m/s, a
  hand grabbing something, water, climbing, a warp, or the game moving the player into a state
  that isn't the throw's (a hit, a slam, a vine, a barrel). The game still gets an A press for a
  throw upwards off the ground, for the jump animation and sound, and its speed fields are
  mirrored so animations and landings follow. This replaces the "game owns free flight" choice.

### D30. Momentum carries, like Gorilla Tag
Gorilla Tag (Another Axiom's GorillaLocomotion, MIT) measures the body's velocity every frame,
whatever moved it, and sets the launch from the average of the last few frames times the jump
multiplier, capped. So pushing off again while already flying keeps that speed and adds to it.
The core's history used to hold only the frames a hand was pulling, and was cleared on release.
It now follows the body through the air too (including the game's moves between steps), and a
release uses the steps up to the last one that held on. Defaults stay at Gorilla Tag's: 1.1x,
6.5 m/s cap.

### D31. Arms are drawn
Each hand gets an arm: a fur-coloured beam from a shoulder point (22 cm below and 17 cm beside
the head, facing where the head faces) to the hand, stuck hands included. Boxes, like the hands,
depth tested against the world.

### D32. The left stick does the abilities too
Gestures for everything was too much. The left stick is free in arm mode, so a flick does one
action: up = gun out / away, down = throw an orange (where you look), left = instrument, right =
Kong special. They press the same combos as the gestures (Z + C-left, Z + C-right, Z + C-up,
Z + B), work with ability gestures off, and are off while the stick moves you (`stick_move`),
steers a long fall or climbs. With Tag Anywhere on, left / right stay its Kong swap. Punches,
the slam, the twirl and ducking stay gestures. `diag_stick_actions` flicks through all four for
the simulator.

### D33. The ability flicks are on the right stick
Asked for after D32. In arm locomotion, while the flicks are on (not `stick_move`, not climbing
or steering a long fall), the right stick does them: up = gun, down = orange, left = instrument,
right = Kong special (Tag Anywhere's swap when that's on). Turning and C-up / C-down move to the
left stick, which moves nothing in arm mode. Everywhere else (third person, barrels, climbing,
long falls, `stick_move`) the right stick turns as before and the left stick moves. The host and
the game use the same condition (body active, arm mode, stick not free, `stick_move` off).

### D34. The real floor is the game's floor (Gorilla Tag's rig, 1:1)
Second headset test: "can't fly up or move forward much, everything below me jitters". The play
space's origin is the head at the last recentre, and the game's floor sat one Kong height under
it: 21 units, which at the old 26 units/m is 0.8 m. Relaxed hands touched the ground at waist
height, every throw was caught within frames, and strokes could only be short. GorillaLocomotion
is a 1:1 rig on the real floor, so now:
- The host locates the head in the runtime's STAGE space (floor at y = 0) and sends where the
  floor is (`standing_eye_height`, 1.55 m, when a runtime has no floor, or seated).
- The game puts its floor there. With `match_height` on (default) the world is sized so your
  eyes are at the Kong's eye height: DK at 21 units and eyes at 1.6 m is about 13 units/m. The
  camera uses the scale the game publishes. Off: `gorilla_world_scale` as before, with the
  floor still at your real floor.
- The prefab's numbers: arm reach 1.5 m, 0.4 m/s before a push throws you, 1 m before a stuck
  hand lets go, 8 history frames at ~90 Hz (3 at the game's 30 Hz), 1.1x, 6.5 m/s.
- A stuck hand keeps holding only while pressing into its own surface still finds it (the
  prefab's cast leans into the surface the same way). Step sides now get their outward normal
  from where the floor drops away, not from the hand's motion, which trapped hands.
In the simulator, synthetic strokes went from stuck hands to about 900 units in under a minute.

### D35. Cutscenes are immersive by default
Asked for: cutscenes as 360 degrees instead of a TV. The existing "immersive" mode puts your head
in the game's cutscene camera in the stereo world (you can look anywhere, including places the
camera never shows, but can't move; the game's frustum culling is already off in VR). It's the
default now, and the letterbox bars aren't drawn in it, since they'd sit stuck to your view.
DK Arcade and Jetpac stay on the TV. First person as DK in chosen cutscenes (Cranky's lab and
the like) is not done.

### D36. Cutscenes switch between first and third person
Asked for: a button during cutscenes. In immersive cutscenes a right stick click switches between
the game's camera (360, D35) and the Kong's eyes, for that cutscene. The click doesn't reach the
game then (it was N64 L). Defaults: the shops' cutscenes (Cranky's, Funky's, Candy's, Snide's)
start in first person (`cutscene_pov`, on), everything else in third. First person faces the way
the Kong faced when the cutscene began and doesn't follow its turns or the game's camera cuts,
so nothing turns you; the eye point follows the Kong as it walks. The player model is hidden as
in play. Seen in the simulator: Funky's entrance cutscene from DK's eyes.

### D37. The head moves inside the body; arms with elbows and hands
Third headset test: "I can't even touch the ground; the arms don't look like a Gorilla Tag
player". Three causes:
- The floor came from a STAGE reading taken while the headset was still on the desk (0.30 m)
  and stayed after the runtime reset its reference space. Readings now only count for a worn
  headset (eyes 1.0-2.3 m above the floor) and are taken again after every reset.
- Head ups and downs moved the body: up lifted it off the floor (the game dropped it again,
  jitter), down was blocked by the floor, so crouching never brought the hands lower. As in
  Gorilla Tag the head now moves inside the body: only room-scale walking moves it, and the hands
  hang from the real head height.
- The arms were one beam and the hands one box. Now each arm is an upper arm and forearm with an
  elbow bent out and down (two equal bones, 0.36 m each times the arm length), and the hand is a
  palm, fingers and a thumb, turned with the controller's aim. Fur and skin colours per Kong.
  Gorilla Tag's own model isn't ours to copy; these are boxes in the same spirit.

### D38. Back to Gorilla Tag's rig: hands hold you up (replaces D34's default)
"My butt is supposed to drop if my hands are up." Right: GorillaLocomotion's body is a small
collider half a metre under the head that gravity lands; the real floor plays no part. With the
hands up you sink to gorilla height, hands on the ground hold you up and pushing down lifts you.
D34 put the game's floor at the real floor, which made the ground hard to reach at all. Now:
- Default (`match_height` off, menu "Real floor" off): the Kong's eye height over its feet at
  the Kong size scale (26 units/m: DK's eyes 0.8 m over the ground). With nothing held the game
  drops the Kong to the ground; hands on a surface hold the body (no gravity) and push it up.
- D34's real-floor mode stays as the option, with its fixes: standing height for the floor after
  a tracking reset (a Quest reset while bent down had put the floor out of reach), the ground
  5 cm above the real floor.
- Kept from D34/D37: the prefab's numbers, the release rule, step-side normals, the head inside
  the body, the arms.
- The camera base no longer subtracts the frame's head height (the body stopped following it in
  D37), so the ground doesn't bob a frame behind your head any more.
Simulator: 42 throws and ~100 units every 2 s, hops ~25 units high.

### D39. Camera blend pairs, hands into barrels, a monitor mirror
Fifth headset test ("WAY BETTER", but jitter, barrels, Cranky's exit):
- The first-person camera read the latest two game bodies at display time while the blend weight
  restarts when a workload arrives; a new body met the old weight and the view jumped ahead, then
  back, each frame while moving. The pair is now taken when the workload arrives.
- A cutscene's first / third person choice ends with the cutscene (leaving Cranky's, the choice
  carried into the barrel exit outside, seen from inside the barrel).
- Barrels (Tag, bonus, training, blast, Kong barrels) take the player only when their collision
  boxes meet while the barrel's interaction type is 1 (decomp: 7A510_collision_interact.c,
  80150_barrels.c; hidden barrels are state 0x14 with type 8). A hand touching an open barrel
  starts a jump (A) and holds the body at its centre for up to a second; the log says whether it
  took us. Not yet seen working: the simulator's test saves had no open barrel in reach.
- The desktop window can mirror the left eye (`mirror_left_eye`, on): a window-shaped crop of the
  centre, scaled with a Vulkan blit on RT64's present thread (rt64-mirror.extra.patch adds the
  hook). The copy is freed with the session.
Not done: climbing trees by gripping (tree trunks aren't in the floor-only collision the hands
use), picking up bananas and coins with the hands.

### D40. Pause, smacks, swimming
Sixth headset test: the mirror didn't show, pausing broke movement, smacking the ground
jittered, swimming didn't work.
- After a pause the hands restarted at the controllers; low ones started inside the ground,
  stayed stuck and never pulled (the body froze for half a minute). A reset now starts the hands
  at the body's centre and the first step sweeps them out to the surface; a hand let go by
  distance looks for the surface again from the head.
- A smack overshoots the ground by a whole frame of hand travel, which became a one-frame pop of
  up to 10 units. Pressing into a surface now lifts the body no faster than the throw cap per
  step (2-3 frames for a hard smack).
- The water check asked for the floor from 2000 units overhead and found roofs indoors (no
  water), so swimming was never noticed. It asks just above the head now. At the surface the
  eyes and hands are lifted over the water (the game holds the feet ~35 units under it).
- The mirror logs when it first draws into the window, or why it can't (simulator: it draws).
Open: an intermittent crash (one simulator run in five, no debugger here to see where), arm
latency (the hands are drawn at the game's 30 Hz), grip climbing, hand pickups.

### D41. Smooth hands, grip climbing, hand pickups, a crash report
"Everything":
- Arm lag: the arm and hand boxes carry interpolation tags (one per box slot), so RT64 blends
  them at the headset's rate instead of 30 Hz steps; a free hand is drawn 45 ms ahead along its
  motion. Drawing them from the live controller pose would need RT64 to move one object at display
  rate, which it can't yet.
- Grip climbing: the core takes `hand_hold` (a grip holds a hand where it is, no surface needed).
  When the game holds the Kong on something climbable (our hang detection: off the ground, not
  falling, no hand held) or did within three seconds and 40 units, a closed grip holds and the
  body follows the pulls through the movement patch. Open hands leave the game's own climbing.
  The newer decomp's state names are off from the real numbers, so climbing isn't found by state.
- Pickups: the game collects grid items within spheres around the player
  (gridSetNodeBounds = func_global_asm_806F4D70 sets the player's and clears the extras;
  gridAppendPositionNode = 806F4DC0 adds one). The patched setup adds one at each hand.
- A crash handler writes the call stack and load address to the log (addr2line on the offsets).

### D42. Start at once, the left stick only turns, shops, grips on anything the game holds
Seventh headset test:
- Start needed two presses in menus. The menu button waited up to 0.15 s for the left stick
  click to join (the VR settings chord) before sending Start. Now Start goes out at once (at
  least 0.12 s); the chord is the stick click first, or both together.
- The left stick did "actions": in arm mode its up / down sent C-up / C-down, and C-up is the
  game's first-person look. It only turns now. (C-up / C-down have no binding in arm mode.)
- Shop menus didn't work: in the shops arm mode held both sticks. The shops now leave the body
  to the game (the third-person mode), so the sticks pick moves and items.
- Grips didn't take over on trees or ropes: climbing was only noticed when the Kong hung still.
  Now it's any state off the ground other than a jump (23) or a fall (30 / 31): trees, ropes,
  vines (87 / 88), ladders, ledges.
- The mirror froze in menus: those come through RT64's flat panel, not the eyes. RT64 hands the
  host the panel right after drawing it, and the window shows it while it's on screen. Dialog
  and HUD drawn over the 3D view aren't in the mirror (they're a separate headset layer).

### D43. The game's own player states decide; Tag Anywhere's swap fixed
Eighth headset test: still no trees or vines, transition animations broken, no barrel pickup.
- Trees and vines: the game put the Kong on the tree (state 13) and the next frame the hands,
  still on the ground, threw it straight off. Climbing states (13, 66, 87, 88, 93, 94, 99) now
  keep the arms out of it; a closed grip climbs.
- Transitions: the arms kept driving the body through the game's scripted moves. A list of
  scripted states (barrel entries and exits, scene walk-ins, tag pads, knockbacks, blasts, death,
  exits, cutscene holds, dialogue) keeps them out. The state numbers line up with the newer
  decomp's player state table for every state seen in logs (78 / 79 swimming, 87 / 88 vine,
  103 cutscene idle, 66 frozen hang, 71-77 carrying), though its names had seemed off earlier.
- Carrying: a grip closing on a barrel, TNT barrel, boulder, vase, keg or apple presses B (pick
  up); opening it on a swing while carrying presses B (throw) facing the swing.
- The rare crash: every crashing run had the forced Kong swaps of the Tag Anywhere test on; 2
  runs (40 warps) without them never crashed. Our swap kept writing through the old player pointer
  after tagKong; it reads the player afresh now (as the Randomizer does), and swaps wait for a
  settled map and no pending warp. With the pointer fix alone one of two stress runs still crashed
  (inside the swap's model load), so the settle rule is the guard; more runs pending.
Tests now run headless (the mirror off in the simulator's settings, so no window).

### D44. Trees the Gorilla Tag way, easier barrels and flicks; the swap crash confirmed fixed
Ninth headset test:
- Trees: grips moved the body while the game kept the Kong in its own climb, which draws it
  where the game holds it, so the Kong showed in front of you. Now on a tree, ladder or ledge
  (13, 66, 93, 94) the game is made to let go (Z): one closed grip holds and moves freely, none
  and you fall. Vines keep the game's swing.
- Barrels: hands reach a barrel within 20 units (was 12) and objects to pick up within 26
  (was 18).
- Stick flicks: past ~55% in any direction, the closer of the four wins (was 70% on one axis).
- With D43's swap fixes, two stress runs (40 warps, 14 forced swaps) had no crash; before them
  3 of 4 crashed.

### D45. Grips hold any climbable, strokes swim, vines fling, transitions stay live
Tenth headset test: trees still didn't hold, hands didn't swim, transitions were hidden.
- Trees: the grip only held trunks the game had latched onto once. DK64 keeps a list of
  climbables per map (D_global_asm_807FDCC0: trees, poles, ladders as segments between two bones);
  a grip closing within that climbable's latch range now holds (like Grate's climb mod).
- Swimming: paddling was quadratic only, so normal strokes did little. It is linear plus quadratic
  now (per metre, any Kong size), leaning 20% towards the look (as MonkeSwim does).
- Vines: the game swings you while a grip holds; opening both flings (A).
- When the game moves the player without its movement step (surface swimming, some air states)
  the hands' move is applied after the frame.
- Transitions draw live while the game still renders 3D (`live_transitions`).
- Headless checks: `diag_climb` (+300 units up a DK Isles tree), `diag_swim` (about 60 units/s in
  Galleon).

### D46. The Kong's own arms (real_arms), built but not showing yet
Asked for: DK64's real arms instead of the box arms.
- A Kong is drawn with one world-space matrix per bone (segment 4, `bone_arrays[D_global_asm_807444FC]`,
  `bone_count` in the model header), worked out by the game right before the draw
  (func_global_asm_806195D0 inside func_global_asm_80614A64).
- The actor draw (func_global_asm_80614B34, patches_matrix.c) asks `vr_gorilla_pose_body` which
  matrices to use. For the player in first person it returns a copy: every non-arm bone shrunk to
  a point at the eyes, and the upper arm, forearm and hand posed with a two-bone reach (shoulder by
  the head as for the box arms, wrist half a hand behind the controller, elbow out and down,
  fingers along the aim). The arm is scaled so shoulder to wrist matches the box arms' reach.
- Unlike the first plan, the game's own `bone_arrays` aren't overwritten: hit spheres and
  getBonePosition read them after the draw, and they should keep seeing the normal Kong. With
  real arms on, renderActor no longer shrinks the model (the copy hides the body instead).
- Arm bones per Kong, read off skeleton dumps (upper, fore, hand + bones that follow the hand):
  DK 8,9,10 +11,12 / 13,14,15 +16,17,18; Diddy 7,8,9 +11,10,12 / 13,14,15 +17,16,18;
  Lanky 4,5,6 +7,8 / 9,10,11 +12,13,14; Tiny 20,21,22 +23,24,25 / 26,27,28 +29..32;
  Chunky 4,5,6 +7,8,9 / 10,11,12 +13..16. The right wrist has a duplicate bone on all but Diddy.
- **Status: not working.** Sim eye dumps during the punch routine showed neither the real arms nor
  the box arms (box arms skip while the real ones are posed). No crash in a 4-minute run swapping
  through all five Kongs. So `real_arms` ships **off**; off is the old behaviour exactly.
- Next: log the posed wrist position against the eye and the hand target, and check the
  player's model is drawn at all in first person; then eye dumps per Kong, a warp tour, and the
  headset.

### D47. MonkeSwim swimming, a fixed standing height, bodies into barrels, faster 2D/3D switches
Eleventh headset test (wired): swimming felt horrible, recentring high then crouching went
through the floor, tapping the practice barrels did nothing, and switching between the flat
panel and the world sometimes took a second.
- Swimming is MonkeSwim's (AHauntedArmy/MonkeSwim, GPL-3.0, same licence as this repo): a closed
  grip strokes (its trigger; ours are Z and R), the push is `swim_accel` (1.17, its 1.3 x 0.01
  per physics step at 90 Hz) x hand speed along the stroke's running-average direction, leaned
  20% to the look (head pitch counts under water, flat at the surface). Speed builds per axis up
  to the throw cap (6.5 m/s) and the water takes off 0.2 m/s^2: you glide. Headless: up to the
  cap in DK Isles' water.
- Then asked for: "swimming should just be a swimming motion". No published Gorilla Tag water
  code turned up; the hands-only approach VR swimming uses is the stroke itself. Default now
  (`swim_grip` off): a hand moving against the look (back, down, out) strokes, one reaching
  forward (cosine > 0.3 towards the look) is the recovery and pushes nothing. `swim_grip` on
  brings back the closed-hand strokes. Headless: breaststroke without grips reaches the cap.
- Height: a recentre took the origin's height from the head, wherever it was. Standing, the
  origin now sits `standing_eye_height` (or the View-held-3-s calibration, if that read 1.0 to
  2.05 m over the floor) over the tracked floor every frame. And like GorillaLocomotion's head
  collider, the eyes stop 0.15 m over the floor under the body (the game publishes
  `eye_floor_gap`). Headless with `height_offset = -2`: `head: kept 0.15 m over the floor`.
- Barrels never took us because: the check read `interactable` (0x5C, another bitfield) instead
  of the interaction type at 0x132; the world's Tag Barrels are types 136/137 ("World/Troff k
  swap barrel"), not 98; and the first-person hide scaled the player's matrix to nothing, which
  shrank its hit spheres too. Training barrels (134) only spawn within ~550 units. Now the body
  touching an open barrel gets what the game's collision result does for event 6
  (actorAppendCallback 0x40 and 0x80, the barrel as move target: func_global_asm_80679200 /
  8067A70C), nothing drives the Kong for up to 6 s while the barrel pulls it in, and state 66
  after a body entry counts as inside a Tag Barrel (66 is also a frozen hang). The body is hidden
  by folding its bones in the draw's copy (as D46 does), not by the matrix. Headless
  (`diag_barrel`): DK Isles' Tag Barrel pulled the Kong to its centre and went to state 1.
- Switches: panel/world 12 -> 4 display frames, back from a held transition 6 -> 2, cinema in/out
  6/24 -> 3/8, blink 0.2 -> 0.1 s, fade-in 0.3 -> 0.15 s. Scene, mode, camera, cinema and freeze
  log lines now say how long after the scene change they came.
Not checked: any of it in the headset; bonus and training barrels taking the body (none spawned
in the simulator's reach).

### D48. Bug pass on D47 before the headset (no new features)
Asked for: bugs only, nothing that changes how D47 is meant to feel. Found headless (Monado
simulator, new test aids `diag_height`, `diag_menu_every`, training barrels in `diag_barrel`):
- Swimming: a stroke stayed open out of the water and steered the next swim's first stroke;
  at the surface the dropped upward move kept its speed (up to 1.6 m/s, out of sight), which
  lifted you when you dived; the game's walls never took away the speed that went into them
  (6.5 m/s kept while pinned to a wall). Fixed; throws already had the wall rule.
- Height: the head-over-floor limit was measured under the play space's centre, up to 1.8 m
  from the eyes once you walk. Measured under the eyes now. The standing height held at 1.55 m
  over the floor through every recentre (on tiptoe, crouched).
- Barrels: a barrel passing the Kong through state 67 was forgotten (Galleon lobby: a Z press
  inside it); barrels the game puts you in (Baboon Blast's first) read as a frozen hang; bonus and
  training barrels held the Kong and never started their game (they wait for their own half of
  the collision, phase 4, now handed over in tagBarrelCheckPlayerCollision); after their game the
  body walked straight back in; "barrel near" logged two barrels every frame. All fixed;
  headless the Helm lobby bonus barrel and a Training Grounds barrel load their games.
- Menus: the hands moved the Kong under a recomp menu (the game runs on under it). They count
  as not live while it has the input.
- Climbing: grips held anywhere near where the climb began, at any height (+1945 units over a
  DK Isles tree). A new grip must be on the climbable (40 units of it mid-climb).
- Real arms (still off): they do draw (D46's dumps had the hands out of view), but the folded
  body made streaks across the view. It folds behind the shoulders now; the arms are drawn about
  twice as thick as the box arms (the reach scaling is uniform) and flat in colour.
- Tests: the simulator ran at 20 Hz, the game at about 16 frames a second. Test runs use
  `XRT_COMPOSITOR_NULL_FPS=72` (or 240), and position-only tests can run the game faster with a
  local runtime knob (not committed: it's in the N64ModernRuntime submodule).
Left alone (judgment calls, in the vault inbox): see the D48 notes there.

### D49. Second bug pass before the headset (no new features)
Asked for: a second pass to catch what D48 missed, bugs only. Eight read-only audits (one per
area, plus a review of D48's own fixes), then each finding checked against the code and, where
the simulator can show it, run before and after (new test aid `diag_abuse`):
- Turning: every snap or smooth turn reset the locomotion core, which zeroed the speed and its
  history. A snap turn mid-throw dropped you and stopped a swim's glide; a smooth turn (a few
  degrees every game frame) reset it every frame, so nothing held, pulled, threw or stroked while
  the stick was held (headless: 0 throws held against 35 released, swimming 0.0 m/s, 1158 hand
  contacts logged). A turn now turns the core's stored hands and head with the play space
  (`gtl_turn`) and keeps the speed; a snap turn still lets go of the hands. After: 34 throws
  held, swimming on at 2-5 m/s.
- Throws: the speed history's ring wrote one slot ahead of what it averaged, so right after a
  reset a stale sample from before it was in the throw and the newest was out.
- Swimming: a hand pushing down on the bank couldn't lift you at the surface (every upward move
  there was thrown away; now only paddling's); wading in shallow water, or hopping over it,
  counted as surface swimming (no gravity, the game's walking skipped: the Kong floated over the
  shallows; surface swimming needs the game's own swim states, 78 / 79, now; headless in 9 units
  of water the Kong walks); an underwater roof kept the upward speed
  that went into it (D48 did the walls only).
- Height: the head sent to the game was the one held 15 cm over the floor, so Duck to crouch
  could never fire for Tiny (0.43 m short of the 0.45 m duck) or Diddy, and the hands pivoted
  about a head that wasn't there; the HUD was placed from the held-up eyes (half a metre up out
  of view when crouched); a single frame without head tracking threw the recentre away.
- Menus: closing a recomp menu turned the world by however far the head was turned (the body's
  heading was read back from the Kong's facing, which includes the head). Headless with the head
  turned 60°: heading 348° through every menu close.
- Barrels: the bonus-barrel hand-over (D48) went to any barrel remembered as the Kong's, which
  after its game, or after a map reload, could restart a minigame; it's only for the barrel the
  body just went into now. Remembered barrels are forgotten on every map load and when the Kong
  swims or swings off; a queued B or Z press stayed held for a whole barrel stay; static blast
  barrels and the Rambi / Enguarde crates weren't counted as barrels.
- Climbing: D48's 40 units of leeway held on 40 units above a treetop; a grip that held before a
  menu, cutscene, barrel or warp held on in mid-air afterwards.
- Throws landing on ground the core's floor query can't see (under a low platform) slid on at
  full speed; the game's own on-ground flag ends them now.
- 2D/3D: the switch latches counted headset frames; at 72-120 Hz that's a single game frame or
  less, so a one-frame scene flip got through. Each also needs a second game frame now. Not seen
  headless at 240 Hz either way. The first timing lines after boot printed the clock's own value.
- Settings: under a comma-decimal locale (GTK sets the user's before vr.toml is read) every
  decimal setting reset to its default each launch and the file was rewritten with commas
  (headless with de_DE: 60 values "repaired", `arm_scale = 1,15.0`); an unreadable vr.toml was
  overwritten with defaults; the in-headset adjust saved env overrides into the file; a
  backslash ending a quoted line read past it.
- Real arms (still off): another model's skeleton (Gorilla Gone, instruments) got the Kong's arm
  table, and a model over 64 bones read past the copy. The Kong stayed folded away in flat play
  if VR stopped during a first-person cutscene.
Left alone (judgment calls, in the vault inbox): see the D49 notes there.

### D50. Headset round 1: swimming by hand speed, the crouch view, HUD on the arms, the checklist in the game
First headset feedback on D49 (Training Grounds, its dive barrel game):
- Swimming felt very bad. The user gave a Gorilla Tag swimming script to try, which is now the
  default: while either controller moves faster than 1 m/s, the body accelerates against the
  two controllers' average velocity (Swim strength x it, a force on a 1 kg body); under the
  surface the water pulls you down at 0.31 m/s^2; each controller buzzes from 1 m/s, harder up
  to 10 m/s. MonkeSwim's constant slow-down and speed cap stay as drag and a limit, and
  `swim_grip` keeps MonkeSwim's grip strokes. Headless: the scripted breaststroke reaches 6 m/s.
  The water's sink built a hidden downward speed on a seabed the core doesn't see; the game
  holding the Kong up now takes it away (as roofs take the upward speed).
- Crouching still showed the world from under the map: the eyes were held 0.15 m over the
  floor, but the near plane's lower corners reach about 0.19 m with the Quest's field of view.
  The eyes are held over the floor by the near plane's reach now, and the floor is the highest
  of five points round the eyes (0.2 m), for slopes and steps.
- The HUD on the arms: with arm locomotion and the wrist HUD, the HUD image is split down the
  middle, the left half (melons) a watch on the left wrist, the right half (counters) on the
  right one.
- The checklist in the game: a Checklist tab in the VR menu (the 117 headset tests), ticks saved
  to `checklist.txt` beside vr.toml; holding the off hand's stick in for 0.6 s opens it straight
  there as a smaller panel above that hand, for the other hand's pointer.
- Tried and backed out: the main menu's barrels in 3D. Shown in stereo, both eyes had only the
  leaf background; the barrels are not part of the 3D camera's image (they come through as 2D),
  so it needs work in RT64's VR split, not the scene switch.
- Not changed: the 2D/3D switch timing (not tested enough yet to say which switches are slow).

### D51. Headset round 2: pause, climbing, steep walls, picking up barrels, the arm HUD, 3D sooner
Second headset feedback (on WiVRn), with a Gorilla Tag Climbing script and a grab package:
- Pausing froze VR until unpause: the host still had the body's stick lock on (the body
  published before the pause), so the pause menu never got the stick. The game's own menus
  (pause, title and file screens, DK Arcade, Jetpac) now get the stick and buttons as they are.
- Climbing was "terrible". Following the Climbing script: a grip holds only where the hand
  touches (it held anywhere you'd been near before), a held grip lets go below 0.4 (a light
  squeeze wavering round 0.6 dropped it mid-pull), and letting go of a climb keeps half the
  hand's speed (the script's `HandVelocity * 0.5`), not a throw's full boost.
- Some walls weren't slippery: only the game's slippery surface slid. Hands now slip (0.85) on
  any triangle over 45 degrees, the game's own class for sliding the Kong down.
- Picking up barrels: the grab package (an XRGrabInteractable) as the model. A grip closing
  within reach of a barrel, TNT barrel, boulder, vase, keg or apple takes it (the game's own
  "picked up" event, so the game's carry state and sounds run), it follows the hand where it was
  taken, and letting go throws it with the hand's last speed (x1.5) through the game's own throw,
  so it bounces, rolls and breaks the game's way; under 1.5 m/s it's dropped. Only objects at
  rest or settling can be taken.
- The arm HUD always shows: the melons and the counters (coloured bananas, coins, golden
  bananas always; ammo, oranges, crystals, film, instrument when you have any) are kept up
  through play while the wrist HUD is on. Found on the way: the hidden cutscene bars (D34)
  skipped the bars' retract countdown too, which the game reads as "bars still up" and draws no
  melons; it counts down again, which brings the melons back after any cutscene, wrist HUD or not.
  The game has no counter sprites for Rambi or Enguarde, so none are kept up while you're one
  (asking one up crashed in the Rambi Arena), nor in a map's first second.
- 3D took long going into the game: the fade into a game map is drawn by the game camera for
  most of a second before the scene says gameplay. Into a game map (not the menus, title, arcade
  or DK Theatre), it's 3D as soon as the camera draws mid-fade: about 0.8 s sooner from the main
  menu, headless. Transitions within the game were already live (D46).
- Not done here: the main menu's barrels in 3D (done in D52, no RT64 work needed after all).

### D52. The main menu in 3D
"The barrel select screen wasn't 3D." The main menu (ADVENTURE, the five barrel ends with their
icons) is a 3D jungle with DK, drawn by the game camera, under 2D sprites: the barrel ends are
flat 32x32 sprites in the original too. RT64's VR split already puts the sprites in the HUD image
and the jungle in the eyes, so it needed no RT64 work:
- On the main menu's map (`menu_3d`, on) the host goes stereo as the 3D cinema (a scripted
  camera, like a cinema cutscene, whatever `cutscenes` says) and the HUD image, the barrels, sits
  a quarter of the way from the screen to your eyes, scaled to cover the same part of the view.
  The barrels show even with `hud_visible` off (they're the menu).
- Its fades count: 3D once the menu's camera draws fading in from the title or intro, and it
  stays 3D into the game (the cinema hands over to the world 0.1 s after the game map's camera
  draws). Before: flat until 1.92 s into the fade.
- `map_kind` says main menu only once the main menu's map is on. The game mode switched a second
  early, which put the intro's fade-out on the cinema.
- Why D50 and D51 thought it needed RT64 work: their eye dumps fell on the file screen (GAME 1,
  a leaf wall), which comes a second after the barrel screen in the headless runs and has no
  barrels in any mode. A flat panel dump of the barrel screen showed what to look for.

### D53. Headset round 3: walls, pause over the world, counters on the forearms, hand prediction, steep shots, palms
"Pause only froze the camera; the arm HUD isn't on the arms; fast arms stick out; some walls
can be walked through; the new-save intro's camera angles are off; swimming and climbing are
still bad." Each was measured headless before and after:
- Walls: hands and the body only met floors and step edges (the core's sweep asks the game
  for floors). They now also ask the game's own wall test (collisionTestSphere, 0x80671E00 in
  the newer decomp): the free headings it returns put the wall's normal in the middle of the
  blocked arc. `diag_wall` puts the Kong half a metre from a wall and presses it, climbs it
  hand over hand, and throws at it: in DK's Treehouse 0 crossings in 3 rounds, hands stop at
  the face, throws stop 1-3 units short, climbing lifts the body up to 30 units.
- Pause: DK64 stops drawing the world while paused and draws a screenshot of it behind the
  menu (screenWipeDraw's case 7), so in VR the eyes held a frozen 3D view while the menu sat
  on a flat panel. Now (`pause_overlay`, on) the screenshot is skipped and the menu floats
  2 m ahead over the held world, like the transition fades; off gives the old panel.
- Arm HUD: the two halves of the HUD image on the wrists were small and off the arm. The
  counters are now cut out one by one and laid side by side along the forearms, face up and
  tilted to the eyes, 7 cm a counter (`wrist_hud_size`): melons and bananas on the left arm,
  coins, ammo, oranges, crystals, instrument, film in two rows on the right.
- Fast swings: the game draws the hands from 30 Hz logic, 50-80 ms behind the controllers.
  The game's hands are now the runtime's predicted pose `hand_lead_ms` (45) ahead. Not
  testable headless: the sim's controllers move by script.
- Steep shots: immersive cutscenes level the camera's pitch (`level_pitch`), which aims steep
  shots at the horizon. A shot pitched over 28 degrees plays on the cinema until it's back
  under 18, held at least 3 s (`steep_shots_cinema`). The new-save intro (a copy of the run
  folder with no saves) switched on 9 steep shots between -55 and +89 degrees.
- Swimming: the hand-speed rule (D50) pushes against any hand faster than 1 m/s, so a
  stroke and a reach at the same speed cancel; only a recovery slower than 1 m/s ever moved
  you (and the scripted test was built that way). Each hand now pushes by how squarely its
  palm (the controller's side axis) meets the water, like a paddle: `swim_palm` 0.85 leaves an
  edge-on hand 15%. `diag_swim_style = 1` swims as a person does (pull and reach 0.4 s each at
  1.5 m/s, palms back then edge-on).
- Start DK64 from the headset: `tools/install-play.sh` adds a desktop entry with the
  X-WiVRn-VR category, which WiVRn lists in its lobby; `tools/headset-start.sh` starts the game
  in VR. WiVRn places the entry itself (a fixed corner button would need its client rebuilt).

### D54. Headset round 4: 3D cutscenes, the game's grabs undone, wall grips, paddle swimming, late-latched hands
"Still arm issues, still climbing issues (it puts the actual gorilla body on there), swimming
is bad, animations cut from 2D to 3D randomly. If it supports 3D, do 3D." The user's own log
and headless runs before and after:
- 2D/3D cuts: the user's log showed every cut was D53's steep-shot cinema (a cutscene shot
  pitched over 28 degrees went to the flat screen and back). Removed. Immersive cutscenes now
  keep the game camera's tilt instead of levelling it (`cutscene_pitch`, on; replaces
  `steep_shots_cinema`): a shot looking down at the island is framed as the game framed it, in
  3D. The new-save intro headless: 11 steep shots, none on the cinema; the only cinema left is
  the main menu (D52).
- Climbing: the game latched the Kong onto trees, poles and ledges itself (states 13, 66, 93,
  94), our Z press dropped it, and it latched again next frame, so the Kong's body sat on the
  trunk. After the game's update a fresh grab in arm locomotion is now undone the same frame
  (position and state 12 back, the spot remembered for the grips); setAction is patched to drop
  the ledge hang (0xA). A closed grip on a hand touching a wall or trunk holds there
  (`grip_walls`, on). Gestures don't fire while climbing or for half a second after (the
  grip by the hip drew the gun, reaches were punches, ducking held Z). Headless, the leaning
  palm in DK Isles climbs 83 units in 2 s with the grips; the wall climbs 67-73 (was 30).
- Swimming: D53's palm rule used the controller's side axis as the palm, which in a normal grip
  faces sideways, so a breaststroke's pull and reach cancelled (the user's log: 0.0-0.4 m/s and
  sinking). Each hand is now a paddle: drag against the water's speed relative to the hand, its
  area large moving back or sideways and small knifing forward along the look; the body has its
  own drag, so you glide and slow; water no longer sinks you. Tuned on a model of real strokes
  (unit tests, `diag_swim_style` 2 breaststroke and 3 doggy paddle with the controllers held
  normally): breaststroke about 1-2 m/s, doggy paddle 1.2, wiggles under 0.4, idle still.
  `swim_palm` defaults to 0 (schema 6 moves the old 0.85).
- Arms: measured with `diag_swing` (both hands swinging 3.3 m/s in the air), the drawn hand
  trailed the controller by 60-100 ms, about 0.2 m: the game draws a hand where the controller
  was when it sampled the frame, then RT64 interpolates between game frames. D53's 45 ms host
  lead (plus the game's own 45 ms) guessed at it and overshot. Now RT64 late-latches the box
  arms (`late_hands`, on; rt64-vrhands.extra.patch, shared/rt64_vr_late.h): in each eye pass,
  after interpolation, the hand's boxes move by a correction the host works out from that
  display frame's controller pose, through the game's own mapping (yaw, arm scale, reach),
  turned to the live aim; the forearm and upper arm are skinned (elbow half, wrist all) so the
  arm stays joined. Hands on a surface are left where the game holds them. No lead is used.
- Arm HUD: the counters were stuck to the controller, but the drawn hand reaches 15% further
  (arm_scale) and the drawn forearm runs from the box elbow. They now lie on the drawn forearm,
  worked out as the game draws it, on the face towards the eyes: within 0.1-0.6 cm of the shown
  hand while swinging (was 5-8 cm at rest, about 20 cm moving).

### D55. The player state numbers, corrected
Regression runs after D54 found the grips holding in mid-air in DK's Treehouse and climbing
395 units up through its roof. The cause was older than D54: this fork read player state 13 as
"a ladder or tree", 93 as "the top of a climb" and 94 as "sliding down a ladder". The DK64
randomizer's movement bitfield (one bit per state, `common_structs.h`) names them all and lines
up with every state seen headless (12 idle, 30 falling, 43 rolling, 66 Tag Barrel, 71-77
carrying, 78/79 swimming, 87/88 vine); the newer decomp's own handler names are off by its
guesses ("ClimbTree" is idle, "ClimbLadder" walking: its walk/run selector returns 0xD for the
walking tiers). So:
- 13 is walking and 93-98 the gun. Walking and the gun used to put the arms in climb mode
  (hands not driving the body), the old let-go pressed Z whenever the Kong walked, gestures were
  off with the gun out, and D54's grab undo sent every fresh walk back a few units and kept the
  spot as a "trunk" the grips held on to with no top (the sky climb).
- The game's real holds: 89/90 a tree or pole (entered by action 0xB, which proxPathAttach
  queues on reaching a climbable of path type 1), 91/92 a ledge (0xA), 87/88 a vine (0xC). The
  tree climb was in the "scripted" list, so the game ran it with the arms off and the Kong's body
  on the trunk: the user's "it puts the actual gorilla body on there".
- Now setAction drops 0xB as well as 0xA in arm locomotion (not in a barrel or a scripted
  state), and the grips climb the same climbables from the game's list, which knows where each
  ends. Headless: DK Isles' palm, hand over hand +145 units, stopping at its top; the game asks
  for the tree every frame by it and is refused. The trunk memory is gone. A stray 89 or 91 is
  still undone the D54 way. Vines keep the game's swing; 99 (the rocketbarrel) no longer gets
  the vine's let-go A press.
- `diag_wall` also faces the wall by the body's heading: post_frame rebuilds the Kong's rotation
  from it, so setting the rotation alone left the Kong facing where it had (30-150 degrees off),
  and the Treehouse rounds never reached the wall. The DK Isles wall stands by the Training
  Grounds hole: putting the Kong back there mid-run sometimes drops it into Training Grounds
  (two of three runs), so wall runs use the Treehouse (`diag_warp_tour = 4`, `diag_warp_first = 2`,
  `diag_warp_stops = 1`, `diag_wall = 150`, 250 s).

### D56. Round 5: letting go, vines, swimming, a 2D/3D button, the main menu, cutscene swings
Headset round 5 (a 6-minute session log, `run/logs/last-run.log`) and the user's notes:
- **Letting go of a tree took a moment** (`1b6a83d`): an opened grip fell back to the open-hand
  rule (a hand stays on what it touches until the controller moves away) and the trunk's
  collision held the body up. Opening a grip lets go at once, and for 0.25 s that hand passes
  through surfaces so it doesn't catch the trunk again. Unit test; it fails on the old code.
- **Trees were hard to grab** (`53e6576`, `5b1415f`): a grip 35 units from a trunk's line missed
  (22 the limit). Half a metre more beside a trunk, not past its ends.
- **Vines kept you on with the grip open** (`7fe5993`): only a grip that had closed on the vine
  let go, and the let-go pressed A, which on a vine is the game's jump to the next one. Now you
  stay on only while a grip holds (a Gorilla Tag rope); open hands drop you with Z after a half
  second grace, pressed again until off, never mid-jump (88). `diag_vine` (`27eb9fe`) in the vine
  training barrel (warp 69): before, 4 s of vine after vine; after, off 2 frames after the grips
  opened, 13 frames when they never closed.
- **Swimming** (`8cbcb44`, `e81c831`): the log showed hands on the pool floor throwing the Kong
  at 3-6 m/s (land throws), and the reach/pull split used the pitched look, so looking down at
  the water turned a level reach into a backwards push (unit stroke: 0.97 m/s against 1.82).
  The reach is now judged by the look's heading or a clearly straightening arm (MonkeSwim, a
  GPL-3.0 Gorilla Tag mod, steers by the stroke the same way), and push-offs in water are
  pushes (2.5 m/s at most, no jump multiplier). Stroke speeds otherwise unchanged.
- **A 2D/3D button** (`36881d2`): a left stick tap (under 0.4 s; holding still opens the
  checklist) flips the cutscene on now between 3D and the flat screen, remembered per cutscene
  (map + the game's cutscene index, 0x807476F4) in `cutscene-views.txt` next to vr.toml.
- **"Some animations I know can be 3D aren't"** (`7c1342b`): the main menu's jungle was on the
  3D cinema screen. It's now around you, its barrels world-locked 2 m ahead; the same tap puts
  it back on the screen (remembered).
- **A camera snap half a second after a new shot** (`d53fba0`): the game's own camera swings
  about 27 degrees in three game frames 0.45 s after a cut; medium smoothing's 0.06 s follower
  passed that on (4 degrees a headset frame). Immersive cutscenes use a 0.25 s follower (1.1).
- Not changed: the pause still holds the last 3D frame (DK64 stops drawing the world while
  paused; drawing it live needs the main loop's paused branch patched). Transition times in the
  log match the game's own black load screens (no camera drawn for ~1 s).
- PC side: WiVRn's dashboard has no start button (v26.9's QML: only a server switch). Its
  Settings page has "Autostart application", which can be set to Start DK64.

### D57. Round 5, continued: a Start DK64 button on WiVRn's PC dashboard, a live paused world
- **The PC dashboard's button** (`dca2361`, `3a7117b`): WiVRn's dashboard (flatpak, Qt/Kirigami)
  has no start button, and its QML sits in its binary ahead of every import path, so
  `QML_IMPORT_PATH` can't replace its pages (tried: the engine resolves its module from
  `qrc:/qt/qml` first). What it does take from outside is the Qt Quick Controls style: it picks
  KDE's only when `QT_QUICK_CONTROLS_STYLE` is unset. `tools/play.sh` starts it with the
  `Dk64vr` style (`tools/wivrn-button`): KDE's style for every control (qmldir `import
  org.kde.desktop`) except `ApplicationWindow`, which is the same window plus a Start DK64
  button bottom right on the main page, enabled while a headset is connected and no VR app
  runs. `KIRIGAMI_FORCE_STYLE=org.kde.desktop` keeps Kirigami's KDE theme. QML can't start a
  program, and the dashboard is sandboxed, so the button opens a `dk64vr:start` link; the desktop
  portal runs `tools/wivrn-button/url-handler.sh` on the host (registered by
  `tools/install-play.sh`), which starts the game like the headset lobby's Start DK64 and acts on
  nothing else. Started from the app menu, WiVRn shows its stock dashboard.
  `tools/wivrn-button/test.sh` runs the real dashboard on a virtual X display with the button
  pressing itself on `dk64vr:test`; the dashboard passes its arguments on to WiVRn's server, so
  the test switch is in the copied QML, not an argument.
- **Look around while paused** (`41c7898`, `pause_live`, on): DK64 draws 7 calls an eye while
  paused against 334 in play, so there's nothing to draw from the paused frames themselves. RT64
  (`rt64-worldhold.extra.patch`) now keeps the last game frame that drew a world (24 or more
  calls under the camera) out of its workload ring and, while the host sets
  `VrFrame::holdWorld` (the floating pause menu), draws it for each display frame's eyes,
  matched against itself so nothing moves; each new pause frame still gives the HUD layer from a
  left-eye pass of its own. The ring is 5 (one kept, RT64's 4 left: with 4 the writer deadlocked
  at the boot menu, its unfinished slot counting as not written); the writer skips the kept slot
  and the reader follows the order written (`nextCursor`). The kept frame is drawn with the
  newest frame number so the texture cache doesn't age its textures out (checked 20 s in).
