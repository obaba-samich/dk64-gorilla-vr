// Arm locomotion: what the host hands the game each game frame (controllers) and what the game
// hands back (where the body and hands ended up). Both are plain 32-bit words so the patches can
// read and write them straight out of RDRAM. The MIPS side mirrors these in patches/vr_gorilla.h;
// src/game/vr_api.cpp static_asserts the sizes.
#ifndef DK64VR_GORILLA_H
#define DK64VR_GORILLA_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Controller buttons, dk64vr_hands.buttons
enum {
    DK64VR_BTN_A = 1 << 0,          // right A
    DK64VR_BTN_B = 1 << 1,          // right B
    DK64VR_BTN_X = 1 << 2,          // left X
    DK64VR_BTN_Y = 1 << 3,          // left Y
    DK64VR_BTN_LSTICK = 1 << 4,
    DK64VR_BTN_RSTICK = 1 << 5,
    DK64VR_BTN_MENU = 1 << 6
};

// Host to game. Positions in metres in the recentred play space: x right, y up, z towards the
// back (OpenXR convention), origin where the head was at the last recentre.
typedef struct dk64vr_hands {
    uint32_t seq;            // bumps every display frame the host writes it
    int32_t valid;           // tracking is live and the session is focused
    float head[3];
    float head_yaw;          // radians, counter-clockwise from above, 0 = recentre forward
    float hand[2][3];        // 0 left, 1 right (aim pose position)
    float hand_dir[2][3];    // aim pose forward (unit)
    float hand_vel[2][3];    // metres per second
    float grip[2];
    float trigger[2];
    uint32_t buttons;
    float stick[2][2];       // [hand][x,y], y up
    float world_scale;       // game units per metre for arm locomotion
    float arm_scale;         // multiplier on real arm reach
    float jump_multiplier;
    float max_jump_speed;    // metres per second
    int32_t gorilla;         // arm locomotion on
    int32_t stick_move;      // comfort smooth locomotion on the left stick
    int32_t gestures;        // ability gestures on
    int32_t dominant;        // gun hand, 0 left 1 right
    int32_t duck_crouch;     // ducking holds Z
    int32_t tag_anywhere;    // left stick flick swaps Kong (experimental)
    int32_t diag_tag;        // diagnostics: a swap each time this counter changes, freed or not
    int32_t warp_req;        // Testing tab: warp each time this counter changes...
    int32_t warp_map;        // ...to this map
    int32_t warp_exit;       // ...and exit
    int32_t unlock_req;      // Testing tab: unlock everything each time this counter changes
    float floor_y;           // the real floor's height in the play space (metres, so usually
                             // minus your eye height): the game's floor goes there
    int32_t match_height;    // size the world so your eye height is the Kong's (else world_scale)
    int32_t hide_cutscene_bars; // immersive cutscenes: no letterbox bars stuck to your view
    int32_t cutscene_pov;    // shops' cutscenes start in first person (the Kong's eyes)
    int32_t pov_choice;      // this cutscene: -1 its default, 0 third person, 1 first person
    int32_t diag_climb;      // diagnostics: 1 put the Kong at the nearest tree (climb it), 2 drop it in water (swim), 3 walk into a barrel,
                             //   6/7/8 diag_wall: in front of a wall, pressing it / climbing it / thrown at it
                             //   9/10 diag_vine: put on the nearest vine / hanging on it
    int32_t real_arms;       // first person shows the Kong's own arms (else the box arms)
    float head_look_up;      // sine of the head's pitch (1 straight up): swimming heads that way
    int32_t swim_grip;       // swimming: a closed grip strokes (MonkeSwim's trigger); 0: any movement
    float swim_accel;        // swimming: speed gained per second per hand speed (MonkeSwim 1.17)
    int32_t hud_always;      // the HUD is on the wrists: the game keeps its counters and melons up
    int32_t pause_overlay;   // the pause menu floats over the held 3D world: no screenshot behind it
    float hand_palm[2][3];   // the controller's side axis (unit): the way the palm faces, either sign
    float swim_palm;         // swimming: how much a hand's push depends on its palm facing its motion (0: not)
    int32_t grip_walls;      // a closed grip holds on to any wall or trunk its hand touches (not only known climbables)
    int32_t late_hands;      // the host late-latches the free hands (draw them unpredicted; publish what was drawn)
} dk64vr_hands;

// Game to host, once per game frame. Game units, world space.
typedef struct dk64vr_body {
    uint32_t frame;
    int32_t active;          // the game is driving a first-person body this frame
    float head[3];           // camera position
    float yaw;               // body heading, radians, game convention (0 = +z)
    float hand[2][3];        // where the hands are drawn (on surfaces when touching)
    int32_t touching[2];
    float speed;             // body speed, units per second (stats overlay)
    float launch_speed;      // last launch, units per second
    int32_t launch_count;    // bumps on every release that should become a jump
    int32_t haptic[2];       // 0 none, else strength in percent for this frame
    uint32_t press;          // N64 buttons the gestures hold until the next game frame
    int32_t stick_valid;     // the gestures drive the N64 stick (climbing)
    float stick[2];          // -1..1, y up
    int32_t gun_out;
    int32_t stick_free;      // long in the air (Rocketbarrel, glides): the left stick steers
    int32_t mode;            // DK64VR_BODY_* below, for the log and the HUD
    float world_scale;       // game units per metre the game used this frame (camera, hands)
    float eye_floor_gap;     // head[1] over the floor under the body, units (0: unknown)
    // Late-latched hands (D54): what the game drew each free hand from this frame, so the host
    // can move it to where the controller is at display time (rt64_vr_late.h).
    float hand_off[2][3];    // the hand's offset from the game's head point (world, held to the reach)
    float hand_aim[2][3];    // the aim the hand was drawn along (world, unit)
    float head_y;            // the head's height in the game's head point (world units over the anchor)
    float hand_k;            // world units per metre of hand offset (world_scale * arm_scale)
    float hand_reach;        // the longest hand offset, units
    int32_t late_ok[2];      // hand h was drawn as a free box hand from these numbers
} dk64vr_body;

enum {
    DK64VR_BODY_OFF = 0,          // not driving (menus, cutscenes, setting off)
    DK64VR_BODY_ARMS = 1,         // arm locomotion, first person
    DK64VR_BODY_THIRD_PERSON = 2, // vehicles, animal buddies, scripted moves (blasts, cutscenes)
    DK64VR_BODY_BARREL = 3,       // inside a Tag Barrel: lean to turn it
    DK64VR_BODY_CLIMB = 4,        // on a tree, ladder or vine: first person, hands climb
    DK64VR_BODY_POV = 5           // a cutscene seen through the Kong's eyes (head valid, not driven)
};

void dk64vr_publish_hands(const dk64vr_hands *hands);
void dk64vr_get_hands(dk64vr_hands *out);
void dk64vr_publish_body(const dk64vr_body *body);
// Latest two body snapshots, for interpolation at display rate.
void dk64vr_get_bodies(dk64vr_body *previous, dk64vr_body *latest);

#ifdef __cplusplus
}
#endif

#endif
