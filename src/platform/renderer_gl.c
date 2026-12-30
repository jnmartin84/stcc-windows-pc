#include "renderer_gl.h"
#include "game/hardware_renderer.h"
#include "game/images.h"
#include "game/palette.h"
#include "game/scene_lighting.h"
#include <SDL.h>
#include <SDL_opengl.h>
#include <SDL_opengl_glext.h>
#include <math.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

#define CACHE_COUNT 32

typedef struct TextureEntry {
    GLuint name;
    int32_t width, height, pitch, pixel_bytes;
    uint16_t color_key;
    int color_key_enabled;
    const uint8_t *source_owner;
    size_t source_bytes;
    uint32_t palette_serial;
    uint64_t used;
} TextureEntry;

typedef struct RenderTarget {
    GLuint framebuffer, color, depth;
    int width, height;
} RenderTarget;

static struct {
    SDL_GLContext context;
    StccFrameSurface surface;
    RenderTarget screen[2], indexed, *output;
    GLuint background;
    TextureEntry cache[CACHE_COUNT];
    uint64_t usage;
    int active, saved, pixel_bytes;
    GLint old_framebuffer, old_active_texture, old_matrix_mode;
    GLint old_pack_buffer, old_unpack_buffer;
    PFNGLGENFRAMEBUFFERSEXTPROC gen_framebuffers;
    PFNGLDELETEFRAMEBUFFERSEXTPROC delete_framebuffers;
    PFNGLBINDFRAMEBUFFEREXTPROC bind_framebuffer;
    PFNGLFRAMEBUFFERTEXTURE2DEXTPROC framebuffer_texture;
    PFNGLCHECKFRAMEBUFFERSTATUSEXTPROC check_framebuffer;
    PFNGLACTIVETEXTUREPROC active_texture;
    PFNGLBINDBUFFERPROC bind_buffer;
    PFNGLFOGCOORDFPROC fog_coord;
    char failure[256];
} renderer;

/* 3D and UI draws share the color attachment of the selected back buffer.
 * Only the indexed modes need a transfer to apply a changeable palette. */
static struct {
    bool active, shade, fog;
    bool style_valid, lit, keyed, blended, depth;
    const StccSceneEnvironment *environment;
} scene;

static int fail(const char *message) {
    snprintf(renderer.failure, sizeof renderer.failure, "%s", message);
    return 0;
}

static int gl_ok(const char *operation) {
    GLenum error = glGetError();
    if (error == GL_NO_ERROR)
        return 1;
    snprintf(renderer.failure,
             sizeof renderer.failure,
             "%s: OpenGL error%04x",
             operation,
             (unsigned)error);
    return 0;
}

static int pixel_layout(
    const uint8_t *pixels, size_t bytes, int32_t w, int32_t h, int32_t pitch, int pixel_bytes) {
    uint64_t row, extent, count;
    if (!pixels || w <= 0 || h <= 0 || pitch <= 0)
        return 0;
    row = (uint64_t)(uint32_t)w * (unsigned)pixel_bytes;
    extent = (uint64_t)(uint32_t)(h - 1) * (uint32_t)pitch + row;
    count = (uint64_t)(uint32_t)w * (uint32_t)h;
    return row <= (uint32_t)pitch && extent <= bytes && count <= SIZE_MAX / 4;
}

static void unpack565(const uint8_t *pixels, int32_t w, int32_t h, int32_t pitch, uint8_t *rgba) {
    int32_t x, y;
    for (y = 0; y < h; y++)
        for (x = 0; x < w; x++) {
            const uint8_t *source = pixels + (size_t)y * (size_t)pitch + (size_t)x * 2;
            const uint16_t word = (uint16_t)(source[0] | ((uint16_t)source[1] << 8));
            uint8_t *dest = rgba + ((size_t)y * (size_t)w + (size_t)x) * 4;
            const unsigned r = (word >> 11) & 31u, g = (word >> 5) & 63u, b = word & 31u;
            dest[0] = (uint8_t)((r << 3) | (r >> 2));
            dest[1] = (uint8_t)((g << 2) | (g >> 4));
            dest[2] = (uint8_t)((b << 3) | (b >> 2));
            dest[3] = word ? 255 : 0;
        }
}

static void
unpack_indices(const uint8_t *pixels, int32_t w, int32_t h, int32_t pitch, uint8_t *rgba) {
    int32_t x, y;
    for (y = 0; y < h; ++y)
        for (x = 0; x < w; ++x) {
            uint8_t index = pixels[(size_t)y * (size_t)pitch + (size_t)x];
            uint8_t *dest = rgba + ((size_t)y * (size_t)w + (size_t)x) * 4u;
            dest[0] = index;
            dest[1] = dest[2] = 0;
            dest[3] = index ? 255 : 0;
        }
}

static int upload_texture_pixels(const uint8_t *pixels,
                                 int32_t width,
                                 int32_t height,
                                 int32_t pitch,
                                 int pixel_bytes,
                                 int color_key_enabled,
                                 uint16_t color_key) {
    uint8_t *rgba = NULL;
    GLenum format, type;

    if (!color_key_enabled) {
        format = pixel_bytes == 1 ? GL_LUMINANCE : GL_RGB;
        type = pixel_bytes == 1 ? GL_UNSIGNED_BYTE : GL_UNSIGNED_SHORT_5_6_5;
        glPixelStorei(GL_UNPACK_ROW_LENGTH, pitch / pixel_bytes);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, format, type, pixels);
        glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    } else {
        size_t pixel, total = (size_t)width * (size_t)height;
        size_t bytes = total * 4u;

        rgba = (uint8_t *)malloc(bytes);
        if (!rgba)
            return fail("hardware keyed texture staging allocation failed");
        if (pixel_bytes == 1)
            unpack_indices(pixels, width, height, pitch, rgba);
        else
            unpack565(pixels, width, height, pitch, rgba);
        for (pixel = 0; pixel < total; ++pixel) {
            const size_t x = pixel % (size_t)width;
            const size_t y = pixel / (size_t)width;
            const uint8_t *source = pixels + y * (size_t)pitch + x * (size_t)pixel_bytes;
            const uint16_t word =
                pixel_bytes == 1 ? source[0] : (uint16_t)(source[0] | ((uint16_t)source[1] << 8));
            rgba[pixel * 4u + 3u] = word == color_key ? 0 : 255;
        }
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
        free(rgba);
    }
    return gl_ok("hardware texture upload");
}

static int functions(void) {
    void *address;
    /* SDL exposes function addresses through void*. Copy their representation
     * rather than using a nonportable C object/function-pointer cast. */
#define LOAD(member, name, alternate)                                                              \
    do {                                                                                           \
        typedef char pointer_size_##member[sizeof renderer.member == sizeof address ? 1 : -1];     \
        (void)sizeof(pointer_size_##member);                                                       \
        address = SDL_GL_GetProcAddress(name);                                                     \
        if (!address && alternate)                                                                 \
            address = SDL_GL_GetProcAddress(alternate);                                            \
        if (!address)                                                                              \
            return fail("required OpenGL function unavailable: " name);                            \
        memcpy(&renderer.member, &address, sizeof address);                                        \
    } while (0)
    LOAD(gen_framebuffers, "glGenFramebuffersEXT", "glGenFramebuffers");
    LOAD(delete_framebuffers, "glDeleteFramebuffersEXT", "glDeleteFramebuffers");
    LOAD(bind_framebuffer, "glBindFramebufferEXT", "glBindFramebuffer");
    LOAD(framebuffer_texture, "glFramebufferTexture2DEXT", "glFramebufferTexture2D");
    LOAD(check_framebuffer, "glCheckFramebufferStatusEXT", "glCheckFramebufferStatus");
    LOAD(active_texture, "glActiveTexture", NULL);
    LOAD(bind_buffer, "glBindBuffer", NULL);
    LOAD(fog_coord, "glFogCoordf", "glFogCoordfEXT");
#undef LOAD
    return 1;
}

static void restore(void) {
    if (!renderer.saved)
        return;
    renderer.active_texture(GL_TEXTURE0);
    glMatrixMode(GL_TEXTURE);
    glPopMatrix();
    glMatrixMode(GL_MODELVIEW);
    glPopMatrix();
    glMatrixMode(GL_PROJECTION);
    glPopMatrix();
    renderer.bind_framebuffer(GL_FRAMEBUFFER_EXT, (GLuint)renderer.old_framebuffer);
    renderer.bind_buffer(GL_PIXEL_PACK_BUFFER, (GLuint)renderer.old_pack_buffer);
    renderer.bind_buffer(GL_PIXEL_UNPACK_BUFFER, (GLuint)renderer.old_unpack_buffer);
    glPopClientAttrib();
    glPopAttrib();
    renderer.active_texture((GLenum)renderer.old_active_texture);
    glMatrixMode((GLenum)renderer.old_matrix_mode);
    renderer.saved = 0;
    renderer.active = 0;
}

static void texture_parameters(GLint filter) {
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
}

bool stcc_hardware_renderer_ready(void) {
    return SDL_GL_GetCurrentContext() != NULL;
}

static GLuint upload_image(const uint8_t *pixels,
                           size_t bytes,
                           int width,
                           int height,
                           int pixel_bytes,
                           int keyed,
                           GLint filter) {
    if (!stcc_hardware_renderer_ready() || width <= 0 || width > INT32_MAX / pixel_bytes ||
        !pixel_layout(pixels, bytes, width, height, width * pixel_bytes, pixel_bytes)) {
        fail("Invalid texture storage or missing GL context");
        return 0;
    }

    GLint maximum;
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &maximum);
    if (width > maximum || height > maximum) {
        fail("Image exceeds GL texture size");
        return 0;
    }

    GLuint name = 0;
    glGenTextures(1, &name);
    if (!name) {
        fail("OpenGL texture allocation failed");
        return 0;
    }

    GLint binding, alignment, row_length;
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &binding);
    glGetIntegerv(GL_UNPACK_ALIGNMENT, &alignment);
    glGetIntegerv(GL_UNPACK_ROW_LENGTH, &row_length);
    glBindTexture(GL_TEXTURE_2D, name);
    texture_parameters(filter);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);

    int ok;
    if (pixel_bytes == 4) {
        glTexImage2D(
            GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
        ok = gl_ok("RGBA texture upload");
    } else {
        ok = upload_texture_pixels(
            pixels, width, height, width * pixel_bytes, pixel_bytes, keyed, 0);
    }

    glPixelStorei(GL_UNPACK_ROW_LENGTH, row_length);
    glPixelStorei(GL_UNPACK_ALIGNMENT, alignment);
    glBindTexture(GL_TEXTURE_2D, (GLuint)binding);
    if (!ok) {
        glDeleteTextures(1, &name);
        return 0;
    }
    return name;
}

uint32_t stcc_hardware_renderer_upload_model(const StccModelTexture *image) {
    int stride = image->indexed ? 1 : 2;
    size_t size = (size_t)image->width * image->height * stride;
    return upload_image(image->pixels,
                        size,
                        image->width,
                        image->height,
                        stride,
                        image->keyed,
                        image->indexed ? GL_NEAREST : GL_LINEAR);
}

uint32_t stcc_hardware_renderer_upload_rgb565(
    const uint8_t *pixels, size_t bytes, int32_t width, int32_t height, int keyed) {
    return upload_image(pixels, bytes, width, height, 2, keyed, GL_NEAREST);
}

uint32_t stcc_hardware_renderer_upload_rgba(const uint8_t *pixels,
                                            size_t bytes,
                                            int32_t width,
                                            int32_t height) {
    return upload_image(pixels, bytes, width, height, 4, 0, GL_NEAREST);
}

void stcc_hardware_renderer_release_texture(uint32_t handle) {
    GLuint name = (GLuint)handle;

    if (name && SDL_GL_GetCurrentContext())
        glDeleteTextures(1, &name);
}

static int bind_target(RenderTarget *target, int width, int height, int depth) {
    const int resize = width != target->width || height != target->height;
    if (!target->framebuffer)
        renderer.gen_framebuffers(1, &target->framebuffer);
    renderer.bind_framebuffer(GL_FRAMEBUFFER_EXT, target->framebuffer);
    if (resize) {
        if (!target->color)
            glGenTextures(1, &target->color);
        glBindTexture(GL_TEXTURE_2D, target->color);
        texture_parameters(GL_NEAREST);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
        renderer.framebuffer_texture(
            GL_FRAMEBUFFER_EXT, GL_COLOR_ATTACHMENT0_EXT, GL_TEXTURE_2D, target->color, 0);
    }
    if ((resize && target->depth) || (depth && !target->depth)) {
        if (!target->depth)
            glGenTextures(1, &target->depth);
        glBindTexture(GL_TEXTURE_2D, target->depth);
        texture_parameters(GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE, GL_NONE);
        glTexImage2D(GL_TEXTURE_2D,
                     0,
                     GL_DEPTH_COMPONENT24,
                     width,
                     height,
                     0,
                     GL_DEPTH_COMPONENT,
                     GL_UNSIGNED_INT,
                     NULL);
        renderer.framebuffer_texture(
            GL_FRAMEBUFFER_EXT, GL_DEPTH_ATTACHMENT_EXT, GL_TEXTURE_2D, target->depth, 0);
    }
    if (renderer.check_framebuffer(GL_FRAMEBUFFER_EXT) != GL_FRAMEBUFFER_COMPLETE_EXT)
        return fail("Incomplete OpenGL render target");

    glDrawBuffer(GL_COLOR_ATTACHMENT0_EXT);
    glReadBuffer(GL_COLOR_ATTACHMENT0_EXT);
    glViewport(0, 0, width, height);
    if (resize) {
        glClearColor(0, 0, 0, 1);
        glClear(GL_COLOR_BUFFER_BIT);
    }
    if (depth) {
        glClearDepth(1.0);
        glDepthMask(GL_TRUE);
        glClear(GL_DEPTH_BUFFER_BIT);
    }
    target->width = width;
    target->height = height;
    renderer.output = target;
    return gl_ok("OpenGL render target");
}

/* Allow the 3D scene to fill a high-DPI display. All passes still use
 * the same logical coordinates, independent of the backing resolution. */
static int select_target(const StccFrameSurface *surface, int maximum, int depth) {
    if (surface->pixels)
        return bind_target(&renderer.indexed, surface->width, surface->height, depth);

    int width = 0, height = 0;
    SDL_Window *window = SDL_GL_GetCurrentWindow();
    if (window)
        SDL_GL_GetDrawableSize(window, &width, &height);
    if (width < 1280)
        width = 1280;
    if (height < 960)
        height = 960;
    if (width * 3 > height * 4)
        width = height * 4 / 3;
    else
        height = width * 3 / 4;
    if (width > maximum || height > maximum)
        return fail("Scene exceeds OpenGL texture limit");
    return bind_target(&renderer.screen[surface->buffer], width, height, depth);
}

static void draw_layer(GLuint texture, int width, int height, float repeat, int flip) {
    glEnable(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);
    glBegin(GL_QUADS);
    glTexCoord2f(0, flip);
    glVertex2i(0, 0);
    glTexCoord2f(repeat, flip);
    glVertex2i(width, 0);
    glTexCoord2f(repeat, 1 - flip);
    glVertex2i(width, height);
    glTexCoord2f(0, 1 - flip);
    glVertex2i(0, height);
    glEnd();
}

static int begin_pass(const StccFrameSurface *surface, int depth) {
    SDL_GLContext context = SDL_GL_GetCurrentContext();
    GLint maximum, units;
    int i;
    if (renderer.active)
        return fail("OpenGL pass already active");
    if (!context)
        return fail("No current OpenGL context");
    if (!surface || surface->width <= 0 || surface->height <= 0 || surface->buffer >= 2)
        return fail("Invalid render target");

    const int pixel_bytes = surface->bits / 8;
    if (surface->bits == 8) {
        if (!pixel_layout(surface->pixels,
                          surface->bytes,
                          surface->width,
                          surface->height,
                          surface->pitch,
                          1))
            return fail("Invalid indexed render target");
    } else if (surface->bits != 16 || surface->pixels)
        return fail("Invalid RGB565 render target");

    if (renderer.context && renderer.context != context)
        return fail("hardware raster context changed before close");
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &maximum);
    if (surface->width > maximum || surface->height > maximum)
        return fail("hardware surface exceeds actual GL texture size");
    if (!renderer.context) {
        if (!functions())
            return 0;
        renderer.context = context;
    }
    glGetIntegerv(GL_FRAMEBUFFER_BINDING_EXT, &renderer.old_framebuffer);
    glGetIntegerv(GL_ACTIVE_TEXTURE, &renderer.old_active_texture);
    glGetIntegerv(GL_MATRIX_MODE, &renderer.old_matrix_mode);
    glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING, &renderer.old_pack_buffer);
    glGetIntegerv(GL_PIXEL_UNPACK_BUFFER_BINDING, &renderer.old_unpack_buffer);
    glPushAttrib(GL_ALL_ATTRIB_BITS);
    glPushClientAttrib(GL_CLIENT_ALL_ATTRIB_BITS);
    renderer.active_texture(GL_TEXTURE0);
    glMatrixMode(GL_PROJECTION);
    glPushMatrix();
    glLoadIdentity();
    /* Index buffers are transferred top-down. Draw them with logical row
     * zero at GL row zero so readback requires no per-row reversal. */
    if (surface->pixels)
        glOrtho(0, surface->width, 0, surface->height, -1, 1);
    else
        glOrtho(0, surface->width, surface->height, 0, -1, 1);
    glMatrixMode(GL_MODELVIEW);
    glPushMatrix();
    glLoadIdentity();
    glMatrixMode(GL_TEXTURE);
    glPushMatrix();
    glLoadIdentity();
    glMatrixMode(GL_MODELVIEW);
    renderer.saved = 1;
    renderer.bind_buffer(GL_PIXEL_PACK_BUFFER, 0);
    renderer.bind_buffer(GL_PIXEL_UNPACK_BUFFER, 0);
    glGetIntegerv(GL_MAX_TEXTURE_UNITS, &units);
    for (i = 0; i < units; i++) {
        renderer.active_texture(GL_TEXTURE0 + (GLenum)i);
        glDisable(GL_TEXTURE_1D);
        glDisable(GL_TEXTURE_2D);
        glDisable(GL_TEXTURE_3D);
        glDisable(GL_TEXTURE_CUBE_MAP);
    }
    renderer.active_texture(GL_TEXTURE0);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
    glDisable(GL_ALPHA_TEST);
    glDisable(GL_STENCIL_TEST);
    glDisable(GL_CULL_FACE);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_LIGHTING);
    glDisable(GL_FOG);
    glDisable(GL_DITHER);
    glDisable(GL_COLOR_LOGIC_OP);
    glDisable(GL_POLYGON_STIPPLE);
    glDisable(GL_POLYGON_SMOOTH);
    glDisable(GL_MULTISAMPLE);
    glDisable(GL_SAMPLE_ALPHA_TO_COVERAGE);
    glDisable(GL_SAMPLE_ALPHA_TO_ONE);
    glDisable(GL_SAMPLE_COVERAGE);
    glDisable(GL_TEXTURE_GEN_S);
    glDisable(GL_TEXTURE_GEN_T);
    glDisable(GL_TEXTURE_GEN_R);
    glDisable(GL_TEXTURE_GEN_Q);
    for (i = 0; i < 6; i++)
        glDisable(GL_CLIP_PLANE0 + (GLenum)i);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    glPixelStorei(GL_UNPACK_SKIP_ROWS, 0);
    glPixelStorei(GL_UNPACK_SKIP_PIXELS, 0);
    glPixelStorei(GL_UNPACK_SWAP_BYTES, GL_FALSE);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glPixelStorei(GL_PACK_ROW_LENGTH, 0);
    glPixelStorei(GL_PACK_SKIP_ROWS, 0);
    glPixelStorei(GL_PACK_SKIP_PIXELS, 0);
    glPixelStorei(GL_PACK_SWAP_BYTES, GL_FALSE);
    glPixelTransferi(GL_MAP_COLOR, GL_FALSE);
    glPixelTransferf(GL_RED_SCALE, 1);
    glPixelTransferf(GL_GREEN_SCALE, 1);
    glPixelTransferf(GL_BLUE_SCALE, 1);
    glPixelTransferf(GL_ALPHA_SCALE, 1);
    glPixelTransferf(GL_RED_BIAS, 0);
    glPixelTransferf(GL_GREEN_BIAS, 0);
    glPixelTransferf(GL_BLUE_BIAS, 0);
    glPixelTransferf(GL_ALPHA_BIAS, 0);
    if (!select_target(surface, maximum, depth)) {
        restore();
        return 0;
    }
    if (surface->pixels) {
        if (!renderer.background)
            glGenTextures(1, &renderer.background);
        glBindTexture(GL_TEXTURE_2D, renderer.background);
        texture_parameters(GL_NEAREST);
        if (!upload_texture_pixels(
                surface->pixels, surface->width, surface->height, surface->pitch, 1, 0, 0)) {
            restore();
            return 0;
        }
        draw_layer(renderer.background, surface->width, surface->height, 1, 0);
    }

    scene.active = depth;
    renderer.surface = *surface;
    renderer.pixel_bytes = pixel_bytes;
    renderer.active = 1;
    renderer.failure[0] = 0;
    return 1;
}

int stcc_hardware_renderer_begin(const StccFrameSurface *surface) {
    return begin_pass(surface, 0);
}

int stcc_hardware_renderer_clear(const StccFrameSurface *frame, uint16_t color) {
    if (!stcc_hardware_renderer_begin(frame))
        return 0;

    glClearColor(
        ((color >> 11) & 31) / 31.0f, ((color >> 5) & 63) / 63.0f, (color & 31) / 31.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    return stcc_hardware_renderer_end();
}

static bool valid_destination(StccRect rect) {
    return renderer.active && stcc_rect_fits(rect, renderer.surface.width, renderer.surface.height);
}

static void checker_mask(uint8_t mask[128], const StccFrameSurface *surface) {
    const uint32_t base_word_phase = (uint32_t)((uintptr_t)surface->pixels >> 1) & 1u;
    const uint32_t pitch_word_phase = ((uint32_t)surface->pitch >> 1) & 1u;
    uint32_t row;
    /* Match the starting word's parity to the row measured from the top.
     * With an odd pitch in words, the rows already alternate, so this
     * produces vertical stripes. With an even pitch we get a checkerboard.
     * GL_UNPACK_LSB_FIRST is false, so the left pixel uses the high bit. */
    for (row = 0; row < 32; row++) {
        const uint32_t cpu_y_phase = ((uint32_t)(surface->height - 1) ^ row) & 1u;
        const uint32_t phase = base_word_phase ^ (cpu_y_phase * (pitch_word_phase ^ 1u));
        memset(mask + row * 4u, phase ? 0x55 : 0xaa, 4);
    }
}

static void checker_mode(uint32_t enabled) {
    if (enabled) {
        uint8_t mask[128];
        checker_mask(mask, &renderer.surface);
        glPixelStorei(GL_UNPACK_LSB_FIRST, GL_FALSE);
        glPolygonStipple(mask);
        glEnable(GL_POLYGON_STIPPLE);
    } else
        glDisable(GL_POLYGON_STIPPLE);
}

static GLuint cached_image(const StccHardwareTexture *texture) {
    if (texture->handle)
        return texture->handle;

    const bool color_key_enabled = texture->keyed;
    const uint16_t color_key = texture->color_key;
    TextureEntry *entry = NULL;
    unsigned i;
    const size_t row = (size_t)texture->width * (size_t)renderer.pixel_bytes;
    const size_t extent = (size_t)(texture->height - 1) * (size_t)texture->pitch + row;
    const uint32_t palette_serial = renderer.pixel_bytes == 1 ? stcc_palette.serial : 0;

    for (i = 0; i < CACHE_COUNT; i++) {
        TextureEntry *candidate = &renderer.cache[i];
        if (candidate->name && candidate->source_owner == texture->pixels &&
            candidate->source_bytes == extent && candidate->width == texture->width &&
            candidate->height == texture->height && candidate->pitch == texture->pitch &&
            candidate->pixel_bytes == renderer.pixel_bytes &&
            candidate->color_key_enabled == color_key_enabled &&
            candidate->color_key == color_key && candidate->palette_serial == palette_serial) {
            candidate->used = ++renderer.usage;
            return candidate->name;
        }
        if (!entry || candidate->used < entry->used)
            entry = candidate;
    }

    if (!entry->name)
        glGenTextures(1, &entry->name);
    glBindTexture(GL_TEXTURE_2D, entry->name);
    texture_parameters(GL_NEAREST);
    if (!upload_texture_pixels(texture->pixels,
                               texture->width,
                               texture->height,
                               texture->pitch,
                               renderer.pixel_bytes,
                               color_key_enabled,
                               color_key)) {
        glDeleteTextures(1, &entry->name);
        memset(entry, 0, sizeof *entry);
        return 0;
    }
    entry->width = texture->width;
    entry->height = texture->height;
    entry->pitch = texture->pitch;
    entry->pixel_bytes = renderer.pixel_bytes;
    entry->color_key_enabled = color_key_enabled;
    entry->color_key = color_key;
    entry->source_owner = texture->pixels;
    entry->source_bytes = extent;
    entry->palette_serial = palette_serial;
    entry->used = ++renderer.usage;
    return entry->name;
}

static int scene_scissor(const StccViewport *viewport) {
    int32_t left = viewport->left, top = viewport->top;
    int32_t right = viewport->right, bottom = viewport->bottom;
    int64_t x0, x1, y0, y1;
    if (left < 0)
        left = 0;
    if (top < 0)
        top = 0;
    if (right >= renderer.surface.width)
        right = renderer.surface.width - 1;
    if (bottom >= renderer.surface.height)
        bottom = renderer.surface.height - 1;
    if (right < left || bottom < top)
        return fail("direct scene viewport is empty");
    x0 = (int64_t)left * renderer.output->width / renderer.surface.width;
    x1 = ((int64_t)(right + 1) * renderer.output->width + renderer.surface.width - 1) /
         renderer.surface.width;
    y0 = renderer.output->height -
         ((int64_t)(bottom + 1) * renderer.output->height + renderer.surface.height - 1) /
             renderer.surface.height;
    y1 = renderer.output->height - (int64_t)top * renderer.output->height / renderer.surface.height;
    glEnable(GL_SCISSOR_TEST);
    glScissor((GLint)x0,
              renderer.surface.pixels ? top : (GLint)y0,
              (GLsizei)(x1 - x0),
              (GLsizei)(y1 - y0));
    return 1;
}

/* The logical viewport, lighting equation and fog range are constant for
 * the pass. Palette indices must stay discrete, including on blended faces. */
int stcc_hardware_renderer_begin_scene(const StccFrameSurface *surface,
                                       const StccViewport *viewport,
                                       const StccSceneEnvironment *environment) {
    if (!begin_pass(surface, 1))
        return 0;
    if (!scene_scissor(viewport)) {
        scene.active = false;
        restore();
        return 0;
    }

    scene.environment = environment;
    scene.shade = renderer.pixel_bytes == 2;
    scene.fog = scene.shade && scene.environment->enabled && renderer.fog_coord;
    scene.style_valid = false;

    glDepthFunc(GL_LEQUAL);
    glHint(GL_PERSPECTIVE_CORRECTION_HINT, GL_NICEST);
    if (scene.shade) {
        glTexEnvi(GL_TEXTURE_ENV, GL_COMBINE_RGB, GL_MODULATE);
        glTexEnvi(GL_TEXTURE_ENV, GL_SOURCE0_RGB, GL_TEXTURE);
        glTexEnvi(GL_TEXTURE_ENV, GL_OPERAND0_RGB, GL_SRC_COLOR);
        glTexEnvi(GL_TEXTURE_ENV, GL_SOURCE1_RGB, GL_PRIMARY_COLOR);
        glTexEnvi(GL_TEXTURE_ENV, GL_OPERAND1_RGB, GL_SRC_COLOR);
        glTexEnvi(GL_TEXTURE_ENV, GL_COMBINE_ALPHA, GL_REPLACE);
        glTexEnvi(GL_TEXTURE_ENV, GL_SOURCE0_ALPHA, GL_TEXTURE);
        glTexEnvi(GL_TEXTURE_ENV, GL_OPERAND0_ALPHA, GL_SRC_ALPHA);
    }
    if (scene.fog) {
        glFogi(GL_FOG_COORDINATE_SOURCE, GL_FOG_COORDINATE);
        glFogi(GL_FOG_MODE, GL_LINEAR);
        glFogfv(GL_FOG_COLOR, scene.environment->fog_color);
        glFogf(GL_FOG_START, scene.environment->fog_start);
        glFogf(GL_FOG_END, scene.environment->fog_end);
        glHint(GL_FOG_HINT, GL_NICEST);
    }
    return 1;
}

static void model_style(bool lit, bool keyed, bool blended, bool depth) {
    if (scene.style_valid && scene.lit == lit && scene.keyed == keyed && scene.blended == blended &&
        scene.depth == depth)
        return;

    scene.style_valid = true;
    scene.lit = lit;
    scene.keyed = keyed;
    scene.blended = blended;
    scene.depth = depth;

    bool alpha = scene.shade && blended;
    checker_mode(!scene.shade && blended);
    glEnable(GL_TEXTURE_2D);
    if (keyed) {
        glEnable(GL_ALPHA_TEST);
        glAlphaFunc(GL_GREATER, alpha ? 0.0f : 0.5f);
    } else
        glDisable(GL_ALPHA_TEST);

    if (alpha) {
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    } else
        glDisable(GL_BLEND);
    glTexEnvi(GL_TEXTURE_ENV,
              GL_TEXTURE_ENV_MODE,
              alpha ? GL_MODULATE
              : lit ? GL_COMBINE
                    : GL_REPLACE);
    glTexEnvf(GL_TEXTURE_ENV, GL_RGB_SCALE, lit ? 2.0f : 1.0f);
    if (!lit)
        glColor4f(1, 1, 1, alpha ? 0.5f : 1.0f);

    /* Keyed and translucent surfaces test against opaque geometry while
     * retaining painter order amongst themselves. */
    if (depth)
        glEnable(GL_DEPTH_TEST);
    else
        glDisable(GL_DEPTH_TEST);
    glDepthMask(depth && !keyed && !blended ? GL_TRUE : GL_FALSE);
    if (scene.fog)
        glEnable(GL_FOG);
    else
        glDisable(GL_FOG);
}

int stcc_hardware_renderer_draw_model_quad(const StccModelQuad *face) {
    const StccModelMaterial *material = face->material;
    const StccModelTexture *image = material->image;
    if (!scene.active || !image->handle)
        return fail("OpenGL scene needs a resident model texture");

    /* The projected face carries a single light value. All corners have
     * positive camera depth after the near-plane clip. */
    bool lit = scene.shade && face->light;
    model_style(lit, image->keyed, stcc_face_blends(material), face->depth_enabled);
    glBindTexture(GL_TEXTURE_2D, image->handle);
    if (lit)
        glColor3ubv(face->light->rgb);

    glBegin(GL_TRIANGLE_FAN);
    for (unsigned i = 0; i < 4; ++i) {
        const StccSceneVertex *v = &face->vertices[i];
        double q = 65536.0 / v->z;
        double u = (double)v->u / image->width;
        double t = (double)v->v / image->height;
        if (scene.fog)
            renderer.fog_coord(v->z / 65536.0f);
        glTexCoord4f((GLfloat)(u * q), (GLfloat)(t * q), 0.0f, (GLfloat)q);
        /* Orthographic Z yields a window depth of 1 - near/z. */
        glVertex3f(v->x, v->y, (GLfloat)(2.0 * STCC_NEAR_PLANE / v->z - 1.0));
    }
    glEnd();
    return 1;
}

static void solid_color(uint16_t color) {
    if (renderer.pixel_bytes == 1)
        glColor4ub((GLubyte)color, 0, 0, 255);
    else
        glColor4f((GLfloat)((color >> 11) & 31u) / 31.0f,
                  (GLfloat)((color >> 5) & 63u) / 63.0f,
                  (GLfloat)(color & 31u) / 31.0f,
                  1);
}

int stcc_hardware_renderer_draw_indicator(const StccSceneVertex vertices[4], uint16_t color) {
    if (!scene.active)
        return fail("Vehicle indicator requires an active scene");
    scene.style_valid = false;
    bool fog = scene.fog;
    for (unsigned i = 0; i < 4; ++i)
        fog = fog && vertices[i].z > 0;

    checker_mode(0);
    glDisable(GL_BLEND);
    glDisable(GL_TEXTURE_2D);
    glDisable(GL_ALPHA_TEST);
    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    if (fog)
        glEnable(GL_FOG);
    else
        glDisable(GL_FOG);

    solid_color(color);
    glBegin(GL_TRIANGLE_FAN);
    for (unsigned i = 0; i < 4; ++i) {
        const StccSceneVertex *v = &vertices[i];
        if (fog)
            renderer.fog_coord(v->z / 65536.0f);
        glVertex3f(v->x, v->y, v->z > 0 ? (GLfloat)(2.0 * STCC_NEAR_PLANE / v->z - 1.0) : 0.0f);
    }
    glEnd();
    return 1;
}

static int draw_image_rect(GLuint name, bool keyed, StccTexRect uv, StccRect dst) {
    checker_mode(0);
    glEnable(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, name);
    if (keyed) {
        glEnable(GL_ALPHA_TEST);
        glAlphaFunc(GL_GREATER, 0.5f);
    } else {
        glDisable(GL_ALPHA_TEST);
    }

    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);
    glColor4f(1, 1, 1, 1);
    glBegin(GL_QUADS);
    glTexCoord2f(uv.left, uv.top);
    glVertex2i(dst.x, dst.y);
    glTexCoord2f(uv.right, uv.top);
    glVertex2i(dst.x + dst.width, dst.y);
    glTexCoord2f(uv.right, uv.bottom);
    glVertex2i(dst.x + dst.width, dst.y + dst.height);
    glTexCoord2f(uv.left, uv.bottom);
    glVertex2i(dst.x, dst.y + dst.height);
    glEnd();
    return gl_ok("OpenGL image rectangle");
}

int stcc_draw_region(const StccHardwareTexture *image, StccTexRect source, StccRect dst) {
    if (!valid_destination(dst) || !stcc_region_fits(source, image))
        return fail("Image rectangle exceeds the source or destination");

    if (!image->handle && !pixel_layout(image->pixels,
                                        image->bytes,
                                        image->width,
                                        image->height,
                                        image->pitch,
                                        renderer.pixel_bytes))
        return fail("Unsupported image layout");

    GLuint name = cached_image(image);
    if (!name)
        return 0;

    StccTexRect uv = {source.left / image->width,
                      source.top / image->height,
                      source.right / image->width,
                      source.bottom / image->height};
    return draw_image_rect(name, image->keyed, uv, dst);
}

int stcc_draw_sprite(const StccSpriteTexture *sprite, StccRect source, int x, int y) {
    StccRect dst = {x, y, source.width, source.height};
    if (!valid_destination(dst) || renderer.pixel_bytes != 2 || !sprite->handle ||
        !stcc_rect_fits(source, sprite->width, sprite->height))
        return fail("Sprite rectangle exceeds its surface");

    StccTexRect uv = {(float)source.x / sprite->width,
                      (float)source.y / sprite->height,
                      (float)(source.x + source.width) / sprite->width,
                      (float)(source.y + source.height) / sprite->height};
    return draw_image_rect(sprite->handle, true, uv, dst);
}

int stcc_fill_rect(StccRect rect, uint16_t color) {
    if (!valid_destination(rect))
        return fail("Fill rectangle exceeds the active surface");

    checker_mode(0);
    glDisable(GL_TEXTURE_2D);
    glDisable(GL_ALPHA_TEST);
    solid_color(color);
    glBegin(GL_QUADS);
    glVertex2i(rect.x, rect.y);
    glVertex2i(rect.x + rect.width, rect.y);
    glVertex2i(rect.x + rect.width, rect.y + rect.height);
    glVertex2i(rect.x, rect.y + rect.height);
    glEnd();
    return gl_ok("OpenGL fill rectangle");
}

int stcc_hardware_renderer_mask(uint16_t bits) {
    unsigned red = (bits >> 11) & 31u, green = (bits >> 5) & 63u, blue = bits & 31u;
    if (!renderer.active || SDL_GL_GetCurrentContext() != renderer.context ||
        renderer.pixel_bytes != 2)
        return fail("Packed color mask requires an active 16-bit target");
    checker_mode(0);
    glDisable(GL_TEXTURE_2D);
    glDisable(GL_ALPHA_TEST);
    glEnable(GL_COLOR_LOGIC_OP);
    glLogicOp(GL_AND);
    /* Expansion repeats source bits; AND commutes with that expansion and
     * the RGB565 readback, including masks used by a packed RGB555 surface. */
    glColor4ub((GLubyte)((red << 3) | (red >> 2)),
               (GLubyte)((green << 2) | (green >> 4)),
               (GLubyte)((blue << 3) | (blue >> 2)),
               255);
    glBegin(GL_QUADS);
    glVertex2i(0, 0);
    glVertex2i(renderer.surface.width, 0);
    glVertex2i(renderer.surface.width, renderer.surface.height);
    glVertex2i(0, renderer.surface.height);
    glEnd();
    glDisable(GL_COLOR_LOGIC_OP);
    return gl_ok("fixed-function packed color mask");
}

int stcc_hardware_renderer_end(void) {
    if (!renderer.active)
        return fail("No active OpenGL pass");
    if (SDL_GL_GetCurrentContext() != renderer.context)
        return fail("OpenGL context changed during frame");

    const StccFrameSurface *frame = &renderer.surface;
    if (frame->pixels) {
        glPixelStorei(GL_PACK_ROW_LENGTH, frame->pitch);
        glReadPixels(0, 0, frame->width, frame->height, GL_RED, GL_UNSIGNED_BYTE, frame->pixels);
        glPixelStorei(GL_PACK_ROW_LENGTH, 0);
    }
    scene.active = 0;
    restore();
    return gl_ok("OpenGL pass");
}

unsigned stcc_gl_frame_texture(const StccFrameSurface *frame) {
    return renderer.screen[frame->buffer].color;
}

/* Credits retain one GPU image. Only the repeating 16-column dissolve
 * pattern is updated on the CPU. White pixels persist across fade steps. */
static struct {
    GLuint image, pattern;
    uint8_t white[480][16];
} credits;

int stcc_hardware_renderer_frame_snapshot_capture(const StccFrameSurface *frame) {
    if (frame->bits != 16 || frame->height > 480 || !stcc_gl_frame_texture(frame))
        return fail("Missing credits frame");
    if (!stcc_hardware_renderer_begin(frame))
        return 0;

    memset(credits.white, 0, sizeof credits.white);
    if (!credits.image)
        glGenTextures(1, &credits.image);
    glBindTexture(GL_TEXTURE_2D, credits.image);
    texture_parameters(GL_NEAREST);
    glCopyTexImage2D(
        GL_TEXTURE_2D, 0, GL_RGBA8, 0, 0, renderer.output->width, renderer.output->height, 0);
    return stcc_hardware_renderer_end();
}

int stcc_hardware_renderer_frame_snapshot_transition(const StccFrameSurface *frame,
                                                     const uint16_t *masks) {
    if (!credits.image || frame->height > 480 || frame->bits != 16)
        return fail("Invalid credits transition");
    if (!stcc_hardware_renderer_begin(frame))
        return 0;

    draw_layer(credits.image, frame->width, frame->height, 1, 1);
    for (int y = 0; y < frame->height; ++y)
        for (unsigned x = 0; x < 16; ++x)
            if (masks[y] & (1u << x))
                credits.white[y][x] = 255;

    if (!credits.pattern)
        glGenTextures(1, &credits.pattern);
    glBindTexture(GL_TEXTURE_2D, credits.pattern);
    texture_parameters(GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexImage2D(GL_TEXTURE_2D,
                 0,
                 GL_ALPHA8,
                 16,
                 frame->height,
                 0,
                 GL_ALPHA,
                 GL_UNSIGNED_BYTE,
                 credits.white);
    glColor4f(1, 1, 1, 1);
    glEnable(GL_ALPHA_TEST);
    glAlphaFunc(GL_GREATER, 0.5f);
    draw_layer(credits.pattern, frame->width, frame->height, frame->width / 16.0f, 0);
    return stcc_hardware_renderer_end();
}

void stcc_hardware_renderer_frame_snapshot_close(void) {
    if (credits.image)
        glDeleteTextures(1, &credits.image);
    if (credits.pattern)
        glDeleteTextures(1, &credits.pattern);
    credits.image = credits.pattern = 0;
}

const char *stcc_hardware_renderer_error(void) {
    return renderer.failure;
}

static int ranges_overlap(const uint8_t *a, size_t a_bytes, const uint8_t *b, size_t b_bytes) {
    const uintptr_t a_address = (uintptr_t)a;
    const uintptr_t b_address = (uintptr_t)b;

    if (!a || !b || !a_bytes || !b_bytes)
        return 0;
    if (a_address <= b_address)
        return b_address - a_address < a_bytes;
    return a_address - b_address < b_bytes;
}

void stcc_hardware_renderer_retire_pixels(const uint8_t *pixels, size_t bytes) {
    const int current = renderer.context && SDL_GL_GetCurrentContext() == renderer.context;
    unsigned i;

    for (i = 0; i < CACHE_COUNT; ++i) {
        TextureEntry *entry = &renderer.cache[i];

        if (!ranges_overlap(pixels, bytes, entry->source_owner, entry->source_bytes))
            continue;
        if (current && entry->name)
            glDeleteTextures(1, &entry->name);
        if (current)
            memset(entry, 0, sizeof *entry);
        else {
            entry->source_owner = NULL;
            entry->source_bytes = 0;
        }
    }
}

void stcc_hardware_renderer_close(void) {
    unsigned i;
    const int current = renderer.context && SDL_GL_GetCurrentContext() == renderer.context;
    if (current) {
        restore();
        stcc_hardware_renderer_frame_snapshot_close();
        RenderTarget *targets[] = {&renderer.screen[0], &renderer.screen[1], &renderer.indexed};
        for (unsigned i = 0; i < sizeof targets / sizeof targets[0]; ++i) {
            RenderTarget *target = targets[i];
            if (target->framebuffer)
                renderer.delete_framebuffers(1, &target->framebuffer);
            if (target->color)
                glDeleteTextures(1, &target->color);
            if (target->depth)
                glDeleteTextures(1, &target->depth);
        }
        if (renderer.background)
            glDeleteTextures(1, &renderer.background);
    }
    for (i = 0; i < CACHE_COUNT; i++) {
        if (current && renderer.cache[i].name)
            glDeleteTextures(1, &renderer.cache[i].name);
    }
    memset(&scene, 0, sizeof scene);
    memset(&renderer, 0, sizeof renderer);
}
