#ifndef STCC_GAME_MOTION_RESOURCE_H
#define STCC_GAME_MOTION_RESOURCE_H

#include <stdbool.h>
#include <stdint.h>

typedef enum StccMotionSequence {
    STCC_MOTION_QUALIFYING,
    STCC_MOTION_PIT,
    STCC_MOTION_ENDING
} StccMotionSequence;

enum {
    STCC_HAND_A = 3,
    STCC_HAND_B = 6,
    STCC_FOOT_A = 10,
    STCC_FOOT_B = 13,
    STCC_JOINT_COUNT = 17
};

typedef struct StccMotionPose {
    int16_t translation[3], rotation[3];
} StccMotionPose;

typedef struct StccMotionFrame {
    StccMotionPose joints[STCC_JOINT_COUNT];
} StccMotionFrame;

typedef struct StccMotionClip {
    StccMotionFrame *frames;
    unsigned frame_count;
} StccMotionClip;

void stcc_load_motion(StccMotionSequence sequence);
void stcc_release_motion(void);
const StccMotionClip *stcc_motion_clip(unsigned index);
const StccMotionFrame *stcc_motion_frame(const StccMotionClip *clip, uint32_t frame);
void stcc_apply_pose(const StccMotionPose *pose, bool mirrored);
void stcc_pose_position(const StccMotionPose *pose, uint32_t position[3]);

#endif
