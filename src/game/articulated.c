#include "fixed_point.h"
#include "articulated.h"
#include "matrix.h"
#include "model_owners.h"
#include "model_geometry.h"
#include "view_direction.h"
#include "math3d.h"
#include "game_error.h"

/* Each offline style draws all joints from one model. The podium
 * overrides the model according to the driver's rank. */
struct StccActorStyle {
    bool use_frontend;
    uint8_t parts[STCC_JOINT_COUNT];
};

static const StccActorStyle styles[] = {
    {false, {36, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32, 33, 34, 35}},
    {true, {16, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15}},
    {true, {50, 34, 35, 36, 37, 38, 39, 40, 41, 42, 43, 44, 45, 46, 47, 48, 49}},
    {true, {33, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32}},
    {true, {67, 51, 52, 53, 54, 55, 56, 57, 58, 59, 60, 61, 62, 63, 64, 65, 66}},
    {false, {6, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 0, 1, 2, 3, 4, 5}},
    {false, {16, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15}},
    {false, {17, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15}},
    {false, {18, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15}},
    {false, {19, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15}},
    {false, {53, 37, 38, 39, 40, 41, 42, 43, 44, 45, 46, 47, 48, 49, 50, 51, 52}},
};

const StccActorStyle *stcc_actor_style(unsigned variant) {
    static const uint8_t style_for_variant[] = {
        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,  0,  0,  0,  0, 0, 0, 0, 0,
        0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2,  2,  2,  3,  3, 3, 3, 4, 4,
        4, 4, 1, 1, 1, 1, 5, 5, 5, 5, 6, 7, 8, 9, 10, 10, 10, 10, 6, 7, 8, 9};
    if (variant >= sizeof style_for_variant)
        stcc_fatal("Unknown actor variant");

    return &styles[style_for_variant[variant]];
}

static void submit(StccModelResource *model, unsigned header) {
    if (!model)
        stcc_fatal("Actor has no model");

    stcc_submit_model(model, header, STCC_MESH_OBJECT);
}

static void draw_shadow(const StccMotionFrame *pose, bool mirrored) {
    const StccMotionPose *first = &pose->joints[STCC_FOOT_A];
    const StccMotionPose *second = &pose->joints[STCC_FOOT_B];
    uint32_t position[3], x = (uint32_t)((int32_t)first->translation[0] + second->translation[0]);
    uint32_t z = (uint32_t)((int32_t)first->translation[2] + second->translation[2]);
    if (mirrored)
        x = 0u - x;
    position[0] = stcc_sar32(x, 1) << 8;
    position[1] = 0;
    position[2] = stcc_sar32(z, 1) << 8;
    stcc_push_matrix();
    stcc_scene_translate(position);
    stcc_scene_scale(0x18000, 0x18000, 0x18000);
    submit(stcc_models.frontend, 34);
    stcc_pop_matrix();
}

/* Each joint uses the actor's world transform independently. */
static void draw_parts(const StccActorStyle *style,
                       StccModelResource *model,
                       const StccMotionFrame *pose,
                       bool mirrored) {
    for (unsigned i = 0; i < STCC_JOINT_COUNT; ++i) {
        stcc_push_matrix();
        stcc_apply_pose(&pose->joints[i], mirrored);
        submit(model, style->parts[i]);
        stcc_pop_matrix();
    }
}

static void draw_body(const StccActorStyle *style, const StccMotionFrame *pose, bool mirrored) {
    draw_shadow(pose, mirrored);
    draw_parts(
        style, style->use_frontend ? stcc_models.frontend : stcc_models.qualifier, pose, mirrored);
}

static uint32_t advance(const StccMotionClip *clip, uint32_t frame, uint32_t step, bool loop) {
    uint32_t next = frame + step;
    if (stcc_i32(stcc_abs32(next)) >= (int32_t)clip->frame_count)
        return loop ? 0 : clip->frame_count - 1;
    return next;
}

uint32_t stcc_draw_actor(const StccMotionClip *clip,
                         const StccActorStyle *style,
                         uint32_t frame,
                         uint32_t step,
                         bool mirrored) {
    draw_body(style, stcc_motion_frame(clip, frame), mirrored);
    return advance(clip, frame, step, false);
}

uint32_t
stcc_draw_podium_actor(const StccActorStyle *style, uint32_t frame, StccModelResource *model) {
    const StccMotionClip *clip = stcc_motion_clip(0);
    /* The last stored pose is replaced by pose zero before drawing. */
    unsigned index = stcc_abs32(frame) == clip->frame_count - 1 ? 0 : frame;
    draw_parts(style, model, stcc_motion_frame(clip, index), false);
    return advance(clip, frame, 1, true);
}

uint32_t stcc_draw_prop_actor(const StccActorStyle *style, uint32_t frame, uint32_t step) {
    static const StccMotionPose grip = {{23, -20, 20}, {-208, -776, 479}};
    const StccMotionClip *clip = stcc_motion_clip(2);
    const StccMotionFrame *pose = stcc_motion_frame(clip, frame);

    stcc_push_matrix();
    stcc_apply_pose(&pose->joints[STCC_HAND_B], false);
    stcc_apply_pose(&grip, false);
    submit(stcc_models.frontend, 38);
    stcc_pop_matrix();

    draw_body(style, pose, false);
    return advance(clip, frame, step, true);
}

/* Preserve the two distinct fixed-point rounding orders during the turn. */
uint32_t
stcc_draw_turning_actor(const StccActorStyle *style, uint32_t frame, uint32_t step, bool mirrored) {
    const StccMotionClip *clip = stcc_motion_clip(1);
    const StccMotionFrame *pose = stcc_motion_frame(clip, frame);
    uint32_t first[3], second[3], delta[3], angle, index = stcc_abs32(frame);
    unsigned axis;

    if (mirrored) {
        if (index < 128)
            angle = 0;
        else if (index < 143)
            angle = stcc_wrap_angle(0u - stcc_q16_mul((frame - 128) << 17, 0x1ace));
        else
            angle = 0x3243f;
    } else {
        if (index < 128)
            angle = 0x3243f;
        else if (index < 143)
            angle = stcc_wrap_angle(0x3243f - 2u * stcc_q16_mul((frame - 128) << 16, 0x1ace));
        else
            angle = 0;
    }

    stcc_pose_position(&pose->joints[STCC_HAND_A], first);
    stcc_pose_position(&pose->joints[STCC_HAND_B], second);
    second[0] -= 0xa3d;
    second[1] += 0x11eb;
    if (mirrored) {
        first[0] = 0u - first[0];
        second[0] = 0u - second[0];
    }
    for (axis = 0; axis < 3; ++axis)
        delta[axis] = first[axis] - second[axis];
    stcc_push_matrix();
    stcc_scene_translate(first);
    stcc_aim_model(delta);
    stcc_scene_rotate(STCC_Y, 0xfffe6de1);
    stcc_scene_rotate(STCC_X, angle);
    submit(stcc_models.frontend, 40);
    stcc_pop_matrix();

    draw_body(style, pose, mirrored);
    return advance(clip, frame, step, false);
}

StccWheelGrip stcc_wheel_grip(const StccMotionFrame *pose) {
    uint32_t first[3], second[3];
    stcc_pose_position(&pose->joints[STCC_HAND_A], first);
    stcc_pose_position(&pose->joints[STCC_HAND_B], second);

    StccWheelGrip grip;
    for (unsigned axis = 0; axis < 3; ++axis) {
        grip.center[axis] = stcc_q16_mul(first[axis] + second[axis], 0x8000);
        grip.direction[axis] = second[axis] - first[axis];
    }
    return grip;
}

void stcc_draw_pit_wheel(StccModelResource *model,
                         const StccWheelGrip *grip,
                         const uint32_t offset[3],
                         uint32_t angle) {
    stcc_push_matrix();
    stcc_scene_translate(offset);
    stcc_scene_translate(grip->center);
    stcc_aim_model(grip->direction);
    stcc_scene_rotate(STCC_Z, angle);
    stcc_scene_scale(0xb333, 0x10000, 0x10000);
    submit(model, 2);
    stcc_pop_matrix();
}

uint32_t stcc_draw_recovery_mechanic(const StccActorStyle *style,
                                     uint32_t frame,
                                     uint32_t step,
                                     StccModelResource *prop) {
    static const uint32_t prop_offset[3] = {8519, 0, 0};
    static const StccMotionPose attached = {{17, 20, 0}, {-7, -59, 40}};
    const StccMotionClip *clip = stcc_motion_clip(2);
    const StccMotionFrame *pose = stcc_motion_frame(clip, frame);
    uint32_t angle = 0;
    unsigned index = stcc_abs32(frame);

    if (!prop)
        stcc_fatal("Missing recovery prop");

    if (index >= 180 && index < 200)
        angle = stcc_q16_mul((frame - 180) << 16, 0xa0d);
    else if (index >= 200 && index < 237)
        angle = 0x1921f;
    else if (index >= 237 && index < 257)
        angle = 0x1921f - stcc_q16_mul((frame - 237) << 16, 0xa0d);
    else if (index >= 272 && index < 292)
        angle = stcc_q16_mul((frame - 272) << 16, 0x506);
    else if (index >= 292 && index < 309)
        angle = 0xc90f - stcc_q16_mul((frame - 292) << 16, 0x617);

    if ((index >= 133 && index <= 199) || (index >= 239 && index <= 322)) {
        StccWheelGrip grip = stcc_wheel_grip(pose);
        stcc_draw_pit_wheel(prop, &grip, prop_offset, angle);
    } else if (index <= 104 || (index >= 355 && index <= 450)) {
        uint32_t first[3];
        stcc_pose_position(&pose->joints[STCC_HAND_A], first);
        stcc_push_matrix();
        stcc_scene_translate(first);
        stcc_apply_pose(&attached, 0);
        stcc_scene_rotate(STCC_Z, 0xfffff868);
        stcc_scene_rotate(STCC_Y, 0xffffc477);
        stcc_scene_rotate(STCC_X, 0x288e);
        submit(stcc_models.frontend, 37);
        stcc_pop_matrix();
    }

    draw_body(style, pose, false);

    uint32_t next = advance(clip, frame, step, false);
    switch (stcc_abs32(next)) {
    case 90:
        return 322;
    case 385:
        return 425;
    default:
        return next;
    }
}
