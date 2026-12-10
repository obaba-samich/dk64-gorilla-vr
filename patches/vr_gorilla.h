// Arm locomotion, game side. Mirrors src/vr/include/dk64vr_gorilla.h word for word.
#ifndef __VR_GORILLA_H__
#define __VR_GORILLA_H__

#include "patch_helpers.h"

#ifdef MIPS
typedef struct VrHands {
    u32 seq;
    s32 valid;
    f32 head[3];
    f32 head_yaw;
    f32 hand[2][3];
    f32 hand_dir[2][3];
    f32 hand_vel[2][3];
    f32 grip[2];
    f32 trigger[2];
    u32 buttons;
    f32 stick[2][2];
    f32 world_scale;
    f32 arm_scale;
    f32 jump_multiplier;
    f32 max_jump_speed;
    s32 gorilla;
    s32 stick_move;
    s32 gestures;
    s32 dominant;
    s32 duck_crouch;
    s32 tag_anywhere;
    s32 diag_tag;
    s32 warp_req;
    s32 warp_map;
    s32 warp_exit;
    s32 unlock_req;
    f32 floor_y;
    s32 match_height;
    s32 hide_cutscene_bars;
    s32 cutscene_pov;
    s32 pov_choice;
    s32 diag_climb;
    s32 real_arms;
    f32 head_look_up;
    s32 swim_grip;
    f32 swim_accel;
    s32 hud_always;
    s32 pause_overlay;
    f32 hand_palm[2][3];
    f32 swim_palm;
    s32 grip_walls;
    s32 late_hands;
} VrHands;

typedef struct VrBody {
    u32 frame;
    s32 active;
    f32 head[3];
    f32 yaw;
    f32 hand[2][3];
    s32 touching[2];
    f32 speed;
    f32 launch_speed;
    s32 launch_count;
    s32 haptic[2];
    u32 press;
    s32 stick_valid;
    f32 stick[2];
    s32 gun_out;
    s32 stick_free;
    s32 mode;
    f32 world_scale;
    f32 eye_floor_gap;
    f32 hand_off[2][3];
    f32 hand_aim[2][3];
    f32 head_y;
    f32 hand_k;
    f32 hand_reach;
    s32 late_ok[2];
} VrBody;

#define VR_BODY_OFF 0
#define VR_BODY_ARMS 1
#define VR_BODY_THIRD_PERSON 2
#define VR_BODY_BARREL 3
#define VR_BODY_CLIMB 4
#define VR_BODY_POV 5

#define VR_BTN_A (1 << 0)
#define VR_BTN_B (1 << 1)
#define VR_BTN_X (1 << 2)
#define VR_BTN_Y (1 << 3)
#endif

DECLARE_FUNC(void, recomp_vr_get_hands, struct VrHands*);
DECLARE_FUNC(void, recomp_vr_publish_body, const struct VrBody*);

#ifdef MIPS
// Once per game frame, before the actors update (boot_logos_patches.c).
void vr_gorilla_pre_frame(void);
// Once per game frame, after the frame is built (vr_frame_hook).
void vr_gorilla_post_frame(void);
// The wrist HUD: the game's counters and melons stay up through play (in_play: gameplay or first person).
void vr_hud_keep(s32 in_play);
// Draws the hands; called right after the world in the frame's display list.
Gfx *vr_gorilla_draw_hands(Gfx *dl);
// The player's bone matrices, just before its model is drawn. In first person returns a copy
// with every bone but the arms folded away and the arms posed to the controllers.
Mtx *vr_gorilla_pose_body(Actor *actor, Mtx *bones, s32 count);
s32 vr_gorilla_hide_cutscene_bars(void);
#endif

#endif
