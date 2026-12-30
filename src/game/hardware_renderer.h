#ifndef STCC_GAME_HARDWARE_RENDERER_H
#define STCC_GAME_HARDWARE_RENDERER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "../platform/frame_surface.h"
#include "geometry_view.h"
#include "scene_lighting.h"
#include "model_material.h"

typedef struct StccHardwareTexture {
    const uint8_t *pixels;
    size_t bytes;
    int32_t width, height, pitch; /* Same format as target; byte pitch, top down. */
    uint32_t handle; /* Persistent backend texture. Otherwise borrow the source sheet. */
    bool keyed;
    uint16_t color_key;
} StccHardwareTexture;

typedef struct StccRect {
    int x, y, width, height;
} StccRect;

typedef struct StccTexRect {
    float left, top, right, bottom;
} StccTexRect;

static inline bool stcc_rect_fits(StccRect rect, int width, int height) {
    return rect.x >= 0 && rect.y >= 0 && rect.width > 0 && rect.height > 0 &&
           rect.width <= width - rect.x && rect.height <= height - rect.y;
}

/* Allow fractional endpoints produced by scaling a clipped sprite. */
static inline bool stcc_region_fits(StccTexRect region, const StccHardwareTexture *image) {
    return image->width > 0 && image->height > 0 && region.left >= 0 && region.top >= 0 &&
           region.right > region.left && region.bottom > region.top &&
           region.right <= image->width + 0.01f && region.bottom <= image->height + 0.01f;
}

/* The final Q12 unit belongs to the last source texel. This matters at a
 * half-height sky seam or when clipping leaves a single row of a sheet. */
static inline StccTexRect stcc_texels(int x, int y, int width, int height) {
    const float inset = 1.0f / 4096.0f;
    StccTexRect rect = {(float)x, (float)y, x + width - inset, y + height - inset};
    return rect;
}

/* Projected screen coordinates are in pixels. Depth is camera Z in Q16.
 * Model UVs address whole texels even on the smallest subdivided face. */
typedef struct StccSceneVertex {
    float x, y;
    int32_t z;
    uint16_t u, v;
} StccSceneVertex;

typedef struct StccModelQuad {
    StccSceneVertex vertices[4];
    const StccModelMaterial *material;
    const StccFaceLight *light;
    bool depth_enabled;
} StccModelQuad;

bool stcc_hardware_renderer_ready(void);
uint32_t stcc_hardware_renderer_upload_rgb565(
    const uint8_t *pixels, size_t bytes, int32_t width, int32_t height, int keyed);
#ifndef STCC_DREAMCAST
uint32_t stcc_hardware_renderer_upload_rgba(const uint8_t *pixels,
                                            size_t bytes,
                                            int32_t width,
                                            int32_t height);
#else
uint32_t stcc_dc_upload_image(const StccHardwareTexture *source);
/* UI sprites are already twiddled ARGB1555. */
uint32_t stcc_dc_upload_sprite(const void *pixels, size_t bytes, unsigned width, unsigned height);
#endif
void stcc_hardware_renderer_release_texture(uint32_t handle);
int stcc_hardware_renderer_begin_scene(const StccFrameSurface *surface,
                                       const StccViewport *viewport,
                                       const StccSceneEnvironment *environment);
#ifdef STCC_DREAMCAST
void stcc_hardware_renderer_frame_begin(void);
int stcc_hardware_renderer_present_scene(void);
#else
uint32_t stcc_hardware_renderer_upload_model(const StccModelTexture *image);
int stcc_hardware_renderer_clear(const StccFrameSurface *frame, uint16_t color);
#endif
int stcc_hardware_renderer_frame_snapshot_capture(const StccFrameSurface *frame);
int stcc_hardware_renderer_frame_snapshot_transition(const StccFrameSurface *frame,
                                                     const uint16_t *masks);
void stcc_hardware_renderer_frame_snapshot_close(void);
int stcc_hardware_renderer_begin(const StccFrameSurface *surface);
int stcc_draw_region(const StccHardwareTexture *image, StccTexRect source, StccRect destination);
int stcc_fill_rect(StccRect rect, uint16_t color);
#ifdef STCC_DREAMCAST
int stcc_dc_fill_mask_rect(StccRect rect);
#endif

struct StccSpriteTexture;
int stcc_draw_sprite(const struct StccSpriteTexture *sprite, StccRect source, int x, int y);

/* Model quads are clipped to the logical viewport. The base and optional
 * reflection share the same positions and depth. */
int stcc_hardware_renderer_draw_model_quad(const StccModelQuad *face);
int stcc_hardware_renderer_draw_indicator(const StccSceneVertex vertices[4], uint16_t color);
/* Apply the fade mask to the active frame in RGB565 space. */
int stcc_hardware_renderer_mask(uint16_t bits);
/* Finish the current UI or 3D pass and restore platform drawing state. */
int stcc_hardware_renderer_end(void);
const char *stcc_hardware_renderer_error(void);
/* Retire GPU cache entries derived from an asset before releasing its CPU owner. */
void stcc_hardware_renderer_retire_pixels(const uint8_t *pixels, size_t bytes);
/* Call with the owning context current before deleting that SDL context. */
void stcc_hardware_renderer_close(void);

#endif
