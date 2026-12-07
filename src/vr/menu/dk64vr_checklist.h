#pragma once
// The headset checklist (D47-D50), for the VR menu's Checklist tab. Generated from the vault's
// headset-checklist note; the ids are stable, so ticks saved in checklist.txt survive edits that
// only add items at the end of a section.

namespace dk64vr::menu {

struct ChecklistItem {
    const char *id;    // "s<section>-<item>"
    const char *text;  // RML-escaped
    const char *where; // the section, and the fix it checks
};

static const ChecklistItem kChecklist[] = {
    { "s0-0", "Quest on the PC's wired network (192.168.68.x), not \"cmesh\" (or wired USB)", "Before you start" },
    { "s0-1", "dk64vr builds and starts; WiVRn connects; Enter starts the game", "Before you start" },
    { "s0-2", "Settings at their defaults (VR menu → Defaults), except what a step says", "Before you start" },
    { "s0-3", "A save that has started training (not \"Unlock everything\": that hides the training barrels)", "Before you start" },
    { "s0-4", "A save with Rambi's crate and a static blast barrel nearby if you have one", "Before you start" },
    { "s1-0", "Title and file select show on the flat panel, no flicker", "Boot, menus and the 2D/3D switch" },
    { "s1-1", "Loading into DK Isles switches to 3D once, with one short blink (no double blink)", "Boot, menus and the 2D/3D switch" },
    { "s1-2", "Walk through a loading zone: the world holds, fades to black, comes back once", "Boot, menus and the 2D/3D switch" },
    { "s1-3", "Pause menu: world dims, panel in front; unpause back to 3D once", "Boot, menus and the 2D/3D switch" },
    { "s1-4", "Open/close the pause menu fast 10 times: never stuck half-faded, never a flash of 3rd person", "Boot, menus and the 2D/3D switch" },
    { "s1-5", "Recomp menu (View): panel in front of the dimmed world; close it — the world doesn't turn (look 60–90° to the side before closing; D49)", "Boot, menus and the 2D/3D switch" },
    { "s1-6", "Open/close the recomp menu 10 times quickly while swimming: you stay put, nothing turns", "Boot, menus and the 2D/3D switch" },
    { "s1-7", "Open the recomp menu during a map load: note how dark it is (60% dim vs black is a known judgment call)", "Boot, menus and the 2D/3D switch · known" },
    { "s1-8", "A cutscene (enter a level): cinema/immersive as set, one blink in, one blink out", "Boot, menus and the 2D/3D switch" },
    { "s1-9", "Try 72, 90 and 120 Hz (refresh_rate): at each, map changes and cutscenes switch once, no flicker", "Boot, menus and the 2D/3D switch · D49 fix" },
    { "s1-10", "Check the log for mode: / cinema: lines in pairs under 0.2 s apart (there should be none)", "Boot, menus and the 2D/3D switch" },
    { "s1-11", "First scene: line after boot says a few seconds, not a huge number", "Boot, menus and the 2D/3D switch · D49 fix" },
    { "s2-0", "Hands rest on the ground and hold you up; push down lifts you", "Arm locomotion basics" },
    { "s2-1", "Row along the ground: you move; throws carry you", "Arm locomotion basics" },
    { "s2-2", "Throw up off the ground: you jump (A press), land, no slide-on", "Arm locomotion basics" },
    { "s2-3", "Throw onto ground under a low walkway/platform: you stop within a moment", "Arm locomotion basics · D49 fix" },
    { "s2-4", "Throw at a wall: you stop at it, no sliding along it forever", "Arm locomotion basics" },
    { "s2-5", "Smack the ground hard: you rise over a few frames, no big pop", "Arm locomotion basics" },
    { "s2-6", "Hands let go of ledge sides; climbing a ledge by pulling down", "Arm locomotion basics" },
    { "s2-7", "Both controllers held together (same spot): nothing odd", "Arm locomotion basics" },
    { "s2-8", "Cover one controller's sensors / put it behind your back: no sudden pull or throw when it comes back", "Arm locomotion basics" },
    { "s2-9", "Cover the headset's cameras for a second (tracking loss): view and heading come back where they were", "Arm locomotion basics · D49 fix" },
    { "s3-0", "Snap turn mid-throw: you keep flying (before: dropped straight down)", "Turning · D49 fix" },
    { "s3-1", "Snap turn while standing with a hand on the floor: the hand lets go cleanly, no drag", "Turning · D49 fix" },
    { "s3-2", "Smooth turn (turn_mode smooth) while rowing: rowing still moves you and throws work", "Turning · D49 fix" },
    { "s3-3", "Smooth turn with a hand held on the floor: no buzzing haptics, no drag, no throw", "Turning · D49 fix" },
    { "s3-4", "Smooth turn while swimming: strokes still swim (before: dead stop)", "Turning · D49 fix" },
    { "s3-5", "Smooth turn while grip-climbing a tree: still holds", "Turning · D49 fix" },
    { "s3-6", "Snap turn while swimming: the glide carries on", "Turning · D49 fix" },
    { "s4-0", "Recentre standing: view at the Kong's eye height", "Fixed height and crouching" },
    { "s4-1", "Recentre on tiptoe, then stand normally: same height (not raised)", "Fixed height and crouching" },
    { "s4-2", "Recentre crouched, then stand: same height", "Fixed height and crouching" },
    { "s4-3", "Recentre in different spots of the room, five times: height always the same", "Fixed height and crouching" },
    { "s4-4", "Crouch all the way to the floor: the view stops just over the game floor, never inside it", "Fixed height and crouching" },
    { "s4-5", "Crouch on a slope, a step edge, a ledge edge: still never inside the floor", "Fixed height and crouching" },
    { "s4-6", "Duck to crouch as Tiny and as Diddy", "Fixed height and crouching" },
    { "s4-7", "Duck to crouch as DK, Lanky, Chunky", "Fixed height and crouching" },
    { "s4-8", "Crouched low: the HUD is still in front of you, not up out of view", "Fixed height and crouching · D49 fix" },
    { "s4-9", "Crouched low: the hands still line up with your real hands", "Fixed height and crouching" },
    { "s4-10", "Walk 2 m in your room, then crouch: still held over the floor under your eyes", "Fixed height and crouching" },
    { "s4-11", "Stand in a lift/moving platform while crouched: eyes don't sink into the floor", "Fixed height and crouching" },
    { "s4-12", "Seated mode (if you use it): view height sensible", "Fixed height and crouching" },
    { "s5-0", "Jump into deep water: you float at the surface, eyes just above it", "Swimming" },
    { "s5-1", "Breaststroke: you swim forward, speed builds, glides", "Swimming" },
    { "s5-2", "One arm only: you swim (and turn a little)", "Swimming" },
    { "s5-3", "Tiny strokes: little or nothing; big fast strokes: up to the cap, not past it much", "Swimming" },
    { "s5-4", "Look down and stroke: you dive; look up: you rise", "Swimming" },
    { "s5-5", "Stroke into a wall: you stop there, no shooting along it after", "Swimming · D48 fix" },
    { "s5-6", "Swim up into an underwater tunnel roof, then out from under it: no sudden shoot up", "Swimming · D49 fix" },
    { "s5-7", "At the surface by a bank: push down on the bank with a hand: you climb out", "Swimming · D49 fix" },
    { "s5-8", "Walk into shallow water (river edge, Japes): you walk, not swim; step off an underwater ledge: you fall", "Swimming · D49 fix" },
    { "s5-9", "Swim into the shallows from deep water: you stand up and walk", "Swimming" },
    { "s5-10", "Leave water mid-stroke and get back in: the first stroke goes the way you pull", "Swimming" },
    { "s5-11", "Throw yourself into deep water from high up: note how far you plunge (judgment call)", "Swimming · known" },
    { "s5-12", "Swim with grips on (swim_grip): only closed grips stroke", "Swimming" },
    { "s5-13", "Swim strength at 0.2, 1.17 and 4.0: note the feel (0.2 may not move at all — known)", "Swimming · known" },
    { "s5-14", "Walk backwards in your room while swimming: note it (counts as a stroke — known)", "Swimming · known" },
    { "s5-15", "Dive deeper than ~45 units: note the eye drop (known)", "Swimming · known" },
    { "s5-16", "Open the recomp menu mid-swim, close it: you stay put, no turn", "Swimming" },
    { "s5-17", "Swim as each Kong", "Swimming" },
    { "s6-0", "Walk into a Tag Barrel: it takes you; lean to turn; fling up = A gets you out", "Barrels" },
    { "s6-1", "Swing/throw into a Tag Barrel from the air", "Barrels" },
    { "s6-2", "Get out, walk away: you don't walk straight back in", "Barrels" },
    { "s6-3", "Galleon lobby Tag Barrel: no Z press while inside", "Barrels" },
    { "s6-4", "Bonus barrel: walk in, its game starts; win it; you're not put straight back into the game", "Barrels · D49 fix" },
    { "s6-5", "Bonus barrel: lose its game; it doesn't restart on its own", "Barrels · D49 fix" },
    { "s6-6", "Training barrel (save that started training): walk in, game starts; finish; no restart", "Barrels" },
    { "s6-7", "Helm bonus barrel", "Barrels" },
    { "s6-8", "Strong Kong / Hunky Chunky / Mini Monkey / Orangstand Sprint / Rocketbarrel barrels (right Kong)", "Barrels" },
    { "s6-9", "Baboon Blast: first barrel isn't treated as a hang; blast through", "Barrels" },
    { "s6-10", "A static blast barrel: no Z press / let-go while in it", "Barrels · D49 fix" },
    { "s6-11", "Rambi crate (DK) / Enguarde crate (Lanky): transform works, no Z press", "Barrels · D49 fix" },
    { "s6-12", "A barrel near water: get out into the water, then hang from a ledge: the hang isn't treated as a barrel", "Barrels · D49 fix" },
    { "s6-13", "A barrel on a ledge: can you get in from below? (judgment call)", "Barrels · known" },
    { "s6-14", "Carrying something into a barrel: note what happens (judgment call)", "Barrels · known" },
    { "s6-15", "Pick something up (grip near it) right before entering a barrel: no B held the whole time", "Barrels · D49 fix" },
    { "s7-0", "Grip a tree and climb hand over hand", "Climbing with grips" },
    { "s7-1", "Climb to the top of a tree: the grips stop holding at the top, not above it", "Climbing with grips · D49 fix" },
    { "s7-2", "A leaning trunk: you can still climb it (40-unit leeway beside it)", "Climbing with grips" },
    { "s7-3", "Ladders and poles: same", "Climbing with grips" },
    { "s7-4", "Ledges the game latches onto: note whether you can climb past the top (known gap)", "Climbing with grips · known" },
    { "s7-5", "Hold a grip, open the recomp menu, close it with the grip still held: you don't hang in mid-air", "Climbing with grips · D49 fix" },
    { "s7-6", "Grip-climb, then a warp/loading zone with the grip held: no mid-air hold after", "Climbing with grips" },
    { "s7-7", "Vines: the game swings you; grips don't fight it", "Climbing with grips" },
    { "s8-0", "Punch, double punch, gun draw/fire/holster, oranges, instrument, Simian Slam, twirl", "Gestures and abilities" },
    { "s8-1", "Gorilla Gone (Chunky) and an instrument pad with real_arms off: nothing odd", "Gestures and abilities" },
    { "s8-2", "Tag Anywhere (if on): swaps fine", "Gestures and abilities" },
    { "s9-0", "Arms show and follow the controllers for DK, Diddy, Lanky, Tiny, Chunky", "Real arms" },
    { "s9-1", "Gorilla Gone pad (Chunky) / instrument pad: the box arms come back, no weird bones", "Real arms · D49 fix" },
    { "s9-2", "No streaks across the view; note thickness/colour (known)", "Real arms · known" },
    { "s9-3", "Hand right at your shoulder: note the forearm gap (known)", "Real arms · known" },
    { "s9-4", "Toggle real_arms off and on while playing: no leftovers", "Real arms" },
    { "s9-5", "Start a first-person cutscene (Cranky's), disconnect the headset: in flat play the Kong is visible", "Real arms · D49 fix" },
    { "s10-0", "Change a few sliders, restart: they stuck", "Settings" },
    { "s10-1", "In-headset world-scale/camera nudge (grip + stick): saved; nothing else in vr.toml changed", "Settings · D49 fix" },
    { "s10-2", "Defaults button: everything back", "Settings" },
    { "s10-3", "(Optional) run with LC_ALL=de_DE.UTF-8 dk64vr: settings keep their values, vr.toml keeps dots", "Settings · D49 fix" },
    { "s11-0", "30+ minutes in one session: no slowdown, no drift in height or heading", "Long play" },
    { "s11-1", "A full level (Japes): note anything that breaks immersion", "Long play" },
    { "s11-2", "Clean exit (Ctrl-C / quit): no hang", "Long play" },
};

constexpr int kChecklistCount = int(sizeof(kChecklist) / sizeof(kChecklist[0]));

// The ticks: loaded from a file once, saved there on every change (one id per line).
void checklistLoad(const char *path);
bool checklistDone(const char *id);
void checklistSet(const char *id, bool done);
void checklistClear();
int checklistDoneCount();

}
