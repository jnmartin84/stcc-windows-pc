#include "fixed_point.h"
#include "menu_preview.h"
#include "vehicle_pose.h"
#include "model_geometry.h"
#include <string.h>

StccVehiclePose stcc_preview_car;

void stcc_reset_preview_car(void) {
    StccVehiclePose *p = &stcc_preview_car;
    /* Preserve wheel and surface data that the preview does not initialize. */
    memset(p->position, 0, sizeof p->position);
    memset(p->velocity, 0, sizeof p->velocity);
    memset(p->rotation, 0, sizeof p->rotation);
    p->display_turn = 0;
    p->wheel_angle = 0;
    p->kind = 0;
    p->display_kind = 0;
    p->entity = 0;
    p->rotation[1] = stcc_q16_mul(0xffd80000, 0x477);
    for (unsigned i = 0; i < 4; ++i) {
        p->compression[i] = 0x1999;
        p->height[i] = 0x12c0000;
    }
}

void stcc_menu_projection(uint32_t value) {
    stcc_geometry_begin_second_view();
    stcc_geometry_set_focal_length(stcc_q16_mul(0x2042108, value));
}
