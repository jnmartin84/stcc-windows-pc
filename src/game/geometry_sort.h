#ifndef STCC_GAME_GEOMETRY_SORT_H
#define STCC_GAME_GEOMETRY_SORT_H
#include "model_projection.h"
#include <stddef.h>

/* Sort far to near using the original pivot and tie order. */
void stcc_sort_geometry(StccModelFrame *frame, int32_t threshold);

#endif
