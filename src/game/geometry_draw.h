#ifndef STCC_GAME_GEOMETRY_DRAW_H
#define STCC_GAME_GEOMETRY_DRAW_H
#include "hardware_renderer.h"
#include "model_geometry.h"

/* Returns false for culled faces. */
bool stcc_prepare_quad(const StccGeometryPacket *packet,
                       const StccViewport *viewport,
                       bool half_height,
                       bool reverse_winding,
                       StccSceneVertex vertices[4]);
void stcc_draw_view(const StccModelCollection *scene,
                    const StccFrameSurface *surface,
                    bool half_height);

#endif
