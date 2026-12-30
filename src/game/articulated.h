#ifndef STCC_GAME_ARTICULATED_H
#define STCC_GAME_ARTICULATED_H

#include "model_resource.h"
#include "motion_resource.h"

typedef struct StccActorStyle StccActorStyle;

typedef struct StccWheelGrip {
    uint32_t center[3], direction[3];
} StccWheelGrip;

StccWheelGrip stcc_wheel_grip(const StccMotionFrame *pose);
void stcc_draw_pit_wheel(StccModelResource *model,
                         const StccWheelGrip *grip,
                         const uint32_t offset[3],
                         uint32_t angle);

const StccActorStyle *stcc_actor_style(unsigned variant);
uint32_t stcc_draw_actor(const StccMotionClip *clip,
                         const StccActorStyle *style,
                         uint32_t frame,
                         uint32_t step,
                         bool mirrored);
uint32_t
stcc_draw_podium_actor(const StccActorStyle *style, uint32_t frame, StccModelResource *model);
uint32_t stcc_draw_prop_actor(const StccActorStyle *style, uint32_t frame, uint32_t step);
uint32_t
stcc_draw_turning_actor(const StccActorStyle *style, uint32_t frame, uint32_t step, bool mirrored);
uint32_t stcc_draw_recovery_mechanic(const StccActorStyle *style,
                                     uint32_t frame,
                                     uint32_t step,
                                     StccModelResource *prop);

#endif
