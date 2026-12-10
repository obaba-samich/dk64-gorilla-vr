// Arm locomotion in the game.
//
// Each game frame, before the actors update:
//   1. read the controllers from the host (metres, play space),
//   2. turn them into world units around the body, with the body's heading,
//   3. run the locomotion core (src/vr/loco/gtl.c) against DK64's own floors,
//   4. leave the resulting displacement for the player's movement step to apply.
// The player's movement step (func_global_asm_806651FC, patched below) applies that displacement
// in place of the game's own while a hand holds on, so DK64's wall and floor passes, loading
// zones and triggers all see an ordinary move. With no hand holding, the game's own gravity,
// jumping, slopes and landing run as usual. A release asks the host to press A for a jump and
// then swaps the jump's speed for the throw's.
//
// After the frame we publish where the head and hands ended up, for the camera and hand drawing.
#include "common_structs.h"
#include "vr_state.h"
#include "vr_gorilla.h"
#include "../src/vr/loco/gtl.h"
#include "../src/vr/loco/gesture.h"

extern u8 is_cutscene_active;
extern u8 cc_number_of_players;
extern u8 current_character_index[];

// floor under x,z below y (and the surface/water it found, read right after)
u8 func_global_asm_8066635C(Actor *arg0, f32 x, f32 y, f32 z, f32 *arg4);
u8 func_global_asm_80666AE0(void);
void func_global_asm_80666AC4(s16 *yaw, s16 *pitch);   // collisionGetFloorTilt: the last floor's tilt
// actorAppendCallback (target, source, event, subtype, ...): 0x2000 subtype 1 is "picked up",
// subtype 0 "let go"; actorAppendLaunch (source, target, yaw, speedY, speedXZ): thrown
void func_global_asm_80679200(Actor *target, Actor *source, s32 event, u8 subtype, s32 arg4, void *payload);
s32 func_global_asm_80714464(void);
void func_global_asm_8067A784(Actor *source, Actor *target, s16 yaw, f32 speed_y, s16 speed_xz);
u8 func_global_asm_8066715C(f32 *arg0);
// sin and cos of a 0..4095 heading
f32 func_global_asm_80612794(s16 arg0);
f32 func_global_asm_80612790(s16 arg0);
// collisionTestSphere (newer decomp, 70FD0_collision_geometry.c): does a sphere touch a wall (the
// map's wall triangles, and objects' with testSlots)? The arc it returns is the headings the
// sphere can still move in; the camera pushes itself out along the arc's middle.
u8 func_global_asm_80671E00(f32 x, f32 y, f32 z, f32 radius, s16 *arc_min, s16 *arc_max, u8 test_slots, u16 boundary_mode);

s32 vr_current_scene(void);
extern Maps current_map;

// Maps where the player rides something the arms can't drive: the third-person VR camera and
// the stick take over (docs/DECISIONS.md).
static s32 vr_vehicle_map(void) {
    switch (current_map) {
        case MAP_JAPES_MINECART:
        case MAP_FUNGI_MINECART:
        case MAP_CASTLE_MINECART:
        case MAP_MINECART_MAYHEM_EASY:
        case MAP_MINECART_MAYHEM_NORMAL:
        case MAP_MINECART_MAYHEM_HARD:
        case MAP_AZTEC_BEETLE_RACE:
        case MAP_CAVES_BEETLE_RACE:
        case MAP_FACTORY_CAR_RACE:
        case MAP_CASTLE_CAR_RACE:
        case MAP_GALLEON_SEAL_RACE:
        case MAP_GALLEON_PUFFTOSS:
        case MAP_KROOL_FIGHT_DIDDY_PHASE:
            return 1;
        default:
            return 0;
    }
}

// ---------------------------------------------------------------------------------------------
// small maths, no libc here

#define VR_PI 3.14159265f
#define VR_TWO_PI 6.28318531f

static f32 vr_sqrt(f32 x) {
    return x > 0.0f ? __builtin_sqrtf(x) : 0.0f;
}

static f32 vr_wrap(f32 a) {
    while (a > VR_PI) {
        a -= VR_TWO_PI;
    }
    while (a < -VR_PI) {
        a += VR_TWO_PI;
    }
    return a;
}

// Good to about 1e-4, plenty for headings.
static f32 vr_sin(f32 a) {
    f32 a2;
    a = vr_wrap(a);
    if (a > 0.5f * VR_PI) {
        a = VR_PI - a;
    } else if (a < -0.5f * VR_PI) {
        a = -VR_PI - a;
    }
    a2 = a * a;
    return a * (1.0f - a2 / 6.0f * (1.0f - a2 / 20.0f * (1.0f - a2 / 42.0f * (1.0f - a2 / 72.0f))));
}

static f32 vr_cos(f32 a) {
    return vr_sin(a + 0.5f * VR_PI);
}

static f32 vr_atan2(f32 y, f32 x) {
    f32 ax = x < 0 ? -x : x, ay = y < 0 ? -y : y, a, s, r;
    if (ax < 1e-9f && ay < 1e-9f) {
        return 0.0f;
    }
    a = (ax < ay) ? ax / ay : ay / ax;
    s = a * a;
    r = ((-0.0464964749f * s + 0.15931422f) * s - 0.327622764f) * s * a + a;
    if (ay > ax) {
        r = 0.5f * VR_PI - r;
    }
    if (x < 0) {
        r = VR_PI - r;
    }
    if (y < 0) {
        r = -r;
    }
    return r;
}

// Game headings: 0..4095 is a full turn, forward is (sin, cos) in x/z.
static s16 vr_heading_to_game(f32 yaw) {
    s32 h = (s32)(vr_wrap(yaw) * (4096.0f / VR_TWO_PI));
    return (s16)(h & 0xFFF);
}

static f32 vr_game_to_heading(s16 h) {
    return (f32)(h & 0xFFF) * (VR_TWO_PI / 4096.0f);
}

// ---------------------------------------------------------------------------------------------
// DK64's collision as a sphere sweep for the locomotion core.
//
// The game answers "what is the highest floor under x,z below height y" (the same query the
// camera and actors use), and reports the floor's surface and the water level after it. Floors
// cover the ground, slopes, platform tops, ledges and roofs. From that:
//   - a sphere whose bottom dips under the floor below it is touching that floor;
//   - a sphere that moves sideways into a spot whose floor top sits above its bottom (but not
//     too far above, or it is an overhang) has run into the side of a step, ledge or box: a wall.
// Room walls (flat, nothing on top) come from the game's own wall test: vr_wall_touching.

typedef struct VrSweepCtx {
    Actor *player;
    f32 wall_window;   // how far above a sphere a floor top can be and still count as a wall
} VrSweepCtx;

static VrSweepCtx vr_sweep_ctx;
static u8 vr_last_surface;
static s16 vr_last_tilt;   // the last floor's tilt pitch (0x400 flat, 4096 to a turn)

static s32 vr_floor_at(Actor *player, f32 x, f32 z, f32 from_y, f32 *out) {
    f32 y = from_y;
    u8 found = func_global_asm_8066635C(player, x, from_y, z, &y);
    vr_last_surface = func_global_asm_80666AE0();
    {
        s16 yaw = 0;
        vr_last_tilt = 0x400;
        func_global_asm_80666AC4(&yaw, &vr_last_tilt);
    }
    if (!found || y > from_y) {
        return 0;
    }
    *out = y;
    return 1;
}

// Surface 0xC is the game's slippery floor (ice and slides: it gets the slide sound and keeps
// a slide going above 40 speed; decomp playerStateEnterSlideBrake, playerUpdateSlopeSlidePhysics).
// Hands slide on it, and on the slopes the game slides the Kong down: a floor triangle more than
// 45 degrees steep (collisionTriangleSlopeClass's steep class; its tilt pitch is 0x400 when flat,
// so under 0x200 or over 0x600). They used to grip there like on flat ground, so the slopes and
// the sides of slides the Kong can't walk up climbed by hand. Everything else grips fully.
#define VR_SURFACE_SLIPPERY 0xC

static f32 vr_surface_slip(u8 surface, s16 tilt) {
    s32 pitch = tilt & 0xFFF;
    if (surface == VR_SURFACE_SLIPPERY || pitch < 0x200 || pitch > 0x600) {
        return 0.85f;
    }
    return 0.0f;
}

// Walls: the game's own wall test (the user: hands went through room walls, so they were never
// felt or climbed; the floor query only ever saw floors and the sides of steps). Its normal is
// the middle of the arc the sphere can still move in, flat; with no arc (deep in, a corner) the
// way we came.
static s32 vr_walls_on = 1;
static u32 vr_wall_hits;   // wall contacts, for the logs

static s32 vr_wall_touching(gtl_vec3 p, gtl_vec3 came_from, f32 r, gtl_hit *hit) {
    s16 amin = 0, amax = 0xFFF, mid;
    f32 nx, nz, l;
    if (!vr_walls_on || !func_global_asm_80671E00(p.x, p.y, p.z, r, &amin, &amax, 1, 0)) {
        return 0;
    }
    amin &= 0xFFF;
    amax &= 0xFFF;
    if (!(amin == 0 && amax == 0xFFF) && amin != amax) {
        if (amax >= amin) {
            mid = (s16)((amin + amax) >> 1);
        } else {
            mid = (s16)(((amin + amax + 0x1000) >> 1) & 0xFFF);
        }
        nx = func_global_asm_80612794(mid);
        nz = func_global_asm_80612790(mid);
    } else {
        nx = came_from.x - p.x;
        nz = came_from.z - p.z;
    }
    l = vr_sqrt(nx * nx + nz * nz);
    if (l < 1e-4f) {
        return 0;
    }
    hit->normal.x = nx / l;
    hit->normal.y = 0.0f;
    hit->normal.z = nz / l;
    hit->surface = 0xFE;   // (no floor surface: a wall)
    hit->slip = 0.0f;
    vr_wall_hits++;
    return 1;
}

// Is a sphere of radius r at p touching geometry? If so, fill the normal.
static s32 vr_touching(VrSweepCtx *c, gtl_vec3 p, gtl_vec3 came_from, f32 r, gtl_hit *hit) {
    f32 floor;
    f32 top = p.y + r + c->wall_window;
    if (!vr_floor_at(c->player, p.x, p.z, top, &floor)) {
        return vr_wall_touching(p, came_from, r, hit);
    }
    if (floor <= p.y - r) {
        return vr_wall_touching(p, came_from, r, hit);
    }
    hit->surface = vr_last_surface;
    hit->slip = vr_surface_slip(vr_last_surface, vr_last_tilt);
    if (floor > p.y - r + r * 1.5f) {
        // The floor top here is well above the sphere's bottom: we're in a step's side. Its
        // outward normal points to where the floor drops away: look around at the sphere's
        // radius. (Taking it from the way we came trapped hands: every move read as "in".)
        static const f32 dirs[8][2] = { { 1, 0 }, { -1, 0 }, { 0, 1 }, { 0, -1 },
            { 0.7071f, 0.7071f }, { -0.7071f, 0.7071f }, { 0.7071f, -0.7071f }, { -0.7071f, -0.7071f } };
        f32 nx = 0.0f, nz = 0.0f, l, f2;
        s32 k;
        for (k = 0; k < 8; k++) {
            f32 qx = p.x + dirs[k][0] * r * 1.5f, qz = p.z + dirs[k][1] * r * 1.5f;
            if (!vr_floor_at(c->player, qx, qz, top, &f2) || f2 <= p.y - r * 0.5f) {
                nx += dirs[k][0];
                nz += dirs[k][1];
            }
        }
        l = vr_sqrt(nx * nx + nz * nz);
        if (l < 1e-3f) {
            // deep inside: fall back to the way we came
            nx = came_from.x - p.x;
            nz = came_from.z - p.z;
            l = vr_sqrt(nx * nx + nz * nz);
            if (l < 1e-4f) {
                return 0;
            }
        }
        hit->normal.x = nx / l;
        hit->normal.y = 0.0f;
        hit->normal.z = nz / l;
    } else {
        // a floor: slope normal from two neighbouring samples
        f32 e = r * 0.5f, fx, fz;
        f32 nx = 0.0f, nz = 0.0f, l;
        if (vr_floor_at(c->player, p.x + e, p.z, top, &fx)) {
            nx = -(fx - floor) / e;
        }
        if (vr_floor_at(c->player, p.x, p.z + e, top, &fz)) {
            nz = -(fz - floor) / e;
        }
        l = vr_sqrt(nx * nx + 1.0f + nz * nz);
        hit->normal.x = nx / l;
        hit->normal.y = 1.0f / l;
        hit->normal.z = nz / l;
    }
    return 1;
}

static int vr_sweep(void *user, gtl_vec3 a, gtl_vec3 b, float r, gtl_hit *hit) {
    VrSweepCtx *c = (VrSweepCtx *)user;
    gtl_vec3 d, p, prev;
    f32 len, lo, hi;
    s32 steps, i, k;

    d.x = b.x - a.x; d.y = b.y - a.y; d.z = b.z - a.z;
    len = vr_sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
    steps = (s32)(len / (r * 0.75f)) + 1;
    if (steps > 12) {
        steps = 12;
    }
    {
        // Starting inside the side of a step or ledge (floor top above us here): a side's
        // normal is taken from the way we came, so any move would read as "further in" and a
        // hand could never let go. Let whatever starts in there move out freely.
        f32 floor;
        if (vr_floor_at(c->player, a.x, a.z, a.y + r + c->wall_window, &floor) && floor > a.y - r + r * 1.5f) {
            return 0;
        }
    }
    prev = a;
    for (i = 1; i <= steps; i++) {
        f32 t = (f32)i / (f32)steps;
        p.x = a.x + d.x * t; p.y = a.y + d.y * t; p.z = a.z + d.z * t;
        if (vr_touching(c, p, prev, r, hit)) {
            // moving away from what we are already in is not a hit
            if (i == 1 && (d.x * hit->normal.x + d.y * hit->normal.y + d.z * hit->normal.z) >= 0.0f) {
                return 0;
            }
            // narrow down where along the segment we first touch
            lo = (f32)(i - 1) / (f32)steps;
            hi = t;
            for (k = 0; k < 4; k++) {
                gtl_hit tmp;
                f32 m = 0.5f * (lo + hi);
                gtl_vec3 q;
                q.x = a.x + d.x * m; q.y = a.y + d.y * m; q.z = a.z + d.z * m;
                if (vr_touching(c, q, prev, r, &tmp)) {
                    hi = m;
                } else {
                    lo = m;
                }
            }
            hit->t = lo;
            return 1;
        }
        prev = p;
    }
    return 0;
}

// ---------------------------------------------------------------------------------------------
// state

static gtl_state vr_loco;
static gtl_params vr_params;
static gtl_world vr_world;
static VrHands vr_hands;
static VrBody vr_body;
static s32 vr_active;              // arm locomotion drove the player this frame
static s32 vr_hide_body = 1;       // first person: don't draw the player's own model
extern Actor *actor_list[256];
extern s16 actor_count;
static Actor *vr_barrel_target;    // the barrel the body went into
static s32 vr_barrel_hold;         // frames the game gets to pull the Kong into it
static s32 vr_in_water;
static f32 vr_yaw;                 // body heading (radians, game convention)
static Actor *vr_rot_player;       // the player whose y_rotation post_frame last set from the head
static s16 vr_rot_set;             // ... and what it set it to
static f32 vr_height;              // eyes above the feet at the recentre pose, world units
static f32 vr_ws = 26.0f;          // game units per metre this frame (see vr_setup_params)
static s32 vr_initialised;
static Actor *vr_player_seen;
static u32 vr_frame;

// For the movement patch: what to add to the player this frame.
static s32 vr_drive;               // 1 = replace the game's move with vr_disp
static gtl_vec3 vr_disp;

// A throw the arms own: after letting go, the locomotion core flies the body itself (momentum,
// gravity, sliding, hitting walls) instead of handing the game a jump or a run speed it would
// brake away. It ends on landing and slowing down, a hand grabbing something, water, or the
// game taking the player over (a hit, a slam, a vine, a barrel...).
#define VR_STATE_NORMAL 0x0C   // player states, see the note above vr_in_tag_barrel
#define VR_STATE_AIR 0x1E      // off the ground (seen falling, and while the hands hold the body up)
static s32 vr_launch_count;        // bumps on upward throws: the host presses A for the jump
static s32 vr_flying;
static s32 vr_fly_frames;
static s32 vr_fly_unseen_ground;   // frames the game has had the flying Kong on ground the core doesn't see
static u8 vr_fly_states[8];        // player states that belong to this throw
static s32 vr_fly_state_count;
static gtl_vec3 vr_fly_expect;     // where the throw put the body, to see the game push it back
#define VR_FLY_GRAVITY 9.8f        // m/s^2 at the world scale (Gorilla Tag uses Earth's)
#define VR_FLY_STOP 0.35f          // m/s: on the ground and slower than this, the game takes over

static gtl_vec3 vr_swim_expect;    // where last frame's swimming put the body
static s32 vr_swim_expect_valid;

// The game's own collision moved the body from where the core left it (expect) to where it is
// now (at): whatever speed went into that push-back goes, sideways only.
static void vr_lose_speed_into_walls(gtl_vec3 at, gtl_vec3 expect) {
    gtl_vec3 *v = &vr_loco.velocity;
    f32 cx = at.x - expect.x, cz = at.z - expect.z;
    f32 l = vr_sqrt(cx * cx + cz * cz);
    if (l > 0.25f) {
        f32 into = (v->x * cx + v->z * cz) / l;
        if (into < 0.0f) {
            v->x -= cx / l * into;
            v->z -= cz / l * into;
        }
    }
}

static void vr_fly_end(const char *why) {
    if (vr_flying) {
        recomp_printf("[vr-loco] throw over (%s) after %d frames\n", why, vr_fly_frames);
    }
    vr_flying = 0;
}

static s32 vr_fly_state_ok(u8 st) {
    s32 i;
    if (st == VR_STATE_NORMAL || st == VR_STATE_AIR) {
        return 1;
    }
    for (i = 0; i < vr_fly_state_count; i++) {
        if (vr_fly_states[i] == st) {
            return 1;
        }
    }
    if (vr_fly_frames <= 8 && vr_fly_state_count < 8) {
        // the jump the host's A press starts, and its first air states
        vr_fly_states[vr_fly_state_count++] = st;
        return 1;
    }
    return 0;
}

// Gestures (src/vr/loco/gesture.c, compiled in through vr_loco_core.c).
static gst_state vr_gst;
static gst_params vr_gst_params;
static gst_output vr_gst_out;
static s32 vr_tag_buzz;            // buzz both hands this frame (a gesture or a Kong swap)

// Raw fields the recomp's structs only name as unknowns (offsets from the DK64 decompilation's
// include/actor.h): actor contact flags (bit 0 on the ground, bit 1 in water) and the player
// state's gun-drawn byte.
#define VR_ACTOR_CONTACT(a) (*(u16 *)((u8 *)(a) + 0x6A))
#define VR_ACTOR_CUSTOM(a) (*(void **)((u8 *)(a) + 0x174))
#define VR_PLAYER_GUN_DRAWN(ps) (*((u8 *)(ps) + 0x8C))

static s32 vr_gun_drawn(Actor *player) {
    void *ps = VR_ACTOR_CUSTOM(player);
    return ps != NULL && VR_PLAYER_GUN_DRAWN(ps) != 0;
}

static f32 vr_sweep_sqrt(f32 v) {
    return vr_sqrt(v);
}

// Kong body tuning (units at DK's scale; the actor's model scale adjusts them).
typedef struct VrKongBody {
    f32 height;       // feet to eyes
    f32 radius;       // body sphere
    f32 arm;          // arm reach multiplier
    f32 launch;       // launch multiplier
} VrKongBody;

static const VrKongBody vr_kong_bodies[5] = {
    { 21.0f, 5.0f, 1.00f, 1.00f },  // DK: the baseline
    { 16.0f, 4.0f, 0.95f, 1.15f },  // Diddy: lighter, faster
    { 20.0f, 4.5f, 1.25f, 0.95f },  // Lanky: long arms
    { 15.0f, 3.8f, 0.90f, 1.10f },  // Tiny: small
    { 23.0f, 6.0f, 1.05f, 0.85f },  // Chunky: heavy
};

static const VrKongBody *vr_kong(void) {
    s32 k = current_character_index[0];
    if (k < 0 || k > 4) {
        k = 0;
    }
    return &vr_kong_bodies[k];
}

// Play space (metres, x right, y up, z back) to world units around the body heading.
static gtl_vec3 vr_play_to_world(const f32 v[3], f32 k) {
    gtl_vec3 o;
    f32 s = vr_sin(vr_yaw), c = vr_cos(vr_yaw);
    f32 fwd = -v[2] * k, right = v[0] * k;
    // forward = (sin, cos), right = (-cos, sin)
    o.x = s * fwd - c * right;
    o.y = v[1] * k;
    o.z = c * fwd + s * right;
    return o;
}

// Player states (Actor+0x154). Only numbers the recomp's own decomp confirms are used:
// 0x0C is plain movement (set after a Kong swap, after Mini Monkey ends, after the Ice Tomato
// game, each followed by func_global_asm_806CFF9C "resume"); 7 / 0xA / 0xB are the Tag Barrel's
// lean states (its input handler turns stick X into 0xA / 0xB). Climbing is found by behaviour
// instead (see vr_update_climb).
// (VR_STATE_NORMAL and VR_STATE_AIR are defined with the throw state above.)

// Player states: the DK64 randomizer's movement bitfield (common_structs.h, one bit per state)
// names them, and it lines up with every state seen headless: 12 idle, 13 walking, 30 falling,
// 43 rolling, 61 uncrouching, 66 in a Tag Barrel, 71-77 carrying, 78 / 79 swimming, 87 / 88 a
// vine, 89 / 90 climbing / leaving a tree or pole, 91 / 92 hanging on / pulling up a ledge, 93-98
// the gun out, 99 Diddy's rocketbarrel. (The newer decomp's handler names are off: its
// "ClimbTree" and "ClimbLadder" are idle and walking. Up to D54 this file took 13, 93 and 94 for
// climbs: walking and the gun froze the arms, and a let-go Z went off whenever the Kong walked.)
// The game holds the Kong on something: a Tag Barrel (66), a vine (87, 88), a tree or pole
// (89, 90), a ledge (91, 92), the rocketbarrel (99). The arms don't push it off; a closed grip
// climbs.
static s32 vr_state_climb(u8 st) {
    return st == 66 || (st >= 87 && st <= 92) || st == 99;
}
// The game runs the Kong itself: walking into a scene, a barrel's enter / leave and blasts, tag
// pads, knockbacks, death, exits, cutscene holds, dialogue. The arms stay out of it entirely.
static s32 vr_state_scripted(u8 st) {
    switch (st) {
        case 44: case 65: case 82: case 83: case 84: case 85: case 103: case 104:
        case 106: case 112: case 113: case 114: case 115: case 116: case 118: case 119: case 121:
        case 122: case 123: case 131: case 132: case 133: case 134:
            return 1;
        default:
            return 0;
    }
}
// Carrying something (a barrel, a boulder, a vase...): picking up, walking, putting down, throwing.
static s32 vr_state_carrying(u8 st) {
    return st >= 70 && st <= 77;
}

static Actor *vr_barrel_inside;   // the Tag Barrel the body went into (until the Kong is out again)
static s32 vr_barrel_map = -1;     // the map it was in
static Actor *vr_barrel_left;     // the barrel the Kong just came out of: no way back in until clear of it
static s32 vr_seen_map = -1;       // the map the last frame was in

static s32 vr_is_barrel(s32 type);

static s32 vr_in_tag_barrel(Actor *player) {
    u8 st = player->control_state;
    // Out again once the Kong is back on its feet or in the air, or in another map. Not on any
    // state but 66: some barrels pass the Kong through 67 on the way in (Galleon's lobby, headless),
    // which forgot the barrel, so the Kong sat in it as if climbing and got a let-go Z press.
    // Swimming (78, 79) or on a vine (87, 88, 99) is out too: left into water, the barrel was
    // remembered and the next frozen hang in that map read as being in it.
    if (current_map != vr_barrel_map || (vr_barrel_hold == 0 && (st == VR_STATE_NORMAL || st == VR_STATE_AIR
        || st == 78 || st == 79 || st == 87 || st == 88 || st == 99))) {
        if (vr_barrel_inside != NULL && current_map == vr_barrel_map) {
            vr_barrel_left = vr_barrel_inside;
        }
        vr_barrel_inside = NULL;
    }
    if (st == 66 && vr_barrel_inside == NULL) {
        // the game put the Kong in a barrel itself (a Baboon Blast starts in one, a fall can land
        // you in one): held at a barrel's centre counts as inside it, or the arms took it for a
        // frozen hang and pressed Z to let go
        s32 i, n = actor_count < 256 ? actor_count : 256;
        for (i = 0; i < n; i++) {
            Actor *a = actor_list[i];
            f32 dx, dz, dy;
            if (a == NULL || a == player || (u32)a == 0xFFFFFFFF || !vr_is_barrel(a->unk58)) {
                continue;
            }
            dx = player->x_position - a->x_position;
            dz = player->z_position - a->z_position;
            dy = player->y_position - a->y_position;
            if (dx * dx + dz * dz < 12.0f * 12.0f && dy > -30.0f && dy < 30.0f) {
                vr_barrel_inside = a;
                vr_barrel_map = current_map;
                recomp_printf("[vr-loco] the game has the Kong in a barrel (actor type %d)\n", a->unk58);
                break;
            }
        }
    }
    // 66 is also a frozen hang, so it only counts after the body went into a barrel (headless:
    // the barrel pulls the Kong to its centre, goes to state 1, and the Kong waits in 66)
    return st == 7 || st == 0xA || st == 0xB || (st == 66 && vr_barrel_inside != NULL);
}

static s32 vr_body_mode;
static s32 vr_scripted;            // the game runs the Kong itself this frame (vr_state_scripted)
static s32 vr_body_mode_logged = -1;
static s32 vr_hang_frames;         // frames off the ground with no vertical speed and no hand held
static f32 vr_pre_pos[3];          // the Kong before this frame's game update (vr_undo_game_grab)
static s32 vr_pre_state = -1;
static s32 vr_grab_undone;         // game grabs undone (logged now and then)
static s32 vr_grip_on_last;        // last frame a closed grip was on a climbable (no gun gesture)
static s32 vr_game_grab_state(s32 st);
static s32 vr_real_arms_wanted(void);
static u32 vr_arms_posed_frame;
static f32 vr_absf(f32 x);
static s32 vr_air_frames;          // frames off the ground with no hand on anything
static f32 vr_last_head[3];        // last frame's tracked head, to spot recentres
static s32 vr_surface_swim;        // swimming at the surface: paddle flat
static f32 vr_water_lift;          // eyes raised over the water while swimming at the surface
static s32 vr_climb_seen;          // frames since the game last held the Kong on something
static f32 vr_climb_x, vr_climb_z; // where that was
static s32 vr_grip_climbing;       // a grip holds on there
static s32 vr_grip_held[2];        // this hand held on last frame
static s32 vr_trees_map = -1;      // the map the climbables were last logged for
static s32 vr_climb_list_logged;
static s32 vr_diag_climb_placed;
static s32 vr_diag_swim_scan;         // diag_swim: next spot to look for water at (-1: done)
static f32 vr_climb_diag_y;

// The game's own list of climbables (trees, poles, ladders) in the map: each is a run of segments
// between two bones of an actor (type 0) or a prop (types 1, 2). Same layout as the decomp's
// Struct807FDCC0; func_global_asm_8072F59C walks it to find what the Kong can latch onto.
typedef struct VrClimbSeg {
    u8 bone0, bone1, pad2, pad3;
    f32 len, f8, fC;
    s16 s10, s12, s14, s16_;
    s8 off, p19, p1A, p1B;   // off != 0: segment not in use
} VrClimbSeg;
typedef struct VrClimbable {
    void *owner;
    u8 kind, u5, u6, segs;
    f32 f8, fC;
    s32 s10;
    f32 f14;
    u8 u18, p19, p1A, p1B;
    f32 f1C, range, range_swim, f28, f2C;
    u8 u30, u31, p32, p33;
    VrClimbSeg *seg;
    struct VrClimbable *next;
} VrClimbable;
extern VrClimbable *D_global_asm_807FDCC0;
extern u8 getBonePosition(Actor *actor, s32 boneIndex, f32 *x, f32 *y, f32 *z);
extern void func_global_asm_806335B0(s32 arg0, u8 arg1, s32 boneIndex, f32 *x, f32 *y, f32 *z);

static void vr_climb_bone(VrClimbable *c, s32 bone, f32 *x, f32 *y, f32 *z) {
    if (c->kind == 0) {
        getBonePosition((Actor *)c->owner, bone, x, y, z);
    } else {
        func_global_asm_806335B0((s32)c->owner, 1, bone, x, y, z);
    }
}

// Distance from a point to the nearest climbable in the map (1e9 when there are none);
// *count gets how many there are, *reach how close counts as on it (the game's own latch range
// for that one, at least 16).
static f32 vr_climbable_over;      // the last vr_climbable_dist_at's point: how far past the end of its segment
static f32 vr_climbable_dist_at(f32 px, f32 py, f32 pz, s32 *count, f32 *reach, f32 *at) {
    VrClimbable *c;
    f32 best = 1e18f, best_reach = 16.0f, best_over = 0.0f;
    s32 n = 0;
    for (c = D_global_asm_807FDCC0; c != NULL && n < 256; c = c->next) {
        s32 i;
        n++;
        if (c->owner == NULL || c->seg == NULL || c->kind > 2) {
            continue;
        }
        for (i = 0; i < c->segs && i < 32; i++) {
            f32 x1, y1, z1, x2, y2, z2, dx, dy, dz, t, l2, cx, cy, cz, d2;
            if (c->seg[i].off != 0) {
                continue;
            }
            vr_climb_bone(c, c->seg[i].bone0, &x1, &y1, &z1);
            vr_climb_bone(c, c->seg[i].bone1, &x2, &y2, &z2);
            dx = x2 - x1; dy = y2 - y1; dz = z2 - z1;
            l2 = dx * dx + dy * dy + dz * dz;
            t = l2 > 0.0001f ? ((px - x1) * dx + (py - y1) * dy + (pz - z1) * dz) / l2 : 0.0f;
            {
                f32 past = t < 0.0f ? -t : (t > 1.0f ? t - 1.0f : 0.0f);
                past *= vr_sqrt(l2);
                t = t < 0.0f ? 0.0f : (t > 1.0f ? 1.0f : t);
                cx = x1 + dx * t - px; cy = y1 + dy * t - py; cz = z1 + dz * t - pz;
                if (cx * cx + cy * cy + cz * cz < best) {
                    best_over = past;
                }
            }
            cx = x1 + dx * t - px; cy = y1 + dy * t - py; cz = z1 + dz * t - pz;
            d2 = cx * cx + cy * cy + cz * cz;
            if (d2 < best) {
                best = d2;
                if (at != NULL) {
                    at[0] = px + cx; at[1] = py + cy; at[2] = pz + cz;
                }
                best_reach = (c->range > 16.0f && c->range < 60.0f) ? c->range : 16.0f;
            }
        }
    }
    if (count != NULL) {
        *count = n;
    }
    if (reach != NULL) {
        *reach = best_reach;
    }
    vr_climbable_over = best_over;
    return best >= 1e17f ? 1e9f : vr_sqrt(best);
}

static f32 vr_climbable_dist(f32 px, f32 py, f32 pz, s32 *count, f32 *reach) {
    return vr_climbable_dist_at(px, py, pz, count, reach, NULL);
}
static s32 vr_tag_settled;          // (defined with Tag Anywhere below)

// Diagnostics (diag_vine, host phases 9 put on a vine / 10 hanging): at each round's start the Kong
// is put at the nearest vine, a little under its top, and the game catches it there; then when
// it got on, how long it stayed and when it came off after the grips opened.
static void vr_diag_vine(Actor *player, u8 st) {
    static s32 last_phase, on_frame, off_logged, placed;
    static u32 round_start;
    s32 phase = vr_hands.diag_climb;
    if (phase != 9 && phase != 10) {
        last_phase = phase;
        return;
    }
    if (phase == 9 && last_phase != 9 && vr_tag_settled > 30) {
        s32 i, n = actor_count < 256 ? actor_count : 256;
        Actor *best = NULL;
        f32 bd = 1e12f;
        for (i = 0; i < n; i++) {
            Actor *a = actor_list[i];
            f32 dx, dz;
            if (a == NULL || a == player || (u32)a == 0xFFFFFFFF || (a->unk58 != ACTOR_VINE && a->unk58 != ACTOR_VINE_BROWN)) {
                continue;
            }
            dx = a->x_position - player->x_position;
            dz = a->z_position - player->z_position;
            if (dx * dx + dz * dz < bd) {
                bd = dx * dx + dz * dz;
                best = a;
            }
        }
        placed = best != NULL;
        if (best != NULL) {
            player->x_position = best->x_position;
            player->z_position = best->z_position;
            player->y_position = best->y_position - 40.0f;
            vr_initialised = 0;
            recomp_printf("[vr-vine] put at a vine (type %d, %.0f away) at %.0f %.0f %.0f, map %d\n", best->unk58,
                vr_sqrt(bd), best->x_position, best->y_position, best->z_position, current_map);
        } else {
            recomp_printf("[vr-vine] no vine (types %d / %d) in map %d; %d actors:", ACTOR_VINE, ACTOR_VINE_BROWN, current_map, n);
            for (i = 0; i < n; i++) {
                Actor *a = actor_list[i];
                if (a != NULL && (u32)a != 0xFFFFFFFF) {
                    recomp_printf(" %d", a->unk58);
                }
            }
            recomp_printf("\n");
        }
        round_start = vr_frame;
        on_frame = -1;
        off_logged = 0;
    }
    if (placed && phase == 10) {
        s32 on = (st == 87 || st == 88);
        s32 f = (s32)(vr_frame - round_start);
        if (on && on_frame < 0) {
            on_frame = f;
            recomp_printf("[vr-vine] on the vine %d frames into the round (grips %.1f %.1f)\n", f, vr_hands.grip[0], vr_hands.grip[1]);
        }
        if (!on && on_frame >= 0 && !off_logged) {
            off_logged = 1;
            recomp_printf("[vr-vine] off the vine after %d frames on it (state %d, grips %.1f %.1f)\n", f - on_frame, st,
                vr_hands.grip[0], vr_hands.grip[1]);
        }
        if ((f % 15) == 0) {
            recomp_printf("[vr-vine] frame %d: state %d, grips %.1f %.1f, at %.0f %.0f %.0f\n", f, st, vr_hands.grip[0], vr_hands.grip[1],
                player->x_position, player->y_position, player->z_position);
        }
    }
    last_phase = phase;
}

// Diagnostics (diag_wall, host phases 6 press / 7 climb / 8 thrown): at the start of each round
// the Kong is stood 0.5 m from the nearest wall, facing it; then how far past the wall's face the
// hands and the body ever got (negative: through it), and how high the climb went.
static void vr_diag_wall(Actor *player, u8 st) {
    static s32 last_phase, found, found_map;
    static f32 wp[3], wn[3], start[3], start_y, min_hand, min_body, max_up, max_speed;
    static u32 through_logged;
    s32 phase = vr_hands.diag_climb;
    s32 h;
    if (phase < 6 || phase > 8) {
        last_phase = phase;
        return;
    }
    if (phase == 6 && last_phase != 6 && vr_tag_settled > 30) {
        s32 ring, k;
        found = 0;
        for (ring = 1; ring <= 60 && !found; ring++) {
            for (k = 0; k < 16 && !found; k++) {
                f32 a = (f32)k * (VR_TWO_PI / 16.0f), r = (f32)ring * 8.0f;
                gtl_vec3 q, from;
                gtl_hit hit;
                q.x = player->x_position + vr_sin(a) * r;
                q.y = player->y_position + 20.0f;
                q.z = player->z_position + vr_cos(a) * r;
                from.x = player->x_position; from.y = q.y; from.z = player->z_position;
                if (vr_wall_touching(q, from, 6.0f, &hit)) {
                    f32 fy, wy, yaw, sx, sz;
                    sx = q.x + hit.normal.x * (6.0f + 0.5f * vr_ws);
                    sz = q.z + hit.normal.z * (6.0f + 0.5f * vr_ws);
                    if (!vr_floor_at(player, sx, sz, q.y + 40.0f, &fy)
                        || (func_global_asm_8066715C(&wy) && wy > fy + 5.0f)) {
                        continue;   // no floor there, or water: a wall on dry land only
                    }
                    found = 1;
                    wp[0] = q.x; wp[1] = q.y; wp[2] = q.z;
                    wn[0] = hit.normal.x; wn[1] = 0.0f; wn[2] = hit.normal.z;
                    player->x_position = sx;
                    player->z_position = sz;
                    player->y_position = fy;
                    yaw = vr_atan2(-wn[0], -wn[2]);
                    player->y_rotation = vr_heading_to_game(yaw);
                    // the body's heading too, with the head looking at the wall: post_frame sets
                    // the Kong's rotation from it, which the re-seat then kept (D49), so the
                    // Kong faced wherever it had before (30-150 degrees off in the Treehouse)
                    vr_yaw = yaw - vr_hands.head_yaw;
                    vr_initialised = 0;
                    start_y = player->y_position;
                    start[0] = sx; start[1] = fy + 20.0f; start[2] = sz;
                    found_map = current_map;
                    recomp_printf("[vr-wall] placed %.0f units from a wall at %.0f %.0f %.0f (normal %.2f %.2f), map %d\n",
                        6.0f + 0.5f * vr_ws, q.x, q.y, q.z, wn[0], wn[2], current_map);
                }
            }
        }
        if (!found) {
            recomp_printf("[vr-wall] no wall on dry land within 480 units in map %d\n", current_map);
        }
        min_hand = min_body = 1e9f;
        max_up = 0.0f;
        max_speed = 0.0f;
        through_logged = 0;
    }
    if (found && current_map != found_map) {
        found = 0;   // (warped: this round's wall is in another map)
    }
    if (found && phase != last_phase && (phase == 7 || phase == 8)) {
        // back to the start spot, facing the wall: pressing it pushed the body away (as it should)
        // out of reach of the wall, where a person would step back in
        player->x_position = start[0];
        player->z_position = start[2];
        player->y_position = start[1] - 20.0f;
        player->y_rotation = vr_heading_to_game(vr_atan2(-wn[0], -wn[2]));
        vr_yaw = vr_atan2(-wn[0], -wn[2]) - vr_hands.head_yaw;   // (as above)
        vr_initialised = 0;
        start_y = player->y_position;
        max_up = 0.0f;
        recomp_printf("[vr-wall] phase %d: back at the start, 0.5 m from the wall\n", phase);
    }
    if (found) {
        f32 db = (player->x_position - wp[0]) * wn[0] + (player->z_position - wp[2]) * wn[2];
        f32 sp = vr_sqrt(vr_loco.velocity.x * vr_loco.velocity.x + vr_loco.velocity.z * vr_loco.velocity.z) / vr_ws;
        if (db < min_body) min_body = db;
        if (player->y_position - start_y > max_up) max_up = player->y_position - start_y;
        if (sp > max_speed) max_speed = sp;
        for (h = 0; h < 2; h++) {
            gtl_vec3 hp = vr_loco.hand[h].pos;
            f32 dh = (hp.x - wp[0]) * wn[0] + (hp.z - wp[2]) * wn[2];
            // only where the wall is: a hand above its top or off its end isn't in it
            s16 a0, a1;
            if (dh < min_hand && dh < 0.0f && func_global_asm_80671E00(hp.x, hp.y, hp.z, 1.0f, &a0, &a1, 1, 0)) {
                min_hand = dh;
            } else if (dh >= 0.0f && dh < min_hand) {
                min_hand = dh;
            }
        }
        if (db < -12.0f && !through_logged && (vr_frame % 6) == 0) {
            // past the wall's plane: through it only if a wall lies on the straight line back to
            // where the round began (a curved wall's plane is passed by sliding along it)
            s32 i, n = 24;
            f32 by = player->y_position + 20.0f;
            for (i = 1; i < n; i++) {
                f32 t = (f32)i / (f32)n;
                s16 a0, a1;
                if (func_global_asm_80671E00(start[0] + (player->x_position - start[0]) * t, start[1] + (by - start[1]) * t,
                        start[2] + (player->z_position - start[2]) * t, 2.0f, &a0, &a1, 1, 0)) {
                    through_logged = 1;
                    recomp_printf("[vr-wall] THROUGH: a wall between the start and the body, %.0f units past the wall's plane (phase %d, state %d)\n",
                        -db, phase, st);
                    break;
                }
            }
        }
        if ((vr_frame % 18) == 0) {
            recomp_printf("[vr-wall] phase %d: body %.1f from the wall (min %.1f), hands min %.1f, up %+.0f (max %+.0f), speed %.1f m/s (max %.1f), touching %d %d, wall hits %u, state %d\n",
                phase, db, min_body, min_hand, player->y_position - start_y, max_up, sp, max_speed,
                vr_loco.hand[0].touching, vr_loco.hand[1].touching, vr_wall_hits, st);
            min_hand = 1e9f;
        }
    }
    last_phase = phase;
}

static s32 vr_vine_held;
static s32 vr_vine_frames;          // game frames on the vine so far
static s32 vr_vine_fling_wait;      // frames until a fling (A) may go again
#define VR_VINE_GRACE 15            // game frames on a vine to close a grip before open hands let go
#define VR_TREE_GRAB_MARGIN 0.5f   // metres past a climbable's reach a closing grip still takes hold
static s32 vr_drive_fallback_logged;

static s32 vr_should_drive(Actor *player) {
    s32 scene = vr_current_scene();
    vr_body_mode = VR_BODY_OFF;
    vr_scripted = 0;
    if (!vr_hands.valid || !vr_hands.gorilla || player == NULL) {
        return 0;
    }
    if (cc_number_of_players > 1) {
        return 0;
    }
    if (scene != VR_SCENE_GAMEPLAY) {
        // the game's own first person (scope, aiming minigames) keeps the base port's head aim
        return 0;
    }
    if (current_character_index[0] > 4 || vr_vehicle_map()) {
        // Rambi, Enguarde, carts and races
        vr_body_mode = VR_BODY_THIRD_PERSON;
        return 0;
    }
    if (current_map == MAP_CRANKYS_LAB || current_map == MAP_FUNKYS_STORE || current_map == MAP_CANDYS_MUSIC_SHOP
        || current_map == MAP_SNIDES_HQ) {
        // the shops are menus: the sticks pick moves and items, the game's camera shows them
        vr_body_mode = VR_BODY_THIRD_PERSON;
        return 0;
    }
    if (vr_barrel_hold > 0) {
        // the body just went into a barrel: the game pulls the Kong in (it freezes, state 66),
        // so nothing may drive it or make it let go of anything meanwhile
        s32 i, alive = 0;
        for (i = 0; i < actor_count && i < 256; i++) {
            if (actor_list[i] == vr_barrel_target) {
                alive = 1;
            }
        }
        if (current_map != vr_barrel_map) {
            alive = 0;   // a bonus barrel's game loaded: another actor may have its address now
        }
        vr_barrel_hold--;
        if ((vr_barrel_hold % 10) == 0 || !alive || vr_in_tag_barrel(player)) {
            recomp_printf("[vr-loco] in a barrel: state %d, barrel state 0x%X, %.0f from it%s\n", player->control_state,
                alive ? vr_barrel_target->control_state : -1,
                alive ? vr_sqrt((player->x_position - vr_barrel_target->x_position) * (player->x_position - vr_barrel_target->x_position)
                    + (player->z_position - vr_barrel_target->z_position) * (player->z_position - vr_barrel_target->z_position)) : -1.0f,
                vr_in_tag_barrel(player) ? ", it took us" : (alive ? "" : ", it's gone (a bonus barrel's map change)"));
        }
        if (!alive || vr_in_tag_barrel(player)) {
            vr_barrel_hold = 0;
            vr_barrel_target = NULL;
        }
        vr_body_mode = VR_BODY_BARREL;
        return 0;
    }
    if (vr_in_tag_barrel(player)) {
        vr_body_mode = VR_BODY_BARREL;
        return 0;
    }
    // On a vine, rope, tree, ladder or ledge (the game's climbing states, or hanging still off
    // the ground), and during the game's own scripted moves: first person stays, the hands
    // follow the controllers but don't drive the body (a grip climbs where there is a climb).
    vr_scripted = vr_state_scripted(player->control_state);
    vr_body_mode = (vr_scripted || vr_state_climb(player->control_state) || vr_hang_frames >= 6) ? VR_BODY_CLIMB : VR_BODY_ARMS;
    return 1;
}

// Tag Barrel: lean left or right to turn it, both hands flung up to pick (A).
static void vr_barrel_assist(void) {
    f32 lean = vr_hands.head[0] / 0.12f;
    vr_gst_out.hold = 0;
    vr_gst_out.events = 0;
    vr_gst_out.aim_valid = 0;
    if (lean > 1.0f) {
        lean = 1.0f;
    }
    if (lean < -1.0f) {
        lean = -1.0f;
    }
    vr_gst_out.stick_valid = (lean > 0.35f || lean < -0.35f);
    vr_gst_out.stick[0] = lean;
    vr_gst_out.stick[1] = 0.0f;
    if (vr_hands.hand_vel[0][1] > 2.5f && vr_hands.hand_vel[1][1] > 2.5f) {
        vr_gst_out.hold = GST_N64_A;
    }
}

static void vr_setup_params(Actor *player) {
    const VrKongBody *kb = vr_kong();
    f32 scale = 1.0f;
    if (player->animation_state != NULL && player->animation_state->scale_y > 0.0f) {
        scale = player->animation_state->scale_y / 0.15f;  // Hunky Chunky, Mini Monkey
    }
    gtl_default_params(&vr_params);
    vr_params.body_radius = kb->radius * scale;
    vr_params.hand_radius = 1.2f * scale;
    if (vr_hands.match_height) {
        // Optional: the game's floor at your real floor, the world sized so your eyes are at the
        // Kong's eye height.
        f32 standing = -vr_hands.floor_y;   // eyes above the floor at the recentre, metres
        if (!(standing > 0.8f)) {
            standing = 0.8f;
        }
        if (standing > 2.3f) {
            standing = 2.3f;
        }
        vr_ws = kb->height * scale / standing;
        vr_height = standing * vr_ws;
    } else {
        // Gorilla Tag (the default): your eyes are at the Kong's eye height over its feet. With
        // nothing held you drop until the Kong stands on the ground; hands on the ground hold you
        // up, and pushing down lifts you. The real floor doesn't matter.
        vr_ws = vr_hands.world_scale;
        vr_height = kb->height * scale;
    }
    if (!(vr_ws > 1.0f)) {
        vr_ws = 1.0f;
    }
    vr_params.head_height = vr_height - vr_params.body_radius;
    // GorillaLocomotion's own numbers (its Gorilla Rig prefab): 1.5 m of arm, 0.4 m/s before a
    // push throws you, 1 m before a stuck hand lets go, 8 frames of velocity history at ~90 Hz
    // (3 at the game's 30 Hz); the multiplier and cap are the jump_multiplier and
    // max_jump_speed settings (1.1, 6.5 m/s)
    vr_params.arm_length = 1.5f * vr_ws * vr_hands.arm_scale * kb->arm;
    vr_params.jump_multiplier = vr_hands.jump_multiplier * kb->launch;
    vr_params.max_jump_speed = vr_hands.max_jump_speed * vr_ws;
    vr_params.min_launch_speed = 0.4f * vr_ws;
    // swimming, MonkeSwim's numbers per metre: 0.2 m/s^2 of resistance, strokes build up to
    // the throw cap (its 6.5 m/s), a stroke gives swim_accel x hand speed a second
    vr_params.swim_accel = (vr_hands.swim_accel > 0.0f) ? vr_hands.swim_accel : 1.17f;
    vr_params.swim_resistance = 0.2f * vr_ws;
    vr_params.swim_max_speed = vr_params.max_jump_speed;
    vr_params.paddle_deadzone = 0.015f * vr_ws;
    vr_params.swim_min_hand_speed = 1.0f * vr_ws;
    vr_params.swim_palm = vr_hands.swim_palm;
    // the paddle model (D54): the Swim strength slider scales the paddles, 1.17 (its default,
    // MonkeSwim's number for the stroke mode) is 1.8; neutral in the water, no slow sink
    vr_params.swim_gain = 1.8f * vr_params.swim_accel / 1.17f;
    vr_params.swim_hand_drag = 1.2f / vr_ws;
    vr_params.swim_body_drag = 0.12f / vr_ws;
    vr_params.swim_linear_drag = 0.3f;
    vr_params.swim_reach_area = 0.05f;
    vr_params.swim_idle_area = 0.08f;
    vr_params.swim_idle_speed = 0.5f * vr_ws;
    vr_params.water_launch_max = 2.5f * vr_ws;
    vr_params.water_gravity = 0.0f;
    vr_params.unstick_distance = 1.0f * vr_ws;
    vr_params.history_frames = 3;
    vr_params.gravity = 0.0f;  // the game's own
    vr_sweep_ctx.player = player;
    vr_sweep_ctx.wall_window = 26.0f;  // game units: steps up to about DK's height are walls
}

// Late-latched hands (D54): the offsets and aims the hands were placed by this frame, published
// with the body so the host can move the drawn hands to the controllers at display time.
static gtl_vec3 vr_late_off[2];
static gtl_vec3 vr_late_aim[2];
static f32 vr_late_head_y;

static void vr_build_input(gtl_input *in, f32 dt) {
    f32 k = vr_ws * vr_hands.arm_scale;
    s32 h;
    in->head = vr_play_to_world(vr_hands.head, vr_ws);
    vr_late_head_y = in->head.y;
    // where the head faces, flat (the same heading the Kong is turned to)
    in->look.x = vr_sin(vr_yaw + vr_hands.head_yaw);
    in->look.y = 0.0f;
    in->look.z = vr_cos(vr_yaw + vr_hands.head_yaw);
    for (h = 0; h < 2; h++) {
        // the hand's offset from the head gets the arm scale, the head itself does not
        f32 rel[3];
        gtl_vec3 r;
        rel[0] = vr_hands.hand[h][0] - vr_hands.head[0];
        rel[1] = vr_hands.hand[h][1] - vr_hands.head[1];
        rel[2] = vr_hands.hand[h][2] - vr_hands.head[2];
        r = vr_play_to_world(rel, k);
        {
            // as gtl's hand_target holds it to the reach
            f32 l = vr_sqrt(r.x * r.x + r.y * r.y + r.z * r.z);
            f32 f = (l > vr_params.arm_length && l > 0.0f) ? vr_params.arm_length / l : 1.0f;
            vr_late_off[h].x = r.x * f;
            vr_late_off[h].y = r.y * f;
            vr_late_off[h].z = r.z * f;
            vr_late_aim[h] = vr_play_to_world(vr_hands.hand_dir[h], 1.0f);
        }
        in->hand[h].x = in->head.x + r.x;
        in->hand[h].y = in->head.y + r.y;
        in->hand[h].z = in->head.z + r.z;
        in->hand_enabled[h] = 1;
        in->hand_hold[h] = 0;
    }
    in->dt = dt;
    in->external_flight = 1;
    in->mode = GTL_MODE_AIR_GROUND;
    in->swim_by_velocity = 0;
    in->stroke_always = 0;
    for (h = 0; h < 2; h++) {
        in->hand_vel[h].x = in->hand_vel[h].y = in->hand_vel[h].z = 0.0f;
    }
}

static gtl_vec3 vr_feet_to_body(Actor *p) {
    gtl_vec3 b;
    b.x = p->x_position;
    b.y = p->y_position + vr_params.body_radius;
    b.z = p->z_position;
    return b;
}

static void vr_gorilla_gestures(Actor *player, const gtl_input *loco_in, f32 dt) {
    gst_input g;
    s32 h, k;
    (void)loco_in;

    vr_gst_out.hold = 0;
    vr_gst_out.events = 0;
    vr_gst_out.stick_valid = 0;
    vr_gst_out.aim_valid = 0;
    gst_default_params(&vr_gst_params);
    vr_gst_params.dominant = vr_hands.dominant;
    vr_gst_params.crouch_by_ducking = vr_hands.duck_crouch;
    for (k = 0; k < 3; k++) {
        g.head[k] = vr_hands.head[k];
        for (h = 0; h < 2; h++) {
            g.hand[h][k] = vr_hands.hand[h][k];
            g.hand_vel[h][k] = vr_hands.hand_vel[h][k];
        }
    }
    g.head_yaw = vr_hands.head_yaw;
    for (h = 0; h < 2; h++) {
        g.grip[h] = vr_hands.grip[h];
        g.trigger[h] = vr_hands.trigger[h];
        g.touching[h] = vr_loco.hand[h].touching;
    }
    g.airborne = !(VR_ACTOR_CONTACT(player) & 1) && !vr_loco.hand[0].touching && !vr_loco.hand[1].touching;
    g.in_water = vr_in_water || (VR_ACTOR_CONTACT(player) & 2) != 0;
    g.gun_out = vr_gun_drawn(player);
    // gestures off still leaves the stick actions
    g.no_motion = !vr_hands.gestures;
    // (the game's own holds: a vine, a tree, a ledge, the rocketbarrel; 66, a Tag Barrel, has its own)
    g.climbing = vr_grip_climbing || vr_grip_on_last || vr_vine_held
        || (vr_state_climb(player->control_state) && player->control_state != 66);
    // right-stick flicks: gun, orange, instrument, Kong special. Not while the left stick moves
    // you (stick_move), steers a long fall or climbs: then the right stick turns as usual. While
    // they're on, the host moves turning and C-up / C-down to the left stick.
    g.stick[0] = vr_hands.stick[1][0];
    g.stick[1] = vr_hands.stick[1][1];
    g.stick_actions = !vr_hands.stick_move && vr_body_mode == VR_BODY_ARMS && vr_air_frames <= 24;
    g.stick_swaps_kong = vr_hands.tag_anywhere;
    g.dt = dt;
    gst_step_frame(&vr_gst, &vr_gst_params, &g, &vr_gst_out);
    if (vr_body_mode != VR_BODY_CLIMB) {
        // hand-over-hand only means "climb" on something climbable; elsewhere it would walk
        vr_gst_out.stick_valid = 0;
        vr_gst_out.events &= ~GST_EV_CLIMB;
    }
    if (vr_gst_out.events & ~(GST_EV_CROUCH | GST_EV_CLIMB | GST_EV_TWIRL)) {
        vr_tag_buzz = 1;  // a short buzz on both hands: the gesture registered
        recomp_printf("[vr-gesture] events %x hold %x (stick %.1f %.1f, gun %d)\n", vr_gst_out.events, vr_gst_out.hold,
            vr_hands.stick[1][0], vr_hands.stick[1][1], g.gun_out);
    }
}

// ---------------------------------------------------------------------------------------------
// Tag Anywhere (experimental, `tag_anywhere`): flick the right stick left / right to swap to the previous / next
// freed Kong without a Tag Barrel. The swap follows the DK64 Randomizer's (MIT, base-hack
// src/fixes/tag_anywhere.c): set the hand models, point the HUD at the new Kong, swap the
// character, resume normal movement. Only allowed in plain standing play, so nothing the swap
// doesn't handle is going on.

extern u8 isFlagSet(s16 flagIndex, u8 flagType);
void func_global_asm_806C8E58(s16 actorType);           // swap the player's character (tagKong)
void func_global_asm_806CFF9C(Actor *arg0);             // resume normal movement
void func_global_asm_806F09F0(Actor *arg0, u16 arg1);   // hand models for a Kong

#define VR_HUD_POINTER 0x80754280
#define VR_HUD_ITEMS 0x1F
#define VR_PLAYER_COLLISION_QUEUE(a) (*(void **)((u8 *)(a) + 0x13C))
#define VR_PLAYER_POWER_FLAGS(a) (*(s32 *)((u8 *)(a) + 0x370))   // Strong Kong, sprint, Gorilla Gone, seasick
#define VR_PLAYER_NEW_KONG(a) (*((u8 *)(a) + 0x36F))
#define VR_PLAYER_STATE_HELD(ps) (*(void **)((u8 *)(ps) + 0x1AC))

static const s16 vr_kong_freed_flag[5] = { 0, 6, 0x46, 0x42, 0x75 };  // sPauseKongTables
static s32 vr_tag_cooldown;
static f32 vr_tag_stick_last;
static s32 vr_diag_tag_seen;

static s32 vr_kong_freed(s32 k) {
    return k == 0 || isFlagSet(vr_kong_freed_flag[k], 0);
}

static s32 vr_tag_map_allowed(void) {
    if (vr_vehicle_map()) {
        return 0;
    }
    switch (current_map) {
        case MAP_HELM: case MAP_HELM_LOBBY: case MAP_TROFF_N_SCOFF: case MAP_GALLEON_KROOLS_SHIP:
        case MAP_KROOL_FIGHT_DK_PHASE: case MAP_KROOL_FIGHT_DIDDY_PHASE: case MAP_KROOL_FIGHT_LANKY_PHASE:
        case MAP_KROOL_FIGHT_TINY_PHASE: case MAP_KROOL_FIGHT_CHUNKY_PHASE: case MAP_KROOLS_SHOE:
        case MAP_KROOLS_ARENA: case MAP_KROOL_BARREL_LANKY_MAZE: case MAP_KROOL_BARREL_DK_TARGET_GAME:
        case MAP_KROOL_BARREL_TINY_MUSHROOM_GAME: case MAP_KROOL_BARREL_DIDDY_KREMLING_GAME:
        case MAP_KROOL_BARREL_DIDDY_ROCKETBARREL_GAME: case MAP_KROOL_BARREL_LANKY_SHOOTING_GAME:
        case MAP_KROOL_BARREL_CHUNKY_HIDDEN_KREMLING_GAME: case MAP_KROOL_BARREL_TINY_PONY_TAIL_TWIRL_GAME:
        case MAP_KROOL_BARREL_CHUNKY_SHOOTING_GAME: case MAP_KROOL_BARREL_DK_RAMBI_GAME:
            return 0;
        default:
            return 1;
    }
}

static s32 vr_warp_seen;            // (defined with the Testing tab below)
static s32 vr_tag_settled;          // frames of play in this map (a swap loads the new Kong's model)
static s32 vr_tag_settled_map = -1;

static s32 vr_tag_allowed(Actor *p) {
    void *ps = VR_ACTOR_CUSTOM(p);
    f32 scale = p->animation_state != NULL ? p->animation_state->scale_y : 0.15f;
    if (is_cutscene_active || vr_body_mode != VR_BODY_ARMS || vr_in_water) {
        return 0;
    }
    // not while a map is still coming in or a warp is on its way: swapping loads the new Kong's
    // model and animations, and a stress test swapping regardless crashed in that load
    if (vr_tag_settled < 60 || vr_hands.warp_req != vr_warp_seen) {
        return 0;
    }
    if (current_character_index[0] > 4) {
        return 0;
    }
    {
        // On the ground, or held just off it by the hands (the game calls that falling): within
        // 40 units of the floor, like the Randomizer's own rule, and not moving up or down.
        f32 floor_y;
        if (!(VR_ACTOR_CONTACT(p) & 1)) {
            if (!(vr_loco.hand[0].touching || vr_loco.hand[1].touching) || p->y_velocity < -0.01f || p->y_velocity > 0.01f) {
                return 0;
            }
            if (!vr_floor_at(p, p->x_position, p->z_position, p->y_position + 5.0f, &floor_y) || p->y_position - floor_y > 40.0f) {
                return 0;
            }
        }
    }
    if (ps == NULL || VR_PLAYER_GUN_DRAWN(ps) || VR_PLAYER_STATE_HELD(ps) != NULL) {
        return 0;
    }
    if (VR_PLAYER_COLLISION_QUEUE(p) != NULL || (VR_PLAYER_POWER_FLAGS(p) & 0x170)) {
        return 0;
    }
    if (scale < 0.14f || scale > 0.16f) {
        return 0;   // Mini Monkey, Hunky Chunky
    }
    if (p->control_state != VR_STATE_NORMAL && p->control_state != VR_STATE_AIR) {
        return 0;
    }
    return vr_tag_map_allowed();
}

static void vr_tag_to(Actor *p, s32 next) {
    u8 *hud = *(u8 **)VR_HUD_POINTER;
    s32 i;
    func_global_asm_806F09F0(p, (u16)(next + 2));
    if (hud != NULL) {
        for (i = 0; i < VR_HUD_ITEMS; i++) {
            hud[i * 0x30 + 0x2F] = (u8)next;
        }
    }
    func_global_asm_806C8E58((s16)(next + 2));
    // The swap can give the player a new actor: everything after it goes to the current one. (Writing
    // through the old pointer corrupted the game's memory and crashed it later, in the actor lists
    // and the heap; the Randomizer reads its Player pointer afresh after tagKong too.)
    p = (character_change_array != NULL) ? character_change_array[0].playerPointer : NULL;
    if (p == NULL) {
        return;
    }
    func_global_asm_806CFF9C(p);
    if (p->unkB8 > 140.0f) {
        p->unkB8 = 140.0f;
    }
    VR_PLAYER_NEW_KONG(p) = (u8)(next + 2);
    vr_tag_buzz = 1;
    recomp_printf("[vr-tag] swapped to kong %d\n", next);
}

static void vr_tag_anywhere(Actor *p) {
    if (current_map != vr_tag_settled_map) {
        vr_tag_settled_map = current_map;
        vr_tag_settled = 0;
    } else if (vr_tag_settled < 1000) {
        vr_tag_settled++;
    }
    f32 x = vr_hands.stick[1][0];   // right stick left / right, with the other stick actions
    s32 dir = 0, k, i, next;
    if (vr_tag_cooldown > 0) {
        vr_tag_cooldown--;
    }
    if (vr_hands.diag_tag != vr_diag_tag_seen) {
        vr_diag_tag_seen = vr_hands.diag_tag;
        if (vr_hands.diag_tag != 0) {
            dir = 2;   // diagnostics: next Kong, freed or not
        }
    }
    if (dir == 0 && vr_hands.tag_anywhere && !vr_hands.stick_move) {
        if (x > 0.7f && vr_tag_stick_last <= 0.3f) {
            dir = 1;
        } else if (x < -0.7f && vr_tag_stick_last >= -0.3f) {
            dir = -1;
        }
    }
    vr_tag_stick_last = x;
    if (dir == 0 || vr_tag_cooldown > 0) {
        return;
    }
    if (!vr_tag_allowed(p)) {
        recomp_printf("[vr-tag] not now (state %d)\n", p->control_state);
        return;
    }
    k = current_character_index[0];
    next = k;
    for (i = 0; i < 4; i++) {
        next = (next + (dir == -1 ? 4 : 1)) % 5;
        if (dir == 2 || vr_kong_freed(next)) {
            break;
        }
    }
    if (next == k) {
        return;
    }
    vr_tag_cooldown = 20;
    vr_tag_to(p, next);
}

// --- Testing tab (VR menu): warp anywhere, unlock everything ---------------------------------
// The host bumps a counter for each request; the game acts once per change, at the same point
// in the frame upstream's debug warp menu uses. A request waits while there's no player to act
// on (loading, title screen), so a warp asked for mid-load still happens.

void func_global_asm_805FF378(Maps nextMap, s32 nextExit);   // start a map transition
void setFlag(s16 flagIndex, u8 newValue, u8 flagType);
extern u8 D_global_asm_807FC950[];   // PlayerProgress: 6 x 0x5E bytes of Kong progress, then shared items

#define VR_PROG_KONG(k) (D_global_asm_807FC950 + (k) * 0x5E)
#define VR_PROG_U16(off) (*(u16 *)(D_global_asm_807FC950 + (off)))

static s32 vr_warp_seen;
static s32 vr_unlock_seen;
static s32 vr_test_waiting_logged;

static const s16 vr_unlock_flags[] = {
    6, 0x42, 0x46, 0x75,            // Diddy, Tiny, Lanky, Chunky freed
    0x179,                          // Fairy camera and Shockwave
    0x17F, 0x180,                   // training spawned, first Simian Slam given
    0x182, 0x183, 0x184, 0x185,     // dive, vines, oranges, barrels
    0x187,                          // all training complete
};

static void vr_unlock_everything(void) {
    s32 k, i;
    u8 *c;
    for (i = 0; i < (s32)(sizeof(vr_unlock_flags) / sizeof(vr_unlock_flags[0])); i++) {
        setFlag(vr_unlock_flags[i], 1, 0);
    }
    for (k = 0; k < 5; k++) {
        c = VR_PROG_KONG(k);
        c[0] = 7;      // Cranky's special moves, all three
        c[1] = 3;      // Super Duper Simian Slam
        c[2] = 7;      // gun, homing ammo, sniper scope
        c[3] = 2;      // second ammo belt
        c[4] = 15;     // instrument and all three upgrades
        *(u16 *)(c + 8) = 20;   // instrument energy
        if (*(u16 *)(c + 6) < 50) {
            *(u16 *)(c + 6) = 50;   // coins
        }
    }
    VR_PROG_U16(0x2F0) = 200;   // standard ammo
    VR_PROG_U16(0x2F2) = 200;   // homing ammo
    VR_PROG_U16(0x2F4) = 20;    // oranges
    VR_PROG_U16(0x2F6) = 20 * 150;   // crystal coconuts (150 per one on screen)
    VR_PROG_U16(0x2F8) = 10;    // film
    D_global_asm_807FC950[0x2FC] = 3;    // melons
    D_global_asm_807FC950[0x2FB] = 12;   // health, 4 per melon
    vr_tag_buzz = 1;
    recomp_printf("[vr-test] unlocked all Kongs, moves and items\n");
}

static void vr_test_requests(Actor *player) {
    s32 ready = (player != NULL) && (is_cutscene_active == 0) && (cc_number_of_players == 1);
    if ((vr_hands.warp_req == vr_warp_seen) && (vr_hands.unlock_req == vr_unlock_seen)) {
        return;
    }
    if (!ready) {
        if (!vr_test_waiting_logged) {
            vr_test_waiting_logged = 1;
            recomp_printf("[vr-test] waiting for play to act on the request\n");
        }
        return;
    }
    vr_test_waiting_logged = 0;
    if (vr_hands.unlock_req != vr_unlock_seen) {
        vr_unlock_seen = vr_hands.unlock_req;
        vr_unlock_everything();
    }
    if (vr_hands.warp_req != vr_warp_seen) {
        vr_warp_seen = vr_hands.warp_req;
        recomp_printf("[vr-test] warp to map %d exit %d (from map %d)\n", vr_hands.warp_map, vr_hands.warp_exit, current_map);
        func_global_asm_805FF378((Maps)vr_hands.warp_map, vr_hands.warp_exit);
    }
}

// ---------------------------------------------------------------------------------------------
// Bodies into barrels. The game only lets the player's body enter a barrel (Tag Barrels, bonus
// and training barrels, blast barrels, Mini Monkey / Hunky Chunky / Strong Kong / Orangstand
// barrels), and only while a jump animation is playing (the player's interaction type comes from
// its animation frames). With arm locomotion the Kong is never in such a move, so the body
// touching an open barrel enters it the way the game's collision result would. Hands used to
// start a jump and hold the body in the barrel instead; it never took us (headset and simulator),
// and in Gorilla Tag it's your body that goes in.

static s32 vr_barrel_cooldown;
static Actor *vr_barrel_logged;   // the last barrel logged as near the body
static s32 vr_diag_barrel_placed;
static s32 vr_diag_training_set;
static s32 vr_diag_barrel_map = -1;
static s32 vr_diag_barrel_spot;
static f32 vr_diag_barrel_home[3];

void func_global_asm_80679200(Actor *arg0, Actor *arg1, s32 arg2, u8 arg3, s32 arg4, void *arg5);
void func_global_asm_8067A70C(Actor *arg0, Actor *arg1, f32 arg2, f32 arg3, f32 arg4, u8 arg5, u8 arg6);

static s32 vr_is_barrel(s32 type) {
    switch (type) {
        case ACTOR_TAG_BARREL:
        case 136:   // the Tag Barrel in the world (the actor list's "World k swap barrel")
        case 137:   // and its "Troff k swap barrel"
        case ACTOR_BONUS_BARREL:
        case ACTOR_BONUS_BARREL_HELM:
        case ACTOR_BONUS_TRAINING:
        case ACTOR_CANNON_BARREL:
        case ACTOR_CANNON:             // the blast barrels that don't move (launchBarrelUpdate)
        case ACTOR_RAMBI_CRATE:        // and the transform crates
        case ACTOR_CRATE_ENGUARDE:
        case ACTOR_CRATE_ENGUARDE_0:
        case ACTOR_MINI_MONKEY_BARREL:
        case ACTOR_HUNKY_CHUNKY_BARREL:
        case ACTOR_HUNKY_CHUNKY_BARREL_DOGADON:
        case ACTOR_STRONG_KONG_BARREL:
        case ACTOR_ORANGSTAND_SPRINT_BARREL:
        case ACTOR_ROCKETBARREL:
            return 1;
        default:
            return 0;
    }
}

static void vr_body_barrels(Actor *player) {
    s32 i, h, n = actor_count;
    if (vr_barrel_cooldown > 0) {
        vr_barrel_cooldown--;
        return;
    }
    if (n > 256) {
        n = 256;
    }
    {
        Actor *nearest = NULL;
        f32 nearest_d2 = 1e12f, nearest_key = 1e12f;
        Actor *closest = NULL;    // the nearest barrel of any kind, for the log
        f32 closest_d2 = 1e12f, closest_dy = 0.0f;
        for (i = 0; i < n; i++) {
            Actor *a = actor_list[i];
            f32 dx, dz, dy, d2, r;
            if (a == NULL || a == player || (u32)a == 0xFFFFFFFF || !vr_is_barrel(a->unk58)) {
                continue;
            }
            dx = player->x_position - a->x_position;
            dz = player->z_position - a->z_position;
            dy = player->y_position - a->y_position;
            d2 = dx * dx + dz * dz;
            if (a->control_state != 0x14 && a->unk132 == 1) {
                // (for diag_barrel) the nearest open barrel, any other kind before a Tag Barrel:
                // inside one the test has nothing to press A with to get out again
                f32 key = d2 + ((a->unk58 == ACTOR_TAG_BARREL || a->unk58 == 136 || a->unk58 == 137) ? 1e9f : 0.0f);
                if (key < nearest_key) {
                    nearest = a;
                    nearest_d2 = d2;
                    nearest_key = key;
                }
            }
            if (d2 < closest_d2) {
                closest = a;
                closest_d2 = d2;
                closest_dy = dy;
            }
            // hidden (state 0x14) or not taking anyone right now (interaction type, 0x132, isn't 1;
            // the old decomp's "interactable" at 0x5C is another bitfield, which is why hands never
            // got a barrel to take them)
            if (a->control_state == 0x14 || a->unk132 != 1) {
                continue;
            }
            if (a == vr_barrel_left) {
                // just came out of it (a bonus or training game puts you back in it, then lets you
                // out where you stand): in the game that's no jump, so no way back in; here the body
                // still touching it walked straight back in, game after game. Clear of it first.
                f32 clear = 16.0f + vr_params.body_radius + 10.0f;
                if (d2 < clear * clear && current_map == vr_barrel_map) {
                    continue;
                }
                vr_barrel_left = NULL;
            }
            // Gorilla Tag: your body goes in, like walking or swinging into it (hands don't). A
            // barrel's position is about 40 units over the ground it sits on (a Tag Barrel in DK
            // Isles: the Kong standing next to it is 39 under), so the feet count from a bit
            // under that ground up to a little over the barrel's middle
            r = 16.0f + vr_params.body_radius;
            if (d2 < r * r && dy > -60.0f && dy < 25.0f) {
                // what the game does when its collision pairs a jumping Kong with a barrel (event 6
                // in the collision results, 7CA80_actor_manager.c): the barrel takes the player
                // (callbacks 0x40 and 0x80) and becomes its move target. With arm locomotion the
                // Kong is never in a move the game pairs, so do it here.
                recomp_printf("[vr-loco] body in a barrel (actor type %d): in we go\n", a->unk58);
                func_global_asm_80679200(player, a, 0x40, 0, 0, NULL);
                func_global_asm_8067A70C(a, player, a->x_position, a->y_position, a->z_position, 2, 1);
                func_global_asm_80679200(player, a, 0x80, 0, 0, NULL);
                vr_barrel_target = a;
                vr_barrel_inside = a;
                vr_barrel_map = current_map;
                vr_barrel_hold = 180;
                vr_barrel_cooldown = 240;
                vr_fly_end("into a barrel");
                vr_initialised = 0;    // the hands start fresh wherever the barrel takes us
                return;
            }
        }
        if (closest != NULL && closest != vr_barrel_logged && (closest_d2 < 80.0f * 80.0f || vr_hands.diag_climb == 3)) {
            // what the barrel nearest the body is doing (why one doesn't take us). Only the
            // nearest: logging each barrel in reach alternated between two of them every frame
            vr_barrel_logged = closest;
            recomp_printf("[vr-loco] barrel near: type %d, state 0x%X, interaction type %d, %.0f away, dy %.0f\n",
                closest->unk58, closest->control_state, closest->unk132, vr_sqrt(closest_d2), closest_dy);
        }
        if (vr_hands.diag_climb == 3 && !vr_diag_training_set) {
            // diag_barrel: training started but not done, so Training Grounds' barrels spawn open
            // (Unlock everything marks all training done, which hides them)
            static const s16 done[] = { 0x182, 0x183, 0x184, 0x185, 0x187 };
            s32 k;
            vr_diag_training_set = 1;
            setFlag(0x17F, 1, 0);
            for (k = 0; k < 5; k++) {
                setFlag(done[k], 0, 0);
            }
            recomp_printf("[vr-loco] diag barrel: training spawned, not done (for the training barrels)\n");
        }
        if (current_map != vr_diag_barrel_map) {
            vr_diag_barrel_map = current_map;
            vr_diag_barrel_placed = 0;
            vr_diag_barrel_spot = 0;
        }
        if (vr_hands.diag_climb == 3 && !vr_diag_barrel_placed && nearest == NULL && (vr_frame % 45) == 0
            && vr_diag_barrel_spot < 8 * 6) {
            // barrels only spawn within ~550 units of the Kong: look around the map's start in
            // rings 350 units apart until one does
            s32 ring = 1 + vr_diag_barrel_spot / 8, k = vr_diag_barrel_spot % 8;
            f32 ang = (f32)k * 0.785398f, fy;
            f32 x, z;
            if (vr_diag_barrel_spot == 0) {
                vr_diag_barrel_home[0] = player->x_position;
                vr_diag_barrel_home[1] = player->y_position;
                vr_diag_barrel_home[2] = player->z_position;
            }
            x = vr_diag_barrel_home[0] + vr_sin(ang) * 350.0f * (f32)ring;
            z = vr_diag_barrel_home[2] + vr_cos(ang) * 350.0f * (f32)ring;
            vr_diag_barrel_spot++;
            if ((vr_diag_barrel_spot % 8) == 1) {
                recomp_printf("[vr-loco] diag barrel: no open barrel yet (%d actors), looking %d units out\n", n, ring * 350);
            }
            if (vr_floor_at(player, x, z, vr_diag_barrel_home[1] + 300.0f, &fy)) {
                player->x_position = x;
                player->z_position = z;
                player->y_position = fy;
                vr_initialised = 0;
            }
        }
        if (vr_hands.diag_climb == 3 && nearest != NULL) {
            // diagnostics (diag_barrel): stand 30 units off the nearest open barrel, then move
            // the body into it a unit a frame
            f32 d = vr_sqrt(nearest_d2);
            if (!vr_diag_barrel_placed) {
                vr_diag_barrel_placed = 1;
                player->x_position = nearest->x_position + 30.0f;
                player->z_position = nearest->z_position;
                player->y_position = nearest->y_position;
                vr_initialised = 0;
                recomp_printf("[vr-loco] diag barrel: placed 30 units off a barrel (type %d, was %.0f away)\n", nearest->unk58, d);
            } else if (d > 1.0f) {
                player->x_position -= (player->x_position - nearest->x_position) / d;
                player->z_position -= (player->z_position - nearest->z_position) / d;
            }
        }
    }
}

// ---------------------------------------------------------------------------------------------
// Picking things up and throwing them with the hands (an XR Interaction Toolkit grab, from a Unity
// package the user sent: XRGrabInteractable with dynamic attach, instantaneous movement, throw on
// detach smoothed over 0.25 s at 1.5 x the hand's speed, the collider off while held, and the
// first hand keeping it). Barrels, TNT barrels, boulders, vases, steel kegs and apples: a grip
// closing on one takes it in that hand, where the hand met it, and the Kong doesn't lift it (the
// game's own carry put it over the Kong's head and needed a swing to let go of it). The object
// gets the game's "picked up" event, so its own code turns its collision off and holds it still,
// and each frame it goes where the hand is. Opening the grip throws it with the game's own launch
// (so it flies, bounces and rolls along, and breaks on what it hits, as the game's throws do) at
// the hand's speed, or, let go gently, drops it (the game's "let go").
// While the game has the Kong carrying something anyway (its own B), an opening grip on a swing
// still throws it the game's way.

static u32 vr_extra_press;         // N64 buttons pressed for the hands this frame (to the host)
static s32 vr_extra_frames;
static f32 vr_prev_grip[2];
static Actor *vr_carry[2];         // what each hand holds (Grab: XRGrabInteractable)
static s32 vr_carry_type[2];       // its actor type, to see it's still the same actor
static gtl_vec3 vr_carry_off[2];   // where the hand took it: the object minus the hand
static gtl_vec3 vr_carry_last[2];  // the hand last frame
#define VR_CARRY_SMOOTH 8          // frames of hand velocity the throw is smoothed over
static gtl_vec3 vr_carry_vel[2][VR_CARRY_SMOOTH];
static s32 vr_carry_vel_n[2];

#define VR_THROW_SCALE 1.5f        // m_ThrowVelocityScale
#define VR_THROW_MIN 1.5f          // m/s across the ground; slower is a drop (a game throw hops on forever)

static s32 vr_is_throwable(s32 type) {
    return type == ACTOR_BARREL || type == ACTOR_TNT_BARREL || type == ACTOR_BOULDER || type == ACTOR_STEEL_KEG
        || type == ACTOR_APPLE || (type >= ACTOR_VASE_OVAL && type <= ACTOR_VASE_PLUS);
}

static void vr_press(u32 buttons, s32 frames) {
    vr_extra_press = buttons;
    vr_extra_frames = frames;
}

// The object a hand holds is still there (not broken, despawned or another actor in its slot).
static s32 vr_carry_alive(s32 h) {
    s32 i, n = actor_count;
    if (vr_carry[h] == NULL) {
        return 0;
    }
    if (n > 256) {
        n = 256;
    }
    for (i = 0; i < n; i++) {
        if (actor_list[i] == vr_carry[h]) {
            return (s32)vr_carry[h]->unk58 == vr_carry_type[h];
        }
    }
    return 0;
}

static s32 vr_carry_alive_ptr(Actor *a) {
    s32 i, n = actor_count;
    if (n > 256) {
        n = 256;
    }
    for (i = 0; i < n; i++) {
        if (actor_list[i] == a) {
            return 1;
        }
    }
    return 0;
}

static Actor *vr_carry_follow;     // the last object let go, logged for a second (bounces, rolls)
static s32 vr_carry_follow_frames;

static void vr_carry_drop_all(void) {
    vr_carry_follow = NULL;
    vr_carry[0] = vr_carry[1] = NULL;
    vr_carry_vel_n[0] = vr_carry_vel_n[1] = 0;
}

// Let go of what hand h holds: thrown at the hand's smoothed speed, or dropped.
static void vr_carry_release(Actor *player, s32 h, f32 dt) {
    Actor *a = vr_carry[h];
    gtl_vec3 v = { 0.0f, 0.0f, 0.0f };
    f32 wsum = 0.0f, hs;
    s32 i, n = vr_carry_vel_n[h] < VR_CARRY_SMOOTH ? vr_carry_vel_n[h] : VR_CARRY_SMOOTH;
    vr_carry[h] = NULL;
    vr_carry_vel_n[h] = 0;
    if (!vr_carry_alive_ptr(a)) {
        return;
    }
    vr_carry_follow = a;
    vr_carry_follow_frames = 45;
    // the throw smoothing: the last frames' hand velocity, the newest weighted most
    for (i = 0; i < n; i++) {
        f32 w = (f32)(n - i);
        gtl_vec3 s0 = vr_carry_vel[h][i];
        v.x += s0.x * w; v.y += s0.y * w; v.z += s0.z * w;
        wsum += w;
    }
    if (wsum > 0.0f) {
        v.x *= VR_THROW_SCALE / wsum; v.y *= VR_THROW_SCALE / wsum; v.z *= VR_THROW_SCALE / wsum;
    }
    hs = vr_sqrt(v.x * v.x + v.z * v.z);
    if (hs < VR_THROW_MIN * vr_ws || dt <= 0.0f) {
        func_global_asm_80679200(a, player, 0x2000, 0, 0, NULL);
        recomp_printf("[vr-loco] hand %d drops actor type %d (%.1f m/s)\n", h, a->unk58, hs / vr_ws);
        return;
    }
    {
        // the game moves a thrown object speed x its scale / 6 units a frame
        f32 scale = (a->animation_state != NULL && a->animation_state->scale_y > 0.0f) ? a->animation_state->scale_y : 0.15f;
        f32 per = scale / 6.0f;
        f32 sxz = hs * dt / per, sy = v.y * dt / per;
        if (sxz > 400.0f) {
            sxz = 400.0f;
        }
        if (sy > 400.0f) {
            sy = 400.0f;
        } else if (sy < -220.0f) {
            sy = -220.0f;
        }
        func_global_asm_8067A784(player, a, vr_heading_to_game(vr_atan2(v.x, v.z)), sy, (s16)sxz);
        recomp_printf("[vr-loco] hand %d throws actor type %d at %.1f m/s (up %.1f): speed %.0f, %.0f\n", h, a->unk58,
            hs / vr_ws, v.y / vr_ws, sxz, sy);
    }
}

static s32 vr_diag_carry_wait;     // diag_carry: frames until the Kong is put by a barrel again
static s32 vr_diag_carry_map = -1;

// diag_carry (the host scripts the hands): stand the Kong by the nearest barrel, keg, boulder or
// vase, facing it, so the right hand's reach down lands on it.
static void vr_diag_carry(Actor *player) {
    s32 i, n = actor_count;
    Actor *best = NULL;
    f32 best_d2 = 1e12f;
    if (vr_hands.diag_climb != 5 || vr_tag_settled <= 30 || vr_carry[0] != NULL || vr_carry[1] != NULL) {
        return;
    }
    if (vr_diag_carry_wait > 0) {
        vr_diag_carry_wait--;
        return;
    }
    if (n > 256) {
        n = 256;
    }
    for (i = 0; i < n; i++) {
        Actor *a = actor_list[i];
        f32 dx, dz;
        if (a == NULL || a == player || (u32)a == 0xFFFFFFFF || !vr_is_throwable(a->unk58)) {
            continue;
        }
        dx = a->x_position - player->x_position;
        dz = a->z_position - player->z_position;
        if (dx * dx + dz * dz < best_d2) {
            best = a;
            best_d2 = dx * dx + dz * dz;
        }
    }
    if (best == NULL) {
        if (vr_diag_carry_map != current_map) {
            vr_diag_carry_map = current_map;
            recomp_printf("[vr-loco] diag carry: nothing to pick up in map %d\n", current_map);
        }
        vr_diag_carry_wait = 120;
        return;
    }
    {
        f32 fx = vr_sin(vr_yaw + vr_hands.head_yaw), fz = vr_cos(vr_yaw + vr_hands.head_yaw);
        f32 d = 0.4f * vr_ws;
        player->x_position = best->x_position - fx * d;
        player->z_position = best->z_position - fz * d;
        player->y_position = best->y_position;
        vr_initialised = 0;   // re-seat the hands on the new spot
        recomp_printf("[vr-loco] diag carry: by actor type %d (was %.0f away) in map %d\n", best->unk58, vr_sqrt(best_d2),
            current_map);
    }
    vr_diag_carry_wait = 120;   // a whole go (4 s) before looking again
}

static void vr_hand_carry(Actor *player, f32 dt) {
    s32 h, i, n = actor_count;
    if (vr_extra_frames > 0 && --vr_extra_frames == 0) {
        vr_extra_press = 0;
    }
    if (n > 256) {
        n = 256;
    }
    vr_diag_carry(player);
    if (vr_carry_follow != NULL && vr_carry_follow_frames > 0) {
        if (!vr_carry_alive_ptr(vr_carry_follow)) {
            recomp_printf("[vr-loco] let go: gone (broke)\n");
            vr_carry_follow = NULL;
        } else if ((--vr_carry_follow_frames % 9) == 0) {
            recomp_printf("[vr-loco] let go: at %.0f %.0f %.0f, state %d\n", vr_carry_follow->x_position,
                vr_carry_follow->y_position, vr_carry_follow->z_position, vr_carry_follow->control_state);
        }
    }
    for (h = 0; h < 2; h++) {
        f32 g = vr_hands.grip[h];
        s32 closed = g > 0.6f && vr_prev_grip[h] <= 0.6f;
        s32 opened = g <= 0.4f && vr_prev_grip[h] > 0.4f;
        gtl_vec3 hand = vr_loco.hand[h].pos;
        vr_prev_grip[h] = g;
        if (vr_carry[h] != NULL) {
            if (!vr_carry_alive(h)) {
                recomp_printf("[vr-loco] hand %d: what it held is gone\n", h);
                vr_carry[h] = NULL;
                vr_carry_vel_n[h] = 0;
            } else if (opened || vr_state_carrying(player->control_state)) {
                vr_carry_release(player, h, dt);
            } else {
                Actor *a = vr_carry[h];
                if (dt > 0.0f) {
                    gtl_vec3 hv;
                    hv.x = (hand.x - vr_carry_last[h].x) / dt;
                    hv.y = (hand.y - vr_carry_last[h].y) / dt;
                    hv.z = (hand.z - vr_carry_last[h].z) / dt;
                    for (i = VR_CARRY_SMOOTH - 1; i > 0; i--) {
                        vr_carry_vel[h][i] = vr_carry_vel[h][i - 1];
                    }
                    vr_carry_vel[h][0] = hv;
                    vr_carry_vel_n[h]++;
                }
                // instantaneous: it's where the hand is, as far from it as when it was taken
                a->x_position = hand.x + vr_carry_off[h].x;
                a->y_position = hand.y + vr_carry_off[h].y;
                a->z_position = hand.z + vr_carry_off[h].z;
                a->unkB8 = 0.0f;
                a->y_velocity = 0.0f;
                if ((vr_frame % 30) == 0) {
                    recomp_printf("[vr-loco] hand %d holds actor type %d at %.0f %.0f %.0f (state %d)\n", h, a->unk58,
                        a->x_position, a->y_position, a->z_position, a->control_state);
                }
            }
            vr_carry_last[h] = hand;
            continue;
        }
        vr_carry_last[h] = hand;
        if (vr_extra_frames > 0) {
            continue;
        }
        if (closed && !vr_state_carrying(player->control_state)) {
            Actor *best = NULL;
            f32 best_d2 = 1e9f, near_d2 = 1e12f, near_dy = 0.0f;
            s32 near_type = -1;
            for (i = 0; i < n; i++) {
                Actor *a = actor_list[i];
                f32 dx, dz, dy, d2;
                if (a == NULL || a == player || (u32)a == 0xFFFFFFFF || !vr_is_throwable(a->unk58)
                    || a == vr_carry[1 - h]) {
                    continue;   // (the first hand keeps it: the other can't take it)
                }
                if (a->control_state != 0 && a->control_state != 2) {
                    continue;   // only one at rest or settling: not flying, broken or waiting to come back
                }
                dx = hand.x - a->x_position;
                dz = hand.z - a->z_position;
                dy = hand.y - a->y_position;
                d2 = dx * dx + dz * dz;
                if (d2 < near_d2) {
                    near_d2 = d2;
                    near_dy = dy;
                    near_type = a->unk58;
                }
                if (d2 < 20.0f * 20.0f && dy > -20.0f && dy < 34.0f && d2 < best_d2) {   // (a boulder's centre sits 13 over the floor the hand meets)
                    best = a;
                    best_d2 = d2;
                }
            }
            if (best == NULL && near_type >= 0 && near_d2 < 80.0f * 80.0f) {
                recomp_printf("[vr-loco] hand %d grips by actor type %d but misses it: %.0f units across, %.0f up\n", h,
                    near_type, vr_sqrt(near_d2), near_dy);
            }
            if (best != NULL) {
                vr_carry[h] = best;
                vr_carry_type[h] = best->unk58;
                vr_carry_off[h].x = best->x_position - hand.x;
                vr_carry_off[h].y = best->y_position - hand.y;
                vr_carry_off[h].z = best->z_position - hand.z;
                vr_carry_vel_n[h] = 0;
                func_global_asm_80679200(best, player, 0x2000, 1, 0, NULL);
                recomp_printf("[vr-loco] hand %d takes actor type %d (%.0f units off)\n", h, best->unk58, vr_sqrt(best_d2));
            }
        } else if (opened && vr_state_carrying(player->control_state) && player->control_state != 71) {
            gtl_vec3 v = vr_play_to_world(vr_hands.hand_vel[h], vr_ws);
            f32 speed = vr_sqrt(vr_hands.hand_vel[h][0] * vr_hands.hand_vel[h][0] + vr_hands.hand_vel[h][1] * vr_hands.hand_vel[h][1]
                + vr_hands.hand_vel[h][2] * vr_hands.hand_vel[h][2]);
            if (speed > 1.2f) {
                if (v.x * v.x + v.z * v.z > 0.01f) {
                    player->y_rotation = vr_heading_to_game(vr_atan2(v.x, v.z));
                }
                vr_press(GST_N64_B, 3);
                recomp_printf("[vr-loco] hand %d throws (%.1f m/s)\n", h, speed);
            }
        }
    }
}

// ---------------------------------------------------------------------------------------------
// Cutscenes through the Kong's eyes (immersive cutscenes only). A right stick click switches any
// cutscene between the game's camera and first person; the shops' (Cranky, Funky, Candy, Snide)
// start in first person with `cutscene_pov` on. The view faces the way the Kong faced when it
// started, so the game's camera cuts don't turn you.

static s32 vr_pov;
static s32 vr_pov_was;
static f32 vr_pov_yaw;

static s32 vr_pov_map_default(void) {
    return current_map == MAP_CRANKYS_LAB || current_map == MAP_FUNKYS_STORE || current_map == MAP_CANDYS_MUSIC_SHOP
        || current_map == MAP_SNIDES_HQ;
}

static void vr_update_pov(Actor *player) {
    s32 want = 0;
    if (player != NULL && vr_hands.hide_cutscene_bars && vr_current_scene() == VR_SCENE_CUTSCENE
        && cc_number_of_players == 1 && current_character_index[0] >= 0 && current_character_index[0] <= 4) {
        want = (vr_hands.pov_choice >= 0) ? vr_hands.pov_choice : (vr_hands.cutscene_pov && vr_pov_map_default());
    }
    if (want && !vr_pov_was) {
        vr_pov_yaw = vr_game_to_heading(player->y_rotation);
        recomp_printf("[vr-loco] cutscene in first person (map %d)\n", current_map);
    } else if (!want && vr_pov_was) {
        recomp_printf("[vr-loco] cutscene in third person\n");
    }
    vr_pov = want;
    vr_pov_was = want;
}

void vr_gorilla_pre_frame(void) {
    Actor *player;
    gtl_input in;
    gtl_events ev;
    gtl_vec3 before;
    f32 dt;
    s32 turn;

    vr_drive = 0;
    vr_active = 0;
    if (!recomp_vr_is_active() || character_change_array == NULL) {
        vr_initialised = 0;
        vr_body_mode = VR_BODY_OFF;
        // no first-person cutscene without VR: kept, the Kong stayed folded away (invisible) in
        // flat play when the headset went away during one
        vr_pov = 0;
        vr_gst_out.hold = 0;
        vr_gst_out.stick_valid = 0;
        return;
    }
    recomp_vr_get_hands(&vr_hands);
    player = character_change_array[0].playerPointer;
    vr_pre_state = -1;
    if (player != NULL) {
        vr_pre_pos[0] = player->x_position;
        vr_pre_pos[1] = player->y_position;
        vr_pre_pos[2] = player->z_position;
        vr_pre_state = player->control_state;
    }
    if (current_map != vr_seen_map) {
        // A new map (or the same one loaded again after a bonus game): barrels remembered from
        // before are other actors now, or none. This runs on frames the arms don't (a bonus
        // game's first-person or cart map), which left them remembered for the way back.
        vr_seen_map = current_map;
        vr_barrel_inside = NULL;
        vr_barrel_left = NULL;
        vr_carry_drop_all();   // (the actors are gone with the map)
    }
    vr_test_requests(player);
    vr_update_pov(player);
    vr_gst_out.hold = 0;
    vr_gst_out.stick_valid = 0;
    if (!vr_should_drive(player)) {
        vr_initialised = 0;
        vr_air_frames = 0;
        // a grip that held before the pause (a menu, a cutscene, a barrel) doesn't hold on
        // wherever the game left the Kong
        vr_grip_held[0] = vr_grip_held[1] = 0;
        vr_grip_climbing = 0;
        vr_swim_expect_valid = 0;
        {
            // and what the hands held is let go (the game's way: it drops), not left in the air
            s32 h;
            for (h = 0; h < 2; h++) {
                if (vr_carry[h] != NULL && player != NULL && vr_carry_alive(h)) {
                    func_global_asm_80679200(vr_carry[h], player, 0x2000, 0, 0, NULL);
                    recomp_printf("[vr-loco] hand %d lets go of actor type %d (the arms stopped)\n", h, vr_carry[h]->unk58);
                }
            }
            vr_carry_drop_all();
        }
        // a press the hands queued (B to pick up, Z to let go) runs out here too: it only counted
        // down while the arms drove, so in a barrel it stayed held the whole time
        if (vr_extra_frames > 0 && --vr_extra_frames == 0) {
            vr_extra_press = 0;
        }
        vr_fly_end("arm locomotion paused");
        if (vr_body_mode == VR_BODY_BARREL && vr_hands.gestures) {
            vr_barrel_assist();
        }
        if (vr_body_mode != vr_body_mode_logged) {
            vr_body_mode_logged = vr_body_mode;
            recomp_printf("[vr-loco] mode %d (map %d, kong %d, state %d)\n", vr_body_mode, current_map,
                current_character_index[0], player != NULL ? player->control_state : -1);
        }
        return;
    }
    if (vr_body_mode != vr_body_mode_logged) {
        vr_body_mode_logged = vr_body_mode;
        recomp_printf("[vr-loco] mode %d (map %d, kong %d)\n", vr_body_mode, current_map, current_character_index[0]);
    }

    dt = 1.0f / 30.0f;
    vr_setup_params(player);
    vr_world.user = &vr_sweep_ctx;
    vr_world.sweep = vr_sweep;
    vr_world.sqrt_fn = vr_sweep_sqrt;
    vr_build_input(&in, dt);

    // snap / smooth turns turn the body; the host shows them at once
    turn = recomp_vr_take_turn();
    if (turn != 0) {
        vr_yaw = vr_wrap(vr_yaw - (f32)turn * (VR_PI / 180.0f));
        vr_build_input(&in, dt);
    }
    {
        // A recentre moves the hands all at once, which would drag a held hand or read as a
        // throw: start the hands fresh. A turn swings them round the head: turn what the core
        // keeps of them with it.
        f32 dx = vr_hands.head[0] - vr_last_head[0], dy = vr_hands.head[1] - vr_last_head[1];
        f32 dz = vr_hands.head[2] - vr_last_head[2];
        if (vr_initialised && player == vr_player_seen && dx * dx + dy * dy + dz * dz > 0.35f * 0.35f) {
            gtl_reset(&vr_loco, vr_feet_to_body(player), &in);
            recomp_printf("[vr-loco] head jumped %.2f m (recentre), hands reset\n", vr_sqrt(dx * dx + dy * dy + dz * dz));
        } else if (vr_initialised && player == vr_player_seen && turn != 0) {
            // A turn keeps the body's speed (a throw, a swim's glide) and, for the small steps of
            // a smooth turn, the hands: resetting every frame of one wiped the speed and stopped
            // every pull and stroke while the stick was held. A snap turn still lets go.
            f32 a = -(f32)turn * (VR_PI / 180.0f);
            gtl_turn(&vr_loco, vr_sin(a), vr_cos(a), &in, turn > 10 || turn < -10);
        }
        vr_last_head[0] = vr_hands.head[0];
        vr_last_head[1] = vr_hands.head[1];
        vr_last_head[2] = vr_hands.head[2];
    }

    if (!vr_initialised || player != vr_player_seen) {
        // The Kong's heading, unless it's still the one post_frame gave it: that's the body's
        // heading plus where the head looked, so taking it as the body's turned the world by
        // the head's turn every time the arms came back (each recomp menu, tracking loss)
        if (player != vr_rot_player || (player->y_rotation & 0xFFF) != vr_rot_set) {
            vr_yaw = vr_game_to_heading(player->y_rotation);
        }
        vr_build_input(&in, dt);
        gtl_reset(&vr_loco, vr_feet_to_body(player), &in);
        vr_initialised = 1;
        vr_player_seen = player;
        recomp_printf("[vr-loco] body reset at %.1f %.1f %.1f, kong %d, heading %.0f\n", player->x_position,
            player->y_position, player->z_position, current_character_index[0], vr_yaw * (180.0f / VR_PI));
    }

    // The game is authoritative for where the body is: walls, platforms, warps.
    before = vr_feet_to_body(player);
    {
        f32 dx = before.x - vr_loco.body.x, dy = before.y - vr_loco.body.y, dz = before.z - vr_loco.body.z;
        if (dx * dx + dy * dy + dz * dz > 60.0f * 60.0f) {
            gtl_reset(&vr_loco, before, &in);  // warped (loading zone, warp pad, cutscene)
            vr_fly_end("warped");
            vr_grip_held[0] = vr_grip_held[1] = 0;
            vr_grip_climbing = 0;
        } else {
            vr_loco.body = before;
        }
    }

    if (vr_swim_expect_valid && !vr_flying) {
        // Swimming, the same for the game's walls (the core only sees floors): a stroke into a
        // wall kept its full speed, pinned you there, and shot you along it once it gave way
        vr_lose_speed_into_walls(before, vr_swim_expect);
        if (!vr_surface_swim && before.y - vr_swim_expect.y < -0.25f && vr_loco.velocity.y > 0.0f) {
            // and its roofs (the core doesn't see ceilings): a stroke up into a tunnel's roof kept
            // its upward speed out of sight while the game held the Kong under it
            vr_loco.velocity.y = 0.0f;
        }
        if (before.y - vr_swim_expect.y > 0.25f && vr_loco.velocity.y < 0.0f) {
            // and its floors: the water's slow sink kept building against a seabed the core's
            // floor query misses while the game held the Kong up on it
            vr_loco.velocity.y = 0.0f;
        }
    }
    vr_swim_expect_valid = 0;
    if (vr_flying) {
        // The game's own collision ran after last frame's throw step (room walls, ceilings,
        // floors our sweep doesn't see). Where it pushed the body back, lose the speed that went
        // that way, so a wall stops you instead of being pushed into forever.
        gtl_vec3 *v = &vr_loco.velocity;
        f32 cy = before.y - vr_fly_expect.y;
        vr_lose_speed_into_walls(before, vr_fly_expect);
        if ((cy > 0.25f && v->y < 0.0f) || (cy < -0.25f && v->y > 0.0f)) {
            v->y = 0.0f;  // landed on something, or hit a ceiling
        }
        vr_fly_frames++;
        if (vr_in_tag_barrel(player) || !vr_fly_state_ok(player->control_state)) {
            recomp_printf("[vr-loco] game took the player (state %d)\n", player->control_state);
            vr_fly_end("game state");
        } else if (vr_fly_frames > 30 * 15) {
            vr_fly_end("too long");
        }
    }

    // Under water? The floor query also reports the water surface over that spot.
    {
        f32 floor_y, water_y = 0.0f;
        f32 head_y = vr_loco.body.y + vr_params.head_height;
        // the floor under the body (the water level comes with it); starting far overhead
        // found roofs indoors, which have no water, so swimming was never noticed
        vr_floor_at(player, vr_loco.body.x, vr_loco.body.z, head_y + 10.0f, &floor_y);
        s32 has_water = func_global_asm_8066715C(&water_y);
        // Swimming at the surface the game holds the Kong's feet about 35 units under the water,
        // so its eyes (21 up) would be under it: lift the eyes and the hands to just above the
        // water then. Deeper than that is diving, at the normal height.
        vr_water_lift = 0.0f;
        if (has_water && (water_y - player->y_position) > 0.0f && (water_y - player->y_position) < 45.0f
            && head_y < water_y + 3.0f) {
            vr_water_lift = water_y + 3.0f - head_y;
            vr_params.head_height += vr_water_lift;
            head_y += vr_water_lift;
        }
        // swimming at the surface keeps the head just above the water, so count a body that's
        // in it up to the eyes too, and only paddle along the surface then
        // (only while the game itself has the Kong swimming, 78 / 79: by depth alone, wading
        // through shallow water, or a hop over it, counted, with no gravity and the game's own
        // walking skipped, so the Kong floated over the shallows)
        vr_surface_swim = has_water && head_y >= water_y && vr_loco.body.y < water_y
            && (player->control_state == 78 || player->control_state == 79);
        if (has_water && (head_y < water_y || vr_surface_swim)) {
            in.mode = GTL_MODE_WATER;
            in.external_flight = 0;
            // By default the swimming motion strokes by itself (pull back to go, reach forward
            // for free); with swim_grip, as in MonkeSwim (its trigger), only a closed grip does
            in.hand_stroke[0] = vr_hands.grip[0] > 0.5f;
            in.hand_stroke[1] = vr_hands.grip[1] > 0.5f;
            in.stroke_always = 0;
            // Default (D50): swim by the controllers' velocity, the way a Gorilla Tag swimming
            // script does it (push the water back, you go forward; slow sink). swim_grip keeps
            // MonkeSwim's grip strokes.
            in.swim_by_velocity = !vr_hands.swim_grip;
            in.hand_vel[0] = vr_play_to_world(vr_hands.hand_vel[0], vr_ws);
            in.hand_vel[1] = vr_play_to_world(vr_hands.hand_vel[1], vr_ws);
            in.hand_palm[0] = vr_play_to_world(vr_hands.hand_palm[0], 1.0f);
            in.hand_palm[1] = vr_play_to_world(vr_hands.hand_palm[1], 1.0f);
            if (vr_surface_swim) {
                vr_params.water_gravity = 0.0f;   // the game keeps you afloat at the surface
            }
            {
                // under water you swim where you look, up and down too (MonkeSwim's look is the
                // head's forward); along the surface it stays flat
                f32 up = vr_surface_swim ? 0.0f : vr_hands.head_look_up;
                f32 flat = vr_sqrt(1.0f - up * up);
                in.look.x *= flat;
                in.look.z *= flat;
                in.look.y = up;
            }
            vr_params.gravity = 0.0f;
            vr_params.buoyancy = 0.0f;
            if (!vr_in_water) {
                recomp_printf("[vr-loco] in water (surface %.1f)\n", water_y);
            }
            vr_in_water = 1;
        } else {
            vr_in_water = 0;
        }
    }

    // Grip climbing (Gorilla Tag style): on a tree, ladder, vine or ledge the game holds the
    // Kong; a closed grip there holds that hand where it is and pulls move the body directly
    // (through the movement patch, like any held hand). Open hands leave it to the game's own
    // climbing (the stick and the overhead-pull gesture), and letting go mid-pull throws.
    // The game holds the Kong off the ground itself: a tree, rope, vine (states 87 / 88), ladder or
    // ledge. Anything off the ground that isn't a jump or a fall counts (the newer decomp's state
    // names don't match the real numbers, so there's no list of climbing states to go by).
    // Gorilla Tag on trees, ladders and ledges: the game doesn't hold the Kong, your grips do. The
    // moment it latches on (13 tree / ladder, 66 hang, 93 climb top, 94 ladder slide) it's made to
    // let go (Z); a closed grip then holds and climbs, and with none the Kong falls. (Holding on in
    // the game's own climb while the grips moved the body drew the Kong where the game kept it,
    // on the tree, in view.) Vines keep the game's swing.
    {
        u8 st = player->control_state;
        if (current_map != vr_trees_map) {
            vr_trees_map = current_map;
            vr_climb_list_logged = 0;
        }
        if (!vr_climb_list_logged && D_global_asm_807FDCC0 != NULL) {
            s32 n = 0;
            f32 reach = 0.0f;
            f32 d = vr_climbable_dist(player->x_position, player->y_position + 20.0f, player->z_position, &n, &reach);
            vr_climb_list_logged = 1;
            recomp_printf("[vr-loco] climbables in map %d: %d (nearest %.0f units, reach %.0f)\n", current_map, n, d, reach);
            vr_diag_climb_placed = 0;
            vr_diag_swim_scan = 0;
        }
        if (vr_hands.diag_climb == 1 && !vr_diag_climb_placed && vr_climb_list_logged && vr_tag_settled > 30) {
            // diagnostics: stand right in front of the nearest climbable, facing it
            f32 at[3], reach = 0.0f;
            s32 n = 0;
            f32 d = vr_climbable_dist_at(player->x_position, player->y_position + 20.0f, player->z_position, &n, &reach, at);
            vr_diag_climb_placed = 1;
            if (d < 1e8f) {
                f32 fx = vr_sin(vr_yaw + vr_hands.head_yaw), fz = vr_cos(vr_yaw + vr_hands.head_yaw);
                player->x_position = at[0] - fx * 9.0f;
                player->z_position = at[2] - fz * 9.0f;
                player->y_position = at[1] - 20.0f;
                vr_climb_diag_y = player->y_position;
                vr_initialised = 0;   // re-seat the hands on the new spot
                recomp_printf("[vr-loco] diag climb: placed by a climbable (was %.0f away) at y %.0f\n", d, player->y_position);
            }
        }
        if (vr_hands.diag_climb == 1 && vr_diag_climb_placed && (vr_frame % 30) == 0) {
            recomp_printf("[vr-loco] diag climb: y %.0f (%+.0f), state %d, holding %d\n", player->y_position,
                player->y_position - vr_climb_diag_y, st, vr_grip_climbing);
        }
        vr_diag_wall(player, st);
        vr_diag_vine(player, st);
        // Vines (a Gorilla Tag rope): the game swings you only while a grip holds on; open both
        // hands and it flings you (A). Round 5: "it keeps me on if I let go of grip". Only a
        // grip that had closed on the vine let go, so a Kong the game caught on a vine (jumped
        // into it, hands open) stayed on whatever the hands did, and a fling the game ignored
        // (its grab animation) wasn't pressed again. Now open hands let go once a short grace
        // to close a grip is over, and the release goes again every third of a second until off.
        // The release is Z (drop), not A: A on a vine is the game's jump to the next vine, which
        // caught the Kong on vine after vine (headless, the vine training barrel: 4 s of vines
        // after the grips opened). Not pressed mid-jump (88), only hanging on one (87).
        // (Not 99: that's Diddy's rocketbarrel, where an A press on opening the hands did nothing wanted.)
        if ((st == 87 || st == 88) && vr_extra_frames == 0) {
            s32 holding = vr_hands.grip[0] > 0.6f || vr_hands.grip[1] > 0.6f;
            s32 open = vr_hands.grip[0] < 0.4f && vr_hands.grip[1] < 0.4f;
            if (vr_vine_frames < 1000) {
                vr_vine_frames++;
            }
            if (holding) {
                vr_vine_held = 1;
            } else if (open && st == 87 && (vr_vine_held || vr_vine_frames > VR_VINE_GRACE)) {
                if (vr_vine_fling_wait == 0) {
                    vr_press(GST_N64_Z, 3);
                    vr_vine_fling_wait = 10;
                    recomp_printf("[vr-loco] let go of the vine: drop%s\n", vr_vine_held ? "" : " (hands open)");
                }
                vr_vine_held = 0;
            }
            if (vr_vine_fling_wait > 0) {
                vr_vine_fling_wait--;
            }
        } else {
            vr_vine_held = 0;
            vr_vine_frames = 0;
            vr_vine_fling_wait = 0;
        }
    }
    if (vr_body_mode == VR_BODY_CLIMB && !vr_scripted) {
        vr_climb_seen = 90;                    // three seconds to start gripping after it lets go
        vr_climb_x = player->x_position;
        vr_climb_z = player->z_position;
    } else if (vr_climb_seen > 0) {
        vr_climb_seen--;
    }
    {
        f32 dx = player->x_position - vr_climb_x, dz = player->z_position - vr_climb_z;
        s32 near = !vr_scripted && (vr_climb_seen > 0 || vr_grip_climbing) && (dx * dx + dz * dz < 40.0f * 40.0f);
        // a grip closes at 0.6 and, once it holds, opens below 0.4 (a light squeeze that wavers
        // round 0.6 dropped the climb mid-pull)
        s32 g0 = vr_hands.grip[0] > (vr_grip_held[0] ? 0.4f : 0.6f), g1 = vr_hands.grip[1] > (vr_grip_held[1] ? 0.4f : 0.6f);
        if (vr_carry[0] != NULL) {
            g0 = 0;   // a hand holding a barrel isn't climbing
        }
        if (vr_carry[1] != NULL) {
            g1 = 0;
        }
        u8 st = player->control_state;
        if (st == 87 || st == 88 || st == 99) {
            near = 0;   // a vine (the game swings you, see above) or the rocketbarrel (it flies you)
        }
        s32 on[2] = { 0, 0 };   // this hand's grip is on a climbable
        vr_grip_on_last = 0;
        if (!vr_scripted && (g0 || g1)) {
            // a hand closing on a tree, pole or ladder holds, whenever (Gorilla Tag: grab and
            // climb). The game's own list of climbables first, then trunks it latched onto.
            s32 h, ncl = 0;
            f32 cbest = 1e9f;
            for (h = 0; h < 2; h++) {
                if (!(h == 0 ? g0 : g1)) {
                    continue;
                }
                {
                    f32 reach = 16.0f;
                    f32 d = vr_climbable_dist(vr_loco.hand[h].pos.x, vr_loco.hand[h].pos.y, vr_loco.hand[h].pos.z, &ncl, &reach);
                    if (d < cbest) {
                        cbest = d;
                    }
                    // a hand within half a metre of a trunk's surface takes hold beside it (round
                    // 5: trees were hard to grab, their collision is thin: a miss at 35 units with
                    // 22 the limit), not past its ends (the treetop stays where it was)
                    f32 margin = (vr_climbable_over < 1.0f) ? VR_TREE_GRAB_MARGIN * vr_ws : 0.0f;
                    if (d < reach + vr_params.hand_radius + margin) {
                        on[h] = 1;
                    } else if (vr_grip_climbing && d < 40.0f && vr_climbable_over < 10.0f) {
                        // mid-climb the body drifts off a leaning trunk (headless: 23-26 units
                        // off one in DK Isles), as much leeway as the climb always had, but only
                        // beside it: past its end (over the top) the distance is to the end
                        // point, and 40 units of that held on over the treetop
                        on[h] = 1;
                    }
                }
                // grip_walls: a hand against a wall or a trunk (not a floor or a ceiling) holds
                // there, so trees climb without the game having latched onto them first
                if (vr_hands.grip_walls && vr_loco.hand[h].touching && vr_absf(vr_loco.hand[h].normal.y) < 0.7f) {
                    on[h] = 1;
                }
            }
            vr_grip_on_last = on[0] || on[1];
            if (!near && !vr_grip_climbing && (vr_frame % 15) == 0) {
                recomp_printf("[vr-loco] grip: nearest climbable %.0f units (%d in map)%s\n",
                    cbest, ncl, (on[0] || on[1]) ? " (holds)" : "");
            }
        }
        {
            // Which hands hold (a Gorilla Tag Climbing script): a closed grip takes hold when its
            // hand is on a climbable, and keeps it, wherever the hand goes, until it opens. It
            // used to take hold anywhere by where the game had held the Kong too, so a grip in
            // thin air beside a tree climbed. (Holding on wherever you were near once let you
            // climb on up into the sky over a tree, headless: +1945 units over DK Isles.)
            s32 hold0 = g0 && (vr_grip_held[0] || on[0]);
            s32 hold1 = g1 && (vr_grip_held[1] || on[1]);
            vr_grip_held[0] = vr_grip_held[1] = 0;
            near = (hold0 || hold1) && !vr_scripted;
            g0 = hold0;
            g1 = hold1;
        }
        if (near && (g0 || g1) && !vr_gun_drawn(player)) {
            if (!vr_grip_climbing) {
                recomp_printf("[vr-loco] grip climbing\n");
            }
            vr_grip_climbing = 1;
            in.hand_hold[0] = g0;
            in.hand_hold[1] = g1;
            vr_grip_held[0] = g0;
            vr_grip_held[1] = g1;
            in.mode = GTL_MODE_AIR_GROUND;
            in.hand_enabled[0] = in.hand_enabled[1] = 1;
            vr_body_mode = VR_BODY_ARMS;       // the hands drive now, not the game's climb
            vr_fly_end("climbing");
        } else {
            if (vr_grip_climbing) {
                recomp_printf("[vr-loco] grip climbing over\n");
            }
            vr_grip_climbing = 0;
            if (vr_body_mode == VR_BODY_CLIMB) {
                // the game's own climbing: the hands only steer it (stick)
                in.hand_enabled[0] = in.hand_enabled[1] = 0;
                in.mode = GTL_MODE_FROZEN;
                vr_fly_end("climbing");
            }
        }
    }
    if (vr_hands.diag_climb == 2 && !vr_in_water && vr_diag_swim_scan >= 0 && vr_tag_settled > 30) {
        // diagnostics (diag_swim): look around for deep water, a few spots a frame, and drop in
        s32 i;
        // (-1 ends the scan: it's checked before the next spot is counted, or the loop's own
        // count turned it back into 0 and the scan carried on dropping the Kong elsewhere)
        for (i = 0; i < 8 && vr_diag_swim_scan >= 0; i++) {
            s32 ring = 1 + vr_diag_swim_scan / 16, k = vr_diag_swim_scan % 16;
            f32 a = (f32)k * (VR_TWO_PI / 16.0f), r = (f32)ring * 60.0f;
            f32 x = player->x_position + vr_sin(a) * r, z = player->z_position + vr_cos(a) * r;
            f32 fy = -1e6f, wy = 0.0f;
            vr_floor_at(player, x, z, player->y_position + 300.0f, &fy);
            if (func_global_asm_8066715C(&wy) && wy > fy + 80.0f) {
                player->x_position = x;
                player->z_position = z;
                player->y_position = wy - 30.0f;
                vr_initialised = 0;
                recomp_printf("[vr-loco] diag swim: dropped into water %.0f deep at %.0f %.0f\n", wy - fy, x, z);
                vr_diag_swim_scan = -1;
            } else if (ring > 40) {
                recomp_printf("[vr-loco] diag swim: no deep water within %.0f units\n", r);
                vr_diag_swim_scan = -1;
            } else {
                vr_diag_swim_scan++;
            }
        }
    }
    if (vr_in_water) {
        vr_fly_end("water");
        if ((vr_frame % 30) == 0) {
            recomp_printf("[vr-loco] swimming: at %.0f %.0f %.0f, speed %.1f m/s, up %.1f m/s (state %d), hands %.1f %.1f %.1f / %.1f %.1f %.1f m/s, look %.2f %.2f %.2f%s\n", player->x_position,
                player->y_position, player->z_position,
                vr_sqrt(vr_loco.velocity.x * vr_loco.velocity.x + vr_loco.velocity.z * vr_loco.velocity.z) / vr_ws,
                vr_loco.velocity.y / vr_ws, player->control_state,
                in.hand_vel[0].x / vr_ws, in.hand_vel[0].y / vr_ws, in.hand_vel[0].z / vr_ws,
                in.hand_vel[1].x / vr_ws, in.hand_vel[1].y / vr_ws, in.hand_vel[1].z / vr_ws,
                in.look.x, in.look.y, in.look.z, vr_surface_swim ? ", surface" : "");
        }
    }
    if (vr_flying) {
        // the core flies the body: its own gravity, sliding and sweeps against the floors
        in.external_flight = 0;
        vr_params.gravity = VR_FLY_GRAVITY * vr_ws;
        vr_params.terminal_velocity = 30.0f * vr_ws;
        vr_params.ground_friction = 4.0f;
    }
    gtl_step(&vr_loco, &vr_params, &vr_world, &in, &ev);

    vr_disp.x = vr_loco.body.x - before.x;
    vr_disp.y = vr_loco.body.y - before.y;
    vr_disp.z = vr_loco.body.z - before.z;
    if (vr_in_water && vr_surface_swim && vr_disp.y > 0.0f && !vr_loco.hand[0].touching && !vr_loco.hand[1].touching) {
        // at the surface the game keeps the player afloat; paddling only moves along it (down
        // still dives). A hand pushing down on something (the bank, a rock) still lifts you:
        // that's the way out of the water
        vr_disp.y = 0.0f;
        vr_loco.body.y = before.y;
        // and the speed upwards that move came from goes too: kept, it built up out of sight
        // with every stroke along the surface and pushed you back up when you dived
        if (vr_loco.velocity.y > 0.0f) {
            vr_loco.velocity.y = 0.0f;
        }
    }
    vr_drive = vr_body_mode == VR_BODY_ARMS && (vr_loco.hand[0].touching || vr_loco.hand[1].touching
        || vr_in_water || vr_flying || (vr_disp.x * vr_disp.x + vr_disp.z * vr_disp.z) > 0.0001f);
    vr_active = 1;
    if (vr_in_water && vr_drive) {
        // the movement step puts the body here; next frame shows what the game's walls did to it
        vr_swim_expect = vr_loco.body;
        vr_swim_expect_valid = 1;
    }

    if (ev.launched) {
        f32 sp = vr_sqrt(ev.launch_velocity.x * ev.launch_velocity.x + ev.launch_velocity.y * ev.launch_velocity.y
            + ev.launch_velocity.z * ev.launch_velocity.z);
        if (ev.launch_velocity.y > 0.35f * sp && (VR_ACTOR_CONTACT(player) & 1)) {
            // thrown upwards off the ground (not in the air, where A is Tiny's twirl and the
            // like): the host presses A so the game plays its jump
            // (animation, sound, leaves the ground state); the throw's speed stays ours
            vr_launch_count++;
        }
        vr_flying = 1;
        vr_fly_frames = 0;
        vr_fly_unseen_ground = 0;
        vr_fly_state_count = 0;
        vr_fly_states[vr_fly_state_count++] = player->control_state;
        vr_body.launch_speed = sp;
        recomp_printf("[vr-loco] launch %.1f %.1f %.1f (%.2f m/s)\n", ev.launch_velocity.x, ev.launch_velocity.y,
            ev.launch_velocity.z, sp / vr_ws);
    } else if (vr_flying) {
        f32 vh2 = vr_loco.velocity.x * vr_loco.velocity.x + vr_loco.velocity.z * vr_loco.velocity.z;
        f32 stop = VR_FLY_STOP * vr_ws;
        if (vr_loco.hand[0].touching || vr_loco.hand[1].touching) {
            vr_fly_end("grabbed");
        } else if (vr_loco.grounded && vr_loco.velocity.y <= 0.0f && vh2 < stop * stop) {
            vr_fly_end("landed");
        } else if (!vr_loco.grounded && vr_fly_frames > 5 && vr_loco.velocity.y <= 0.0f && (VR_ACTOR_CONTACT(player) & 1)) {
            // The game has the Kong on the ground but the core's floor query doesn't see it (a
            // low platform just overhead hides the floor below from it): no friction there, so
            // the throw slid on at full speed. The game takes over after a few frames of that.
            if (++vr_fly_unseen_ground >= 3) {
                vr_fly_end("landed (on ground the core doesn't see)");
            }
        } else {
            vr_fly_unseen_ground = 0;
        }
    }
    if (vr_flying) {
        // the movement patch puts the body here; next frame shows what the game did to it
        vr_fly_expect = vr_loco.body;
    }
    vr_body_barrels(player);
    vr_hand_carry(player, dt);
    vr_gorilla_gestures(player, &in, dt);
    vr_tag_anywhere(player);
    // a Kong swap can replace the player actor
    player = character_change_array[0].playerPointer;
    if (player == NULL) {
        return;
    }
    if (!(VR_ACTOR_CONTACT(player) & 1) && !vr_loco.hand[0].touching && !vr_loco.hand[1].touching && !vr_in_water) {
        vr_air_frames++;
    } else {
        vr_air_frames = 0;
    }
    if (vr_air_frames > 0 && player->y_velocity > -0.01f && player->y_velocity < 0.01f && !vr_flying) {
        vr_hang_frames++;
    } else {
        vr_hang_frames = 0;
    }
    if ((vr_frame % 60) == 0) {
        recomp_printf("[vr-loco] at %.1f %.1f %.1f state %d vy %.2f holding %d%d | floor %.2f m, head %.2f, hands %.2f %.2f m, scale %.1f\n",
            player->x_position, player->y_position, player->z_position, player->control_state, player->y_velocity,
            vr_loco.hand[0].touching, vr_loco.hand[1].touching, vr_hands.floor_y, vr_hands.head[1], vr_hands.hand[0][1],
            vr_hands.hand[1][1], vr_ws);
    }
    {
        s32 h;
        for (h = 0; h < 2; h++) {
            vr_body.haptic[h] = 0;
            if (vr_tag_buzz) {
                vr_body.haptic[h] = 60;
            }
            if (vr_in_water && in.swim_by_velocity) {
                // the script's buzz: from 1 m/s of hand speed, stronger up to 10 m/s
                f32 hv = vr_sqrt(vr_hands.hand_vel[h][0] * vr_hands.hand_vel[h][0] + vr_hands.hand_vel[h][1] * vr_hands.hand_vel[h][1]
                    + vr_hands.hand_vel[h][2] * vr_hands.hand_vel[h][2]);
                if (hv > 1.0f) {
                    f32 a = (hv - 1.0f) / 9.0f;
                    vr_body.haptic[h] = (s32)(100.0f * (a > 1.0f ? 1.0f : a));
                    if (vr_body.haptic[h] < 5) {
                        vr_body.haptic[h] = 5;
                    }
                }
            }
            if (ev.hand_contact[h]) {
                f32 strength = ev.contact_speed[h] / (2.0f * vr_ws);
                vr_body.haptic[h] = (s32)(20.0f + 80.0f * (strength > 1.0f ? 1.0f : strength));
                recomp_printf("[vr-loco] hand %d on surface %d (slip %.2f)\n", h, vr_loco.hand[h].surface, vr_loco.hand[h].slip);
            }
        }
        vr_tag_buzz = 0;
    }
}

// The game's own climbing grabs (D54). In arm locomotion the hands climb, as in Gorilla Tag; the
// game latching the Kong onto a tree or pole (89) or a ledge (91) moved its body onto the thing
// (the user: "it puts the actual gorilla body on there"). setAction drops those actions (below);
// should the game enter one some other way, it's undone right after the game's update: the Kong
// goes back to where it was, in plain movement (12, as after a Kong swap).
static s32 vr_game_grab_state(s32 st) {
    return st == 89 || st == 91;
}

static void vr_undo_game_grab(Actor *player) {
    s32 st = player->control_state;
    if (!vr_active || vr_body_mode != VR_BODY_ARMS || vr_scripted || vr_pre_state < 0 || !vr_game_grab_state(st)
        || vr_game_grab_state(vr_pre_state) || vr_extra_frames != 0) {
        return;
    }
    if ((vr_grab_undone++ % 30) == 0 || vr_hands.diag_climb != 0) {
        recomp_printf("[vr-loco] undid the game's grab (state %d -> 12, moved %.0f units, %d undone)\n", st,
            vr_sqrt((player->x_position - vr_pre_pos[0]) * (player->x_position - vr_pre_pos[0]) + (player->z_position - vr_pre_pos[2]) * (player->z_position - vr_pre_pos[2])),
            vr_grab_undone);
    }
    player->x_position = vr_pre_pos[0];
    player->y_position = vr_pre_pos[1];
    player->z_position = vr_pre_pos[2];
    player->control_state = 12;
    player->control_state_progress = 0;
}

void vr_gorilla_post_frame(void) {
    Actor *player;
    s32 h;
    f32 s, c;

    vr_frame++;
    vr_body.frame = vr_frame;
    vr_body.active = vr_active;
    vr_body.late_ok[0] = vr_body.late_ok[1] = 0;
    // Some states move the player without the movement step the patch replaces (surface swimming,
    // for one): the hands' move this frame was then never applied, so apply it here instead.
    if (vr_drive && vr_active && character_change_array != NULL && character_change_array[0].playerPointer != NULL) {
        Actor *pl = character_change_array[0].playerPointer;
        pl->x_position += vr_disp.x;
        pl->y_position += vr_disp.y;
        pl->z_position += vr_disp.z;
        if (vr_loco.hand[0].touching || vr_loco.hand[1].touching || vr_in_water) {
            pl->y_velocity = 0.0f;
        }
        if (!vr_drive_fallback_logged) {
            vr_drive_fallback_logged = 1;
            recomp_printf("[vr-loco] the game moved the player without its movement step (state %d): hands applied after\n", pl->control_state);
        }
        vr_drive = 0;
    }
    if (character_change_array != NULL && character_change_array[0].playerPointer != NULL) {
        vr_undo_game_grab(character_change_array[0].playerPointer);
    }
    if (!vr_active && vr_pov && character_change_array != NULL && character_change_array[0].playerPointer != NULL) {
        // a cutscene through the Kong's eyes: the eye point over the feet, sized as in play
        gtl_vec3 off;
        player = character_change_array[0].playerPointer;
        vr_setup_params(player);
        vr_yaw = vr_pov_yaw;   // the head offset turns with the view the host builds from it
        off = vr_play_to_world(vr_hands.head, vr_ws);
        vr_body.head[0] = player->x_position - off.x;
        vr_body.head[1] = player->y_position + vr_height;   // the head's height stays inside the body: the host adds it live
        vr_body.head[2] = player->z_position - off.z;
        vr_body.yaw = vr_pov_yaw;
        vr_body.world_scale = vr_ws;
        vr_body.mode = VR_BODY_POV;
        vr_body.eye_floor_gap = 0.0f;
        vr_body.late_ok[0] = vr_body.late_ok[1] = 0;
        vr_body.press = 0;
        vr_body.stick_valid = 0;
        vr_body.stick_free = 0;
        vr_body.gun_out = 0;
        recomp_vr_publish_body(&vr_body);
        return;
    }
    if (vr_active && character_change_array != NULL && character_change_array[0].playerPointer != NULL) {
        player = character_change_array[0].playerPointer;
        // face where the head looks, so guns and moves go that way
        if (vr_body_mode == VR_BODY_ARMS && (vr_flying || player->y_velocity <= 0.0f)) {
            f32 face = vr_hands.head_yaw;
            if (vr_gst_out.aim_valid) {
                face = vr_gst_out.aim_yaw;   // punches, oranges, the gun face the move
            }
            player->y_rotation = vr_heading_to_game(vr_yaw + face);
            vr_rot_player = player;
            vr_rot_set = player->y_rotation & 0xFFF;
        }
        // camera: the tracked head offset is added by the host at display rate, so publish the
        // standing eye point over the feet
        s = vr_sin(vr_yaw);
        c = vr_cos(vr_yaw);
        // the body already moved with the tracked head (room scale); the host adds the live
        // head offset at display rate, so take this frame's offset back out
        {
            gtl_vec3 off = vr_play_to_world(vr_hands.head, vr_ws);
            vr_body.head[0] = player->x_position - off.x;
            vr_body.head[1] = player->y_position + vr_height + vr_water_lift;   // the head's height stays inside the body: the host adds it live
            vr_body.head[2] = player->z_position - off.z;
        }
        {
            // how far the eyes' standing point is over the floor right under them, so the host
            // keeps a crouching head out of the floor. The eyes are where the body is (it follows
            // the tracked head); head[0] / head[2] is the play space's centre, which is a step or
            // a ledge away once you've walked from where you recentred.
            // The floor is taken at the eyes and a little way round them (0.2 m), the highest of
            // those: crouched by a slope or a step, the floor just in front was higher than the
            // one right under the eyes, and looking down there went into it.
            f32 fy, top = -1e9f;
            s32 k;
            static const f32 ring[5][2] = { { 0.0f, 0.0f }, { 1.0f, 0.0f }, { -1.0f, 0.0f }, { 0.0f, 1.0f }, { 0.0f, -1.0f } };
            vr_body.eye_floor_gap = 0.0f;
            for (k = 0; k < 5; k++) {
                f32 r = 0.2f * vr_ws;
                if (vr_floor_at(player, player->x_position + ring[k][0] * r, player->z_position + ring[k][1] * r,
                        vr_body.head[1] + 5.0f, &fy) && vr_body.head[1] > fy && fy > top) {
                    top = fy;
                }
            }
            if (top > -1e8f) {
                vr_body.eye_floor_gap = vr_body.head[1] - top;
            }
            if (vr_hands.diag_climb == 4 && (vr_frame % 30) == 0) {
                // diag_height: the floor right under the eyes and under the play space's centre
                f32 fe = -1.0f, fc = -1.0f;
                vr_floor_at(player, player->x_position, player->z_position, vr_body.head[1] + 5.0f, &fe);
                vr_floor_at(player, vr_body.head[0], vr_body.head[2], vr_body.head[1] + 5.0f, &fc);
                recomp_printf("[vr-loco] diag height: standing eyes %.0f, floor under the eyes %.0f, under the play centre %.0f (%.0f away), gap %.0f\n",
                    vr_body.head[1], fe, fc, vr_sqrt((player->x_position - vr_body.head[0]) * (player->x_position - vr_body.head[0])
                        + (player->z_position - vr_body.head[2]) * (player->z_position - vr_body.head[2])), vr_body.eye_floor_gap);
            }
        }
        vr_body.yaw = vr_yaw;
        vr_body.world_scale = vr_ws;
        for (h = 0; h < 2; h++) {
            vr_body.hand[h][0] = vr_loco.hand[h].pos.x;
            vr_body.hand[h][1] = vr_loco.hand[h].pos.y;
            vr_body.hand[h][2] = vr_loco.hand[h].pos.z;
            vr_body.touching[h] = vr_loco.hand[h].touching;
            vr_body.hand_off[h][0] = vr_late_off[h].x;
            vr_body.hand_off[h][1] = vr_late_off[h].y;
            vr_body.hand_off[h][2] = vr_late_off[h].z;
            vr_body.hand_aim[h][0] = vr_late_aim[h].x;
            vr_body.hand_aim[h][1] = vr_late_aim[h].y;
            vr_body.hand_aim[h][2] = vr_late_aim[h].z;
            // drawn as a free box hand at its loco position (vr_arm_hand without the lead)
            vr_body.late_ok[h] = vr_hands.late_hands && vr_body_mode == VR_BODY_ARMS && !vr_loco.hand[h].touching
                && !(vr_real_arms_wanted() && vr_arms_posed_frame == vr_frame - 1);
        }
        vr_body.head_y = vr_late_head_y;
        vr_body.hand_k = vr_ws * vr_hands.arm_scale;
        vr_body.hand_reach = vr_params.arm_length;
        vr_body.speed = vr_sqrt(vr_disp.x * vr_disp.x + vr_disp.y * vr_disp.y + vr_disp.z * vr_disp.z) * 30.0f;
        (void)s;
        (void)c;
    }
    vr_body.launch_count = vr_launch_count;
    {
        s32 assist = vr_active || vr_body_mode == VR_BODY_BARREL;
        vr_body.press = assist ? (vr_gst_out.hold | vr_extra_press) : 0;
        vr_body.stick_valid = assist ? vr_gst_out.stick_valid : 0;
    }
    vr_body.stick_free = vr_active && (vr_air_frames > 24 || vr_body_mode == VR_BODY_CLIMB);
    vr_body.mode = vr_body_mode;
    vr_body.stick[0] = vr_gst_out.stick[0];
    vr_body.stick[1] = vr_gst_out.stick[1];
    vr_body.gun_out = (vr_active && character_change_array != NULL && character_change_array[0].playerPointer != NULL)
        ? vr_gun_drawn(character_change_array[0].playerPointer) : 0;
    recomp_vr_publish_body(&vr_body);
}

// @recomp: the barrels' per-frame "can the player go in" check (decomp: tagBarrelCheckPlayerCollision),
// unchanged, plus the other half of a body entry. When the game's collision pairs a jumping Kong
// with a barrel, the barrel's own update also records the hit (phase 4, the player as its target):
// a bonus or training barrel waits for exactly that before it spins, shrinks and loads its game.
// The body entry (vr_body_barrels) only did the player's half, which is enough for Tag Barrels, so
// a bonus barrel held the Kong frozen inside and never started (headless, Helm lobby). Its check
// runs right before it looks, so the barrel the body went into gets the hit here.
extern PlayerAdditionalActorData *extra_player_info_pointer;
extern Actor *gCurrentActorPointer;
extern GlobalASMStruct35 D_global_asm_807FBB70;

RECOMP_PATCH void func_global_asm_8068086C(void) {
    if (current_character_index[0] >= 5) {
        gCurrentActorPointer->unk132 = 4;
        gCurrentActorPointer->object_properties_bitfield &= ~0x8000;
        gCurrentActorPointer->shadow_opacity = 0x7F;
    } else {
        gCurrentActorPointer->object_properties_bitfield |= 0x8000;
        gCurrentActorPointer->unk132 = 1;
    }
    if (extra_player_info_pointer->unkCA != 0) {
        gCurrentActorPointer->unk132 = 4;
    }
    // only for the barrel the body just went into (while the game pulls the Kong in): a barrel
    // the game itself holds the Kong in (after its game) or one remembered from before a map
    // reload would be handed the hit again and could start its game over
    if (gCurrentActorPointer != NULL && vr_barrel_hold > 0 && gCurrentActorPointer == vr_barrel_target && character_change_array != NULL
        && (gCurrentActorPointer->unk58 == ACTOR_BONUS_BARREL || gCurrentActorPointer->unk58 == ACTOR_BONUS_BARREL_HELM
            || gCurrentActorPointer->unk58 == ACTOR_BONUS_TRAINING)
        && D_global_asm_807FBB70.unk200 < 4) {
        D_global_asm_807FBB70.unk1FC = character_change_array[0].playerPointer;
        D_global_asm_807FBB70.unk200 = 4;
    }
}

// @recomp: the actor movement step. For the player while a hand holds on (or paddles), the move is
// the hands' displacement instead of speed along the heading; with nothing held the head's own
// room-scale walk is added before the game's move. Everything after it (walls, floors, triggers)
// runs as normal. Otherwise unchanged from the decomp.
extern u32 D_global_asm_80744478;

RECOMP_PATCH void func_global_asm_806651FC(Actor *arg0) {
    f32 sp28;
    f32 temp_f2;
    f32 var_f0;
    f32 var_f20;

    if (vr_drive && character_change_array != NULL && arg0 == character_change_array[0].playerPointer) {
        arg0->x_position += vr_disp.x;
        arg0->y_position += vr_disp.y;
        arg0->z_position += vr_disp.z;
        vr_drive = 0;
        if (vr_loco.hand[0].touching || vr_loco.hand[1].touching || vr_in_water) {
            // held up by the hands, or paddling: the hands are the whole move
            arg0->y_velocity = 0.0f;
            arg0->unkB8 = 0.0f;
            return;
        }
        if (vr_flying) {
            // a throw: the core's flight is the whole move. Mirror its speed into the game's
            // fields so the game's air and landing logic, animations and sounds follow along.
            f32 scale_y = (arg0->animation_state != NULL) ? arg0->animation_state->scale_y : 0.15f;
            f32 per_frame = 6.0f / (scale_y * 30.0f);
            f32 vx = vr_loco.velocity.x, vz = vr_loco.velocity.z;
            f32 vh = vr_sqrt(vx * vx + vz * vz);
            arg0->y_velocity = vr_loco.velocity.y * per_frame;
            arg0->unkB8 = vh * per_frame;
            if (vh > 0.01f) {
                arg0->unkEE = vr_heading_to_game(vr_atan2(vx, vz));
            }
            return;
        }
        // nothing held: the tracked head's walk adds to the game's own move (gravity, jumps,
        // throws), it doesn't replace it
    }

    var_f20 = arg0->unkB8;
    if (arg0->unkFC != 0) {
        var_f20 = MIN(arg0->unkFA, var_f20);
    }
    if (arg0->animation_state != NULL) {
        var_f0 = arg0->animation_state->scale_y;
    } else {
        var_f0 = 0.15f;
    }
    temp_f2 = var_f0 * 0.16666666675;
    sp28 = temp_f2;
    if ((arg0->interactable & 4) && (arg0->unk6A & 4)) {
        sp28 = temp_f2 * 0.5;
    }
    var_f20 *= sp28;
    if (arg0->unk6A & 1) {
        var_f20 *= ABS(func_global_asm_80612794(arg0->unkDA));
    }
    if (arg0->object_properties_bitfield & 0x400000) {
        var_f20 *= (u32)D_global_asm_80744478 * 0.5;
    }
    arg0->x_position += var_f20 * func_global_asm_80612794(arg0->unkEE);
    arg0->z_position += var_f20 * func_global_asm_80612790(arg0->unkEE);
    arg0->y_position += arg0->y_velocity * sp28;
}

// @recomp: renderActor builds an actor's model matrix (decomp: code_35000.c). In first person the
// player's own model sits around the camera, so collapse it to a point: nothing to see, and the
// game keeps running every other part of the player as normal.
void func_global_asm_806317D4(Actor *arg0, f32 arg1[4][4], f32 arg2, f32 arg3, f32 arg4);
void func_global_asm_8063162C(Actor *arg0, f32 arg1[4][4]);
void guMtxCatF(float mf[4][4], float nf[4][4], float res[4][4]);

// First person with the Kong's own arms (the draw folds the rest of the model away).
static s32 vr_real_arms_wanted(void) {
    return vr_active && vr_hide_body && vr_hands.real_arms;
}

RECOMP_PATCH void renderActor(Actor *arg0, u8 arg1) {
    f32 sp78[4][4];
    s16 phi_a0;
    s16 temp_f2;
    s16 temp;
    s16 temp_t7;
    s16 temp_yrot;

    if ((arg0->object_properties_bitfield & 1)) {
        phi_a0 = (arg0->y_rotation - arg0->unkDC) & 0xFFF;
        if (phi_a0 >= 0x801) {
            phi_a0 = phi_a0 - 0x1000;
        }
        temp_f2 = (0x400 - arg0->unkDE) & 0xFFF;
        temp = func_global_asm_80612790(phi_a0) * temp_f2;
        temp = (temp + arg0->z_rotation) & 0xFFF;
        temp_t7 = ((s16)(func_global_asm_80612794(phi_a0) * temp_f2) + arg0->x_rotation) & 0xFFF;
        temp_yrot = arg0->y_rotation;
        if (arg1 != 0) {
            func_global_asm_806317D4(arg0, sp78, temp_t7, temp, temp_yrot);
            guMtxCatF((void *)&arg0->unkC, sp78, (void *)&arg0->unkC);
        } else {
            func_global_asm_806317D4(arg0, (void *)&arg0->unkC, temp_t7, temp, temp_yrot);
        }
    } else {
        if (arg1 != 0) {
            func_global_asm_8063162C(arg0, sp78);
            guMtxCatF((void *)&arg0->unkC, sp78, (void *)&arg0->unkC);
        } else {
            func_global_asm_8063162C(arg0, (void *)&arg0->unkC);
        }
    }

}

// ---------------------------------------------------------------------------------------------
// Hands: a small box per hand in the Kong's colour, drawn with the world's camera right after the
// world, so it is depth tested against it and goes through the eye reprojection like everything
// else. Brighter while it holds on to something.

extern u8 D_global_asm_807444FC;
extern u8 skip_interpolation;
extern u8 skip_persp_interp;

#define VR_HAND_UNIT 100.0f

// Up to this many boxes a frame (two per arm, three per hand), double-buffered with the game's
// display lists.
#define VR_BOXES 12
static Vtx vr_box_vtx[2][VR_BOXES][8];
static Mtx vr_box_mtx[2][VR_BOXES];

// Arm fur, per Kong.
static const u32 vr_arm_colours[5] = {
    0x6A3E1CFF, // DK brown
    0x7A4E2AFF, // Diddy
    0x8A5428FF, // Lanky
    0xA87440FF, // Tiny
    0x553618FF, // Chunky
};

// Hand skin, per Kong (light, like the Kongs' palms).
static const u32 vr_skin_colours[5] = {
    0xE0B080FF, // DK
    0xE8B888FF, // Diddy
    0xE0A878FF, // Lanky
    0xF0C098FF, // Tiny
    0xD8A070FF, // Chunky
};

static void vr_hand_box(Vtx *v, u32 rgba, s32 bright) {
    static const s8 corners[8][3] = {
        { -1, -1, -1 }, { 1, -1, -1 }, { 1, 1, -1 }, { -1, 1, -1 },
        { -1, -1, 1 }, { 1, -1, 1 }, { 1, 1, 1 }, { -1, 1, 1 },
    };
    s32 i;
    for (i = 0; i < 8; i++) {
        // fake lighting: top corners lighter, bottom darker
        s32 shade = corners[i][1] > 0 ? 255 : 150;
        s32 r = ((rgba >> 24) & 0xFF) * shade / 255;
        s32 g = ((rgba >> 16) & 0xFF) * shade / 255;
        s32 b = ((rgba >> 8) & 0xFF) * shade / 255;
        if (bright) {
            r = r + (255 - r) / 2;
            g = g + (255 - g) / 2;
            b = b + (255 - b) / 2;
        }
        v[i].v.ob[0] = (s16)(corners[i][0] * VR_HAND_UNIT);
        v[i].v.ob[1] = (s16)(corners[i][1] * VR_HAND_UNIT * 0.8f);
        v[i].v.ob[2] = (s16)(corners[i][2] * VR_HAND_UNIT);
        v[i].v.flag = 0;
        v[i].v.tc[0] = 0;
        v[i].v.tc[1] = 0;
        v[i].v.cn[0] = (u8)r;
        v[i].v.cn[1] = (u8)g;
        v[i].v.cn[2] = (u8)b;
        v[i].v.cn[3] = 0xFF;
    }
}

static gtl_vec3 vr_v3(f32 x, f32 y, f32 z) {
    gtl_vec3 v;
    v.x = x; v.y = y; v.z = z;
    return v;
}
static gtl_vec3 vr_v3add(gtl_vec3 a, gtl_vec3 b) { return vr_v3(a.x + b.x, a.y + b.y, a.z + b.z); }
static gtl_vec3 vr_v3sub(gtl_vec3 a, gtl_vec3 b) { return vr_v3(a.x - b.x, a.y - b.y, a.z - b.z); }
static gtl_vec3 vr_v3mul(gtl_vec3 a, f32 k) { return vr_v3(a.x * k, a.y * k, a.z * k); }
static f32 vr_v3dot(gtl_vec3 a, gtl_vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static gtl_vec3 vr_v3cross(gtl_vec3 a, gtl_vec3 b) {
    return vr_v3(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x);
}
static f32 vr_v3len(gtl_vec3 a) { return vr_sqrt(vr_v3dot(a, a)); }
static gtl_vec3 vr_v3norm(gtl_vec3 a, gtl_vec3 fallback) {
    f32 l = vr_v3len(a);
    return (l > 1e-4f) ? vr_v3mul(a, 1.0f / l) : fallback;
}

// Interpolation tags for the arm and hand boxes (one per box slot), so RT64 moves them smoothly
// between game frames at the headset's rate instead of in 30 Hz steps.
#define VR_MTXTAG_HANDS 0x7E0000

// One box: centre c, half-extent axes ax, ay, az (right-handed, any lengths). slot: a stable
// number per box, for its interpolation tag.
static Gfx *vr_draw_box(Gfx *dl, s32 buf, s32 *n, s32 slot, u32 rgba, s32 bright, gtl_vec3 c, gtl_vec3 ax, gtl_vec3 ay, gtl_vec3 az) {
    f32 m[4][4];
    Vtx *v;
    Mtx *mx;
    if (*n >= VR_BOXES) {
        return dl;
    }
    v = vr_box_vtx[buf][*n];
    mx = &vr_box_mtx[buf][*n];
    (*n)++;
    vr_hand_box(v, rgba, bright);   // a cube of +-VR_HAND_UNIT, y squashed by 0.8
    m[0][0] = ax.x / VR_HAND_UNIT; m[0][1] = ax.y / VR_HAND_UNIT; m[0][2] = ax.z / VR_HAND_UNIT; m[0][3] = 0.0f;
    m[1][0] = ay.x / (0.8f * VR_HAND_UNIT); m[1][1] = ay.y / (0.8f * VR_HAND_UNIT); m[1][2] = ay.z / (0.8f * VR_HAND_UNIT); m[1][3] = 0.0f;
    m[2][0] = az.x / VR_HAND_UNIT; m[2][1] = az.y / VR_HAND_UNIT; m[2][2] = az.z / VR_HAND_UNIT; m[2][3] = 0.0f;
    m[3][0] = c.x; m[3][1] = c.y; m[3][2] = c.z; m[3][3] = 1.0f;
    guMtxF2L(m, mx);
    if (skip_interpolation) {
        gEXMatrixGroupSkipAll(dl++, VR_MTXTAG_HANDS + slot, G_EX_PUSH, G_MTX_MODELVIEW, G_EX_EDIT_NONE);
    } else {
        gEXMatrixGroupSimpleNormal(dl++, VR_MTXTAG_HANDS + slot, G_EX_PUSH, G_MTX_MODELVIEW, G_EX_EDIT_NONE);
    }
    gSPMatrix(dl++, osVirtualToPhysical(mx), G_MTX_NOPUSH | G_MTX_LOAD | G_MTX_MODELVIEW);
    gSPVertex(dl++, osVirtualToPhysical(v), 8, 0);
    gSP2Triangles(dl++, 0, 2, 1, 0, 0, 3, 2, 0);
    gSP2Triangles(dl++, 4, 5, 6, 0, 4, 6, 7, 0);
    gSP2Triangles(dl++, 0, 1, 5, 0, 0, 5, 4, 0);
    gSP2Triangles(dl++, 3, 7, 6, 0, 3, 6, 2, 0);
    gSP2Triangles(dl++, 0, 4, 7, 0, 0, 7, 3, 0);
    gSP2Triangles(dl++, 1, 2, 6, 0, 1, 6, 5, 0);
    gEXPopMatrixGroup(dl++, G_MTX_MODELVIEW);
    return dl;
}

// A limb from a to b, thickness t (half), with `side` as its sideways axis.
static Gfx *vr_draw_limb(Gfx *dl, s32 buf, s32 *n, s32 slot, u32 rgba, gtl_vec3 a, gtl_vec3 b, f32 t, gtl_vec3 side) {
    gtl_vec3 d = vr_v3sub(b, a);
    f32 len = vr_v3len(d);
    gtl_vec3 z, x, y;
    if (len < 0.2f) {
        return dl;
    }
    z = vr_v3mul(d, 1.0f / len);
    x = vr_v3norm(vr_v3sub(side, vr_v3mul(z, vr_v3dot(side, z))), vr_v3(1.0f, 0.0f, 0.0f));
    y = vr_v3cross(z, x);
    return vr_draw_box(dl, buf, n, slot, rgba, 0, vr_v3mul(vr_v3add(a, b), 0.5f), vr_v3mul(x, t), vr_v3mul(y, t), vr_v3mul(z, len * 0.5f + t * 0.3f));
}

// ---------------------------------------------------------------------------------------------
// The Kong's own arms. A Kong's model is drawn with one world-space matrix per bone (the game
// works them out from the animation just before the draw). In first person we hand the draw a
// copy instead: every bone but the arms shrunk to a point at the eyes, where nothing of it can
// be seen, and the arm bones moved so the shoulder sits by the head and the hand on the
// controller, with the elbow from a two-bone reach. The game's own matrices stay as they are,
// so everything that reads the skeleton (hit spheres, bone positions) sees the normal Kong.

#define VR_ARM_MAX_BONES 64
#define VR_ARM_EXTRA 4

// Per Kong and arm (left, right): upper arm (its origin is the shoulder), forearm (the elbow),
// hand (the wrist), and the bones that move with the hand, fingers first (the first one gives
// the hand's length and which way the fingers point). -1 = none. Read off each Kong's skeleton
// in the idle pose; the right wrist has a second bone (what the Kong holds) on every Kong but
// Diddy. A Kong with no arms here keeps the box arms.
typedef struct VrArmBones {
    s8 upper, fore, hand;
    s8 extra[VR_ARM_EXTRA];
} VrArmBones;

static const VrArmBones vr_arm_bones[5][2] = {
    { { 8, 9, 10, { 11, 12, -1, -1 } }, { 13, 14, 15, { 16, 17, 18, -1 } } },    // DK, 25 bones
    { { 7, 8, 9, { 11, 10, 12, -1 } }, { 13, 14, 15, { 17, 16, 18, -1 } } },     // Diddy, 37 (25-36 tail)
    { { 4, 5, 6, { 7, 8, -1, -1 } }, { 9, 10, 11, { 12, 13, 14, -1 } } },       // Lanky, 21
    { { 20, 21, 22, { 23, 24, 25, -1 } }, { 26, 27, 28, { 29, 30, 31, 32 } } }, // Tiny, 39 (4-19 pigtails)
    { { 4, 5, 6, { 7, 8, 9, -1 } }, { 10, 11, 12, { 13, 14, 15, 16 } } },       // Chunky, 23
};

static const s32 vr_arm_bone_count[5] = { 25, 37, 21, 39, 23 };

static Mtx vr_arm_mtx[2][VR_ARM_MAX_BONES];
static u32 vr_arms_posed_frame = 0xFFFFFFFFu;

// 3x3 rotations, column vectors: (R v)[i] = sum_j R[i][j] v[j]
typedef struct VrRot {
    f32 m[3][3];
} VrRot;

static gtl_vec3 vr_rot_apply(const VrRot *r, gtl_vec3 v) {
    return vr_v3(r->m[0][0] * v.x + r->m[0][1] * v.y + r->m[0][2] * v.z,
                 r->m[1][0] * v.x + r->m[1][1] * v.y + r->m[1][2] * v.z,
                 r->m[2][0] * v.x + r->m[2][1] * v.y + r->m[2][2] * v.z);
}

static VrRot vr_rot_mul(const VrRot *a, const VrRot *b) {
    VrRot r;
    s32 i, j;
    for (i = 0; i < 3; i++) {
        for (j = 0; j < 3; j++) {
            r.m[i][j] = a->m[i][0] * b->m[0][j] + a->m[i][1] * b->m[1][j] + a->m[i][2] * b->m[2][j];
        }
    }
    return r;
}

// The smallest rotation taking unit vector a onto unit vector b.
static VrRot vr_rot_between(gtl_vec3 a, gtl_vec3 b) {
    VrRot r;
    gtl_vec3 v = vr_v3cross(a, b);
    f32 c = vr_v3dot(a, b), k;
    if (c < -0.9999f) {
        // opposite: half a turn about any axis square to a
        gtl_vec3 ax = vr_v3norm(vr_v3cross(a, vr_v3(0.0f, 1.0f, 0.0f)), vr_v3(1.0f, 0.0f, 0.0f));
        r.m[0][0] = 2.0f * ax.x * ax.x - 1.0f; r.m[0][1] = 2.0f * ax.x * ax.y; r.m[0][2] = 2.0f * ax.x * ax.z;
        r.m[1][0] = 2.0f * ax.y * ax.x; r.m[1][1] = 2.0f * ax.y * ax.y - 1.0f; r.m[1][2] = 2.0f * ax.y * ax.z;
        r.m[2][0] = 2.0f * ax.z * ax.x; r.m[2][1] = 2.0f * ax.z * ax.y; r.m[2][2] = 2.0f * ax.z * ax.z - 1.0f;
        return r;
    }
    k = 1.0f / (1.0f + c);
    r.m[0][0] = c + v.x * v.x * k;   r.m[0][1] = v.x * v.y * k - v.z; r.m[0][2] = v.x * v.z * k + v.y;
    r.m[1][0] = v.y * v.x * k + v.z; r.m[1][1] = c + v.y * v.y * k;   r.m[1][2] = v.y * v.z * k - v.x;
    r.m[2][0] = v.z * v.x * k - v.y; r.m[2][1] = v.z * v.y * k + v.x; r.m[2][2] = c + v.z * v.z * k;
    return r;
}

static f32 vr_absf(f32 x) {
    return (x < 0.0f) ? -x : x;
}

static gtl_vec3 vr_mtx_origin(f32 m[4][4]) {
    return vr_v3(m[3][0], m[3][1], m[3][2]);
}

// Bone matrix src (world space, row vectors) turned by r about old pivot p0 and moved so p0
// lands on p1, scaled by k about the pivot.
static void vr_bone_move(f32 src[4][4], Mtx *dst, const VrRot *r, gtl_vec3 p0, gtl_vec3 p1, f32 k) {
    f32 m[4][4];
    s32 i;
    gtl_vec3 t;
    for (i = 0; i < 3; i++) {
        gtl_vec3 row = vr_v3mul(vr_rot_apply(r, vr_v3(src[i][0], src[i][1], src[i][2])), k);
        m[i][0] = row.x; m[i][1] = row.y; m[i][2] = row.z; m[i][3] = 0.0f;
    }
    t = vr_v3add(p1, vr_v3mul(vr_rot_apply(r, vr_v3sub(vr_mtx_origin(src), p0)), k));
    m[3][0] = t.x; m[3][1] = t.y; m[3][2] = t.z; m[3][3] = 1.0f;
    guMtxF2L(m, dst);
}

// A bone shrunk to a point at p (kept a hair above zero size, like the old body hiding).
static void vr_bone_fold(f32 src[4][4], Mtx *dst, gtl_vec3 p) {
    f32 m[4][4];
    s32 i, j;
    for (i = 0; i < 3; i++) {
        for (j = 0; j < 3; j++) {
            m[i][j] = src[i][j] * 0.0001f;
        }
        m[i][3] = 0.0f;
    }
    m[3][0] = p.x; m[3][1] = p.y; m[3][2] = p.z; m[3][3] = 1.0f;
    guMtxF2L(m, dst);
}

// The eye point and the shoulder for arm h, world units (shared with the box arms).
static gtl_vec3 vr_arm_head(void) {
    return vr_v3add(vr_loco.body, vr_v3(0.0f, vr_params.head_height + vr_loco.last_head.y, 0.0f));
}

static gtl_vec3 vr_arm_shoulder(s32 h, gtl_vec3 right) {
    f32 side = (h == 0) ? -1.0f : 1.0f;
    return vr_v3add(vr_v3add(vr_arm_head(), vr_v3mul(right, side * 0.18f * vr_ws)), vr_v3(0.0f, -0.24f * vr_ws, 0.0f));
}

// Where hand h is drawn: on the surface it holds, or a little ahead along its motion when free
// (it reaches the eyes a frame or so after it was sampled).
static gtl_vec3 vr_arm_hand(s32 h) {
    gtl_vec3 hand = vr_loco.hand[h].pos;
    // (late-latched hands are drawn where the loco put them: the host moves them on)
    if (!vr_loco.hand[h].touching && !(vr_hands.late_hands && !vr_real_arms_wanted())) {
        gtl_vec3 v = vr_play_to_world(vr_hands.hand_vel[h], vr_ws * vr_hands.arm_scale);
        hand = vr_v3add(hand, vr_v3mul(v, 0.045f));
    }
    return hand;
}

// The elbow of a two-bone reach from shoulder sh to wrist w, bones l1 and l2, bent out to the
// side and down like the box arms' elbow.
static gtl_vec3 vr_arm_elbow(gtl_vec3 sh, gtl_vec3 w, f32 l1, f32 l2, f32 side, gtl_vec3 right) {
    gtl_vec3 up = vr_v3(0.0f, 1.0f, 0.0f);
    gtl_vec3 d = vr_v3sub(w, sh);
    f32 dist = vr_v3len(d);
    gtl_vec3 dir = vr_v3norm(d, vr_v3mul(up, -1.0f));
    gtl_vec3 bend;
    f32 a, hh, lo = vr_absf(l1 - l2) + 0.01f;
    if (dist < lo) {
        dist = lo;
    }
    if (dist > l1 + l2) {
        dist = l1 + l2;
    }
    a = (l1 * l1 - l2 * l2 + dist * dist) / (2.0f * dist);
    hh = l1 * l1 - a * a;
    hh = (hh > 0.0f) ? vr_sqrt(hh) : 0.0f;
    bend = vr_v3add(vr_v3mul(right, side), vr_v3mul(up, -0.6f));
    bend = vr_v3norm(vr_v3sub(bend, vr_v3mul(dir, vr_v3dot(bend, dir))), right);
    return vr_v3add(vr_v3add(sh, vr_v3mul(dir, a)), vr_v3mul(bend, hh));
}

// Pose one arm into out[] (indexed by bone). 0 if the bones don't make sense.
static s32 vr_pose_arm(const VrArmBones *ab, Mtx *game, Mtx *out, s32 count, s32 h, gtl_vec3 right, gtl_vec3 fwd) {
    f32 mu[4][4], mf[4][4], mh[4][4], mx[4][4];
    gtl_vec3 s0, e0, w0, f0, sh, hand, aim, wrist, elbow, tip;
    f32 l1, l2, lh, k, seg, side = (h == 0) ? -1.0f : 1.0f;
    VrRot r1, r2, r3, t;
    s32 i;

    if (ab->upper < 0 || ab->fore < 0 || ab->hand < 0 || ab->upper >= count || ab->fore >= count || ab->hand >= count) {
        return 0;
    }
    guMtxL2F(mu, &game[(s32)ab->upper]);
    guMtxL2F(mf, &game[(s32)ab->fore]);
    guMtxL2F(mh, &game[(s32)ab->hand]);
    s0 = vr_mtx_origin(mu);
    e0 = vr_mtx_origin(mf);
    w0 = vr_mtx_origin(mh);
    l1 = vr_v3len(vr_v3sub(e0, s0));
    l2 = vr_v3len(vr_v3sub(w0, e0));
    if (l1 < 0.05f || l2 < 0.05f) {
        return 0;   // folded (a cutscene's or an earlier hide), nothing to pose from
    }
    // the hand's length: wrist to the first finger bone
    lh = 0.0f;
    f0 = w0;
    if (ab->extra[0] >= 0 && ab->extra[0] < count) {
        guMtxL2F(mx, &game[(s32)ab->extra[0]]);
        f0 = vr_mtx_origin(mx);
        lh = vr_v3len(vr_v3sub(f0, w0));
    }

    // sized to your reach: shoulder to wrist as long as the box arms' two bones
    seg = 0.36f * vr_ws * vr_hands.arm_scale;
    k = (2.0f * seg) / (l1 + l2);
    if (k < 0.5f) k = 0.5f;
    if (k > 2.0f) k = 2.0f;

    sh = vr_arm_shoulder(h, right);
    hand = vr_arm_hand(h);
    aim = vr_v3norm(vr_play_to_world(vr_hands.hand_dir[h], 1.0f), fwd);
    // the palm's middle goes on the controller, so the wrist sits half a hand back along its aim
    wrist = vr_v3sub(hand, vr_v3mul(aim, 0.5f * lh * k));
    {
        // a reach past the arm's length stretches it rather than leave the hand behind
        f32 dist = vr_v3len(vr_v3sub(wrist, sh));
        if (dist > (l1 + l2) * k * 0.999f) {
            k = dist / ((l1 + l2) * 0.999f);
        }
    }
    elbow = vr_arm_elbow(sh, wrist, l1 * k, l2 * k, side, right);

    r1 = vr_rot_between(vr_v3norm(vr_v3sub(e0, s0), fwd), vr_v3norm(vr_v3sub(elbow, sh), fwd));
    t = vr_rot_between(vr_v3norm(vr_rot_apply(&r1, vr_v3sub(w0, e0)), fwd), vr_v3norm(vr_v3sub(wrist, elbow), fwd));
    r2 = vr_rot_mul(&t, &r1);
    // the hand turns with the controller: its fingers along the aim
    r3 = r2;
    if (lh > 0.05f) {
        tip = vr_v3norm(vr_rot_apply(&r2, vr_v3sub(f0, w0)), aim);
        t = vr_rot_between(tip, aim);
        r3 = vr_rot_mul(&t, &r2);
    }

    vr_bone_move(mu, &out[(s32)ab->upper], &r1, s0, sh, k);
    vr_bone_move(mf, &out[(s32)ab->fore], &r2, e0, elbow, k);
    vr_bone_move(mh, &out[(s32)ab->hand], &r3, w0, wrist, k);
    for (i = 0; i < VR_ARM_EXTRA; i++) {
        s32 b = ab->extra[i];
        if (b >= 0 && b < count) {
            guMtxL2F(mx, &game[b]);
            vr_bone_move(mx, &out[b], &r3, w0, wrist, k);
        }
    }
    return 1;
}

// Called by the actor draw (patches_matrix.c) with the matrices the game is about to draw the
// actor with; returns the ones to draw it with instead.
Mtx *vr_gorilla_pose_body(Actor *actor, Mtx *bones, s32 count) {
    f32 m[4][4];
    s32 i, h, k, ok;
    u8 posed[VR_ARM_MAX_BONES];
    Mtx *out;
    gtl_vec3 eye, right, fwd;
    f32 yaw;

    if (character_change_array == NULL || actor != character_change_array[0].playerPointer
        || bones == NULL || count <= 0 || count > VR_ARM_MAX_BONES) {
        // (more bones than the copy holds: the model reads its matrices from the copy, so the
        // ones past its end would be whatever follows it)
        return bones;
    }
    if (!vr_real_arms_wanted()) {
        if (!((vr_active || vr_pov) && vr_hide_body)) {
            return bones;
        }
        // First person without the Kong's own arms: the whole body folds into the eyes, in the
        // draw's copy only. (Shrinking the actor's matrix instead also shrank the bones its hit
        // spheres come from, so barrels and anything else the body bumps into never felt it.)
        out = vr_arm_mtx[D_global_asm_807444FC & 1];
        eye = vr_arm_head();
        for (i = 0; i < count; i++) {
            guMtxL2F(m, &bones[i]);
            vr_bone_fold(m, &out[i], eye);
        }
        return out;
    }
    out = vr_arm_mtx[D_global_asm_807444FC & 1];
    k = current_character_index[0];
    yaw = vr_yaw + vr_hands.head_yaw;
    fwd = vr_v3(vr_sin(yaw), 0.0f, vr_cos(yaw));
    right = vr_v3(-vr_cos(yaw), 0.0f, vr_sin(yaw));
    eye = vr_arm_head();

    for (i = 0; i < count; i++) {
        posed[i] = 0;
    }
    // the arm table is for each Kong's own skeleton: another model (Gorilla Gone's, an
    // instrument's) has other bones at those numbers, so it keeps the box arms
    ok = (k >= 0 && k <= 4) && count == vr_arm_bone_count[k];
    for (h = 0; h < 2 && ok; h++) {
        const VrArmBones *ab = &vr_arm_bones[k][h];
        ok = vr_pose_arm(ab, bones, out, count, h, right, fwd);
        if (ok) {
            posed[(s32)ab->upper] = posed[(s32)ab->fore] = posed[(s32)ab->hand] = 1;
            for (i = 0; i < VR_ARM_EXTRA; i++) {
                if (ab->extra[i] >= 0 && ab->extra[i] < count) {
                    posed[(s32)ab->extra[i]] = 1;
                }
            }
        }
    }
    // Everything else folds away; without arms (a Kong not in the table), all of it, into the
    // eyes. With the arms out, not into the eyes: the model's triangles that join the arms to the
    // body (the tie, the shoulders) then ran from the camera itself to the arms, streaks right
    // across the view (eye dumps, DK Isles). They fold to a point between the shoulders, a little
    // behind them, where what joins the arms on stays short and out of sight.
    {
        gtl_vec3 fold = eye;
        if (ok) {
            fold = vr_v3add(vr_v3mul(vr_v3add(vr_arm_shoulder(0, right), vr_arm_shoulder(1, right)), 0.5f),
                vr_v3add(vr_v3mul(fwd, -0.08f * vr_ws), vr_v3(0.0f, -0.05f * vr_ws, 0.0f)));
        }
        for (i = 0; i < count; i++) {
            if (!ok || !posed[i]) {
                guMtxL2F(m, &bones[i]);
                vr_bone_fold(m, &out[i], fold);
            }
        }
    }
    if (ok) {
        vr_arms_posed_frame = vr_frame;
    }
    return out;
}

// Gorilla Tag-style arms: shoulder, elbow (bent out and down, two-bone reach), hand. The hand is a
// palm with fingers and a thumb, turned with the controller's aim; it brightens on a surface.
Gfx *vr_gorilla_draw_hands(Gfx *dl) {
    CharacterChange *cc;
    s32 buf, h, k, n = 0;
    f32 ws = vr_ws, hr = vr_params.hand_radius;
    f32 yaw = vr_yaw + vr_hands.head_yaw;
    gtl_vec3 right, fwd, up = vr_v3(0.0f, 1.0f, 0.0f);

    if (!vr_active || character_change_array == NULL) {
        return dl;
    }
    if (vr_real_arms_wanted() && vr_arms_posed_frame == vr_frame) {
        return dl;   // the Kong's own arms are out
    }
    cc = &character_change_array[0];
    buf = D_global_asm_807444FC;
    k = current_character_index[0];
    if (k < 0 || k > 4) {
        k = 0;
    }
    // the head's facing, flat (game convention: forward = (sin, cos), right = (-cos, sin))
    fwd = vr_v3(vr_sin(yaw), 0.0f, vr_cos(yaw));
    right = vr_v3(-vr_cos(yaw), 0.0f, vr_sin(yaw));

    gDPPipeSync(dl++);
    gDPSetCycleType(dl++, G_CYC_1CYCLE);
    gDPSetRenderMode(dl++, G_RM_AA_ZB_OPA_SURF, G_RM_AA_ZB_OPA_SURF2);
    gDPSetCombineMode(dl++, G_CC_SHADE, G_CC_SHADE);
    gSPLoadGeometryMode(dl++, 0);
    gSPSetGeometryMode(dl++, G_SHADE | G_ZBUFFER | G_CULL_BACK);
    if (skip_interpolation || skip_persp_interp) {
        gEXMatrixGroupSkipAllAspect(dl++, MTXTAG_CAMERAPROJECTION, G_EX_NOPUSH, G_MTX_PROJECTION, G_EX_EDIT_NONE, G_EX_ASPECT_AUTO);
    } else {
        gEXMatrixGroupSimpleNormal(dl++, MTXTAG_CAMERAPROJECTION, G_EX_NOPUSH, G_MTX_PROJECTION, G_EX_EDIT_NONE);
    }
    gSPMatrix(dl++, osVirtualToPhysical(&cc->unk88[buf]), G_MTX_NOPUSH | G_MTX_LOAD | G_MTX_PROJECTION);
    gSPMatrix(dl++, osVirtualToPhysical(&cc->unk8[buf]), G_MTX_NOPUSH | G_MTX_MUL | G_MTX_PROJECTION);

    for (h = 0; h < 2; h++) {
        f32 side = (h == 0) ? -1.0f : 1.0f;
        gtl_vec3 sh = vr_arm_shoulder(h, right);
        gtl_vec3 hand = vr_arm_hand(h);
        gtl_vec3 d = vr_v3sub(hand, sh);
        f32 dist = vr_v3len(d);
        f32 seg = 0.36f * ws * vr_hands.arm_scale;   // upper arm = forearm
        gtl_vec3 dir = vr_v3norm(d, vr_v3mul(up, -1.0f));
        gtl_vec3 bend, elbow, aim, palm_up, palm_side;
        f32 reach, out;
        u32 fur = vr_arm_colours[k], skin = vr_skin_colours[k];
        s32 on = vr_loco.hand[h].touching;

        // elbow: halfway, pushed out sideways and down by what the two bones have left over
        reach = dist * 0.5f;
        out = (reach < seg) ? vr_sqrt(seg * seg - reach * reach) : 0.0f;
        bend = vr_v3add(vr_v3mul(right, side), vr_v3mul(up, -0.6f));
        bend = vr_v3norm(vr_v3sub(bend, vr_v3mul(dir, vr_v3dot(bend, dir))), right);
        elbow = vr_v3add(vr_v3add(sh, vr_v3mul(d, 0.5f)), vr_v3mul(bend, out));

        dl = vr_draw_limb(dl, buf, &n, h * 5 + 0, fur, sh, elbow, hr * 0.95f, right);
        dl = vr_draw_limb(dl, buf, &n, h * 5 + 1, fur, elbow, hand, hr * 0.8f, right);

        // the hand: forward along the controller's aim, palm down-ish
        aim = vr_v3norm(vr_play_to_world(vr_hands.hand_dir[h], 1.0f), fwd);
        palm_side = vr_v3norm(vr_v3cross(up, aim), vr_v3mul(right, -1.0f));   // the hand's left
        palm_up = vr_v3cross(aim, palm_side);
        // palm
        dl = vr_draw_box(dl, buf, &n, h * 5 + 2, skin, on, hand, vr_v3mul(palm_side, hr * 1.0f), vr_v3mul(palm_up, hr * 0.45f),
            vr_v3mul(aim, hr * 0.9f));
        // fingers, curled forward and a little down
        dl = vr_draw_box(dl, buf, &n, h * 5 + 3, skin, on,
            vr_v3add(vr_v3add(hand, vr_v3mul(aim, hr * 1.55f)), vr_v3mul(palm_up, -hr * 0.25f)),
            vr_v3mul(palm_side, hr * 0.95f), vr_v3mul(palm_up, hr * 0.35f), vr_v3mul(aim, hr * 0.6f));
        // thumb, on the inner side (palm_side points to the hand's left)
        dl = vr_draw_box(dl, buf, &n, h * 5 + 4, skin, on,
            vr_v3add(vr_v3add(hand, vr_v3mul(palm_side, side * hr * 1.15f)), vr_v3mul(aim, hr * 0.5f)),
            vr_v3mul(palm_side, hr * 0.3f), vr_v3mul(palm_up, hr * 0.3f), vr_v3mul(aim, hr * 0.55f));
    }
    gDPPipeSync(dl++);
    return dl;
}

s32 vr_gorilla_hide_cutscene_bars(void) {
    return recomp_vr_is_active() && vr_hands.hide_cutscene_bars;
}

// ---------------------------------------------------------------------------------------------
// Hands pick things up. Bananas, coins, crystals, ammo, film, melons and the rest are grid items
// the game collects within a sphere around the player (func_global_asm_806F4D70 sets it each
// frame and clears the extra spheres; func_global_asm_806F4DC0 adds one, as the races do for
// their path nodes). With arm locomotion each hand gets its own sphere, so reaching out and
// touching an item collects it.

typedef struct VrGridBounds {
    f32 x, y, z, radius;
} VrGridBounds;
extern VrGridBounds D_global_asm_807FD740[];
extern void *D_global_asm_807FD780[];
void func_global_asm_806F4DC0(u8 playerIndex, f32 x, f32 y, f32 z, f32 radius);

// @recomp: the player's collection sphere, plus one per hand in arm locomotion.
RECOMP_PATCH void func_global_asm_806F4D70(u8 playerIndex, f32 x, f32 y, f32 z, f32 radius) {
    s32 h;
    D_global_asm_807FD740[playerIndex].x = x;
    D_global_asm_807FD740[playerIndex].y = y;
    D_global_asm_807FD740[playerIndex].z = z;
    D_global_asm_807FD740[playerIndex].radius = radius;
    D_global_asm_807FD780[playerIndex] = NULL;
    if (playerIndex == 0 && vr_active && vr_body_mode == VR_BODY_ARMS) {
        for (h = 0; h < 2; h++) {
            func_global_asm_806F4DC0(playerIndex, vr_loco.hand[h].pos.x, vr_loco.hand[h].pos.y, vr_loco.hand[h].pos.z,
                vr_params.hand_radius * 2.5f);
        }
    }
}

// The pause menu floats over the held 3D world in VR (pause_overlay): the screenshot of the world
// the game draws behind it is left out (patches_framebuffer.c), so only the menu is on its layer.
s32 vr_pause_overlay_on(void) {
    return recomp_vr_is_active() && vr_hands.pause_overlay;
}

// ---------------------------------------------------------------------------------------------
// The wrist HUD keeps the stats up (the user: the melons and all the counters always show, on the
// arms). The game shows a counter for a few seconds when it changes (its slot queue, gSlotQueue at
// 0x80754280: 15 slots of 0x30 bytes, `visible` at 0x06 keeps one up until cleared, `state` at 0x20,
// 0 hidden to 3 fading out) and the melons the same way (the player slot's health HUD: flags 0x2E2,
// mode 0x2E4, 0 hidden, 1 showing, 2 shown, 3 hiding, and its timer 0x2E5). In play with the wrist
// HUD on, the counters are asked up and kept (the game's own "show and keep") and the melons'
// timer never runs out; out of play (cutscenes, menus, the pause) the ones kept up are let go, so
// the game hides them as it always does.
void func_global_asm_806F8BC4(s32 slot, u8 keep, s32 delay);   // slotQueueUpdate
void func_global_asm_806F8CFC(s32 slot, s32 unused);           // slotQueueClearFlags
void *func_global_asm_806FACE8(s32 slot);                       // slotQueueGetSpriteAsset

static u32 vr_hud_kept;    // the counter slots this keeps up

static s32 vr_hud_slot_wanted(u8 *slot, s32 i) {
    u16 *value = *(u16 **)slot;
    if (i == 0 || i == 1 || i == 8) {
        return 1;          // coloured bananas, coins, golden bananas: always
    }
    // ammo, oranges, crystals, film, instrument: once there's some (a camera with no film yet,
    // say, isn't a counter of nothing on the arm)
    return value != NULL && *value != 0;
}

void vr_hud_keep(s32 in_play) {
    static const u8 slots[] = { 0, 1, 2, 4, 5, 6, 7, 8 };
    u8 *queue = *(u8 **)VR_HUD_POINTER;
    // The counters are only asked up once a map has been in play a second with its load pause
    // over (the game rebuilds the counter queue as a map loads).
    static s32 settle_map = -1, settle_frames;
    s32 settled;
    s32 want;
    s32 k;
    if (current_map != settle_map) {
        settle_map = current_map;
        settle_frames = 0;
        if (vr_hud_kept != 0) {
            recomp_printf("[vr-hud] map changed with counters kept up (%X)\n", vr_hud_kept);
        }
        vr_hud_kept = 0;   // (that queue is gone with the map; nothing of it to clear)
    }
    if (!in_play || is_cutscene_active || *(s8 *)0x80744504 != 0) {   // gMapLoadPauseFrames
        settle_frames = 0;
    } else if (settle_frames < 60) {
        settle_frames++;
    }
    settled = settle_frames >= 60;
    want = settled && recomp_vr_is_active() && vr_hands.hud_always && cc_number_of_players < 2
        && character_change_array != NULL;
    static u32 vr_hud_log;
    if ((++vr_hud_log % 1800) == 1 && in_play) {
        recomp_printf("[vr-hud] keep: want %d (active %d, setting %d, players %d, cutscene %d, queue %08X)", want,
            recomp_vr_is_active(), vr_hands.hud_always, cc_number_of_players, is_cutscene_active, (u32)queue);
        if (queue != NULL) {
            for (k = 0; k < 9; k++) {
                recomp_printf(" %d:%d/%d", k, *(s32 *)(queue + k * 0x30 + 0x20), queue[k * 0x30 + 0x06]);
            }
        }
        if (character_change_array != NULL) {
            u8 *ps = (u8 *)character_change_array;
            recomp_printf(" melons mode %d flags %X timer %d reveal %d active %d count %d pause %X loadpause %d trans %d",
                ps[0x2E4], *(u16 *)(ps + 0x2E2), ps[0x2E5], *(u16 *)(ps + 0x2E0), ps[0], D_global_asm_807FC950[0x2FC],
                *(u32 *)0x807FBB60, *(s8 *)0x80744504, func_global_asm_80714464());
            recomp_printf(" screenflags %X letterbox %d", *(u8 *)0x8076A0B1, *(u8 *)0x8076A0B3);
        }
        recomp_printf("\n");
    }
    if (queue == NULL) {
        vr_hud_kept = 0;
        return;
    }
    for (k = 0; k < (s32)sizeof(slots); k++) {
        s32 i = slots[k];
        u8 *slot = queue + i * 0x30;
        s32 state = *(s32 *)(slot + 0x20);
        if (want && vr_hud_slot_wanted(slot, i)) {
            if (i == 8 && current_map == 0xF) {
                continue;   // (the game shows no golden bananas there, only their total)
            }
            if (func_global_asm_806FACE8(i) == NULL) {
                continue;   // no sprite for it now: Rambi and Enguarde have none (the game shows
                            // no counters as them; asking one up crashed in the Rambi Arena)
            }
            if (slot[0x06] == 0 || state == 0 || state == 3) {
                if (!(vr_hud_kept & (1u << i))) {
                    recomp_printf("[vr-hud] up: slot %d in map %d (state %d, value %08X)\n", i, current_map, state,
                        *(u32 *)slot);
                }
                func_global_asm_806F8BC4(i, 1, 0);
            }
            vr_hud_kept |= 1u << i;
        } else if (!want && (vr_hud_kept & (1u << i))) {
            func_global_asm_806F8CFC(i, 0);   // (play stopped in this map: a cutscene or the pause)
            vr_hud_kept &= ~(1u << i);
        }
    }
    if (want) {
        u8 *ps = (u8 *)character_change_array;
        u8 mode = ps[0x2E4];
        if (*(u16 *)(ps + 0x2E2) & 0x20) {
            return;            // the game has the melons switched off here
        }
        if (mode == 2) {
            ps[0x2E5] = 50;    // shown: its timer starts over, so it never hides
        } else if (mode == 0 || mode == 3) {
            *(u16 *)(ps + 0x2E2) |= 1;   // hidden or hiding: shown again (the game's own request)
        }
    }
}

// ---------------------------------------------------------------------------------------------
// The game's grabs. Every change of player action goes through setAction's queue (the decomp's
// playerStateQueueCallback, 0x806EB0C0): a ledge hang (0xA, state 91), a tree or pole (0xB, state
// 89; proxPathAttach queues it on reaching a climbable of path type 1), a vine (0xC, state 87).
// The ledge and the tree snap the Kong's body onto the thing (D54: "it puts the actual gorilla
// body on there"), so in arm locomotion they're dropped: the grips climb the same climbables
// (vr_climbable_dist reads the game's list). Vines keep the game's swing.
extern s32 D_global_asm_807FD6F0[];
static s32 vr_action_log_budget = 400;

static s32 vr_action_blocked(s16 action) {
    if (!vr_active || vr_scripted || vr_body_mode == VR_BODY_BARREL) {
        return 0;
    }
    // (in any other body mode: hanging still in the air reads as climbing, and a tree reached
    // then latched the Kong on all the same)
    return action == 0xA || action == 0xB;
}

// @recomp: drops the grabs above in arm locomotion; diag_climb logs each action.
RECOMP_PATCH u8 setAction(s16 actionIndex, Actor *actor, u8 playerIndex) {
    s32 blocked = (playerIndex == 0) && vr_action_blocked(actionIndex);
    if (playerIndex == 0 && vr_hands.diag_climb != 0 && vr_action_log_budget > 0) {
        vr_action_log_budget--;
        recomp_printf("[vr-loco] action 0x%X queued (state %d)%s\n", actionIndex,
            character_change_array[0].playerPointer != NULL ? character_change_array[0].playerPointer->control_state : -1,
            blocked ? ", dropped" : "");
    }
    if (blocked) {
        return FALSE;
    }
    if (character_change_array[playerIndex].action_initiated < actionIndex) {
        character_change_array[playerIndex].action_initiated = actionIndex;
        character_change_array[playerIndex].unk2A0 = actor;
        character_change_array[playerIndex].unk2A8 = D_global_asm_807FD6F0[0];
        character_change_array[playerIndex].unk2AC = D_global_asm_807FD6F0[1];
        character_change_array[playerIndex].unk2B0 = D_global_asm_807FD6F0[2];
        if (actor) {
            character_change_array[playerIndex].unk2A4 = actor->unk54;
        }
        return TRUE;
    }
    return FALSE;
}
