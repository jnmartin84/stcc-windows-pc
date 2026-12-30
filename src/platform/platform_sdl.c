#include "platform_sdl.h"
#include "instance.h"
#include "game/platform.h"
#include "game/hardware_renderer.h"
#include "renderer_gl.h"
#include "frame_surface.h"
#include <SDL_opengl.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

StccSdlDisplay stcc_sdl;
static GLuint texture, frame_texture;
static uint8_t *rgba;
static size_t capacity;
static uint32_t frame_width, frame_height;
static char debug_text[32];

void stcc_platform_debug_text(const char *text) {
    snprintf(debug_text, sizeof debug_text, "%s", text ? text : "");
}

enum {
    MIN_WINDOW_WIDTH = 640,
    MIN_WINDOW_HEIGHT = 480
};

int stcc_sdl_fail(const char *operation) {
    snprintf(stcc_sdl.failure, sizeof stcc_sdl.failure, "%s: %s", operation, SDL_GetError());
    return 0;
}

int stcc_sdl_open(StccWindowMode mode, StccKeyboardState *keys) {
    stcc_sdl.keyboard = keys;
    if (mode == STCC_WINDOW_NONE)
        return 1;
    if (SDL_InitSubSystem(SDL_INIT_VIDEO | SDL_INIT_EVENTS))
        return stcc_sdl_fail("SDL video");
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 1);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    stcc_sdl.window =
        SDL_CreateWindow("Sega Touring Car Championship",
                         SDL_WINDOWPOS_CENTERED,
                         SDL_WINDOWPOS_CENTERED,
                         MIN_WINDOW_WIDTH,
                         MIN_WINDOW_HEIGHT,
                         SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI |
                             (mode == STCC_WINDOW_HIDDEN ? SDL_WINDOW_HIDDEN : SDL_WINDOW_SHOWN));
    if (!stcc_sdl.window)
        return stcc_sdl_fail("SDL window");
    SDL_SetWindowMinimumSize(stcc_sdl.window, MIN_WINDOW_WIDTH, MIN_WINDOW_HEIGHT);
    stcc_sdl.context = SDL_GL_CreateContext(stcc_sdl.window);
    if (!stcc_sdl.context)
        return stcc_sdl_fail("OpenGL context");
    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
    return 1;
}

bool stcc_platform_cursor(bool show) {
    return SDL_ShowCursor(show ? SDL_ENABLE : SDL_DISABLE) >= 0;
}

int stcc_platform_configure(uint32_t width, uint32_t height, int fullscreen) {
    if (!stcc_sdl.window)
        return 1;
    if (width < MIN_WINDOW_WIDTH)
        width = MIN_WINDOW_WIDTH;
    if (height < MIN_WINDOW_HEIGHT)
        height = MIN_WINDOW_HEIGHT;
    SDL_SetWindowSize(stcc_sdl.window, (int)width, (int)height);
    if (SDL_SetWindowFullscreen(stcc_sdl.window, fullscreen ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0))
        return stcc_sdl_fail("SDL fullscreen");
    if (!fullscreen)
        SDL_SetWindowAlwaysOnTop(stcc_sdl.window, SDL_FALSE);
    return 1;
}

const char *stcc_platform_error(void) {
    return stcc_sdl.failure;
}

static void draw_quad(GLuint name, float left, float top, float right, float bottom, int inverted) {
    glBindTexture(GL_TEXTURE_2D, name);
    glColor4f(1, 1, 1, 1);
    glBegin(GL_QUADS);
    glTexCoord2f(0, inverted);
    glVertex2f(left, top);
    glTexCoord2f(1, inverted);
    glVertex2f(right, top);
    glTexCoord2f(1, 1 - inverted);
    glVertex2f(right, bottom);
    glTexCoord2f(0, 1 - inverted);
    glVertex2f(left, bottom);
    glEnd();
}

/* Only the optional frame-rate text needs a CPU bitmap on a GPU frame. */
static int draw_frame_rate(void) {
    int width = (int)strlen(debug_text) * 12;
    SDL_Surface *label = SDL_CreateRGBSurfaceWithFormat(0, width, 16, 32, SDL_PIXELFORMAT_RGBA32);
    if (!label)
        return stcc_sdl_fail("Frame-rate label");
    SDL_FillRect(label, NULL, SDL_MapRGBA(label->format, 255, 255, 255, 255));
    stcc_dialog_text(label, 0, 0, debug_text, SDL_MapRGBA(label->format, 0, 0, 0, 255), 2);

    glBindTexture(GL_TEXTURE_2D, texture);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, width, 16, 0, GL_RGBA, GL_UNSIGNED_BYTE, label->pixels);
    SDL_FreeSurface(label);
    draw_quad(
        texture, 30.0f / frame_width, 0, (30.0f + width) / frame_width, 16.0f / frame_height, 0);
    return 1;
}

static int draw_current(int wait, int swap) {
    int w, h, view_w, view_h;
    if (!stcc_sdl.window || !frame_width)
        return 1;
    if (SDL_GL_MakeCurrent(stcc_sdl.window, stcc_sdl.context))
        return stcc_sdl_fail("OpenGL current context");
    SDL_GL_SetSwapInterval(wait ? 1 : 0);
    SDL_GL_GetDrawableSize(stcc_sdl.window, &w, &h);
    if (w <= 0 || h <= 0)
        return 1;
    glViewport(0, 0, w, h);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    view_w = w;
    view_h = h;
    if ((uint64_t)(unsigned)w * frame_height > (uint64_t)(unsigned)h * frame_width)
        view_w = (int)((uint64_t)(unsigned)h * frame_width / frame_height);
    else
        view_h = (int)((uint64_t)(unsigned)w * frame_height / frame_width);
    glViewport((w - view_w) / 2, (h - view_h) / 2, view_w, view_h);
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glOrtho(0, 1, 1, 0, -1, 1);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    glEnable(GL_TEXTURE_2D);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);
    if (frame_texture) {
        draw_quad(frame_texture, 0, 0, 1, 1, 1);
    } else {
        glBindTexture(GL_TEXTURE_2D, texture);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glTexImage2D(GL_TEXTURE_2D,
                     0,
                     GL_RGBA,
                     (GLsizei)frame_width,
                     (GLsizei)frame_height,
                     0,
                     GL_RGBA,
                     GL_UNSIGNED_BYTE,
                     rgba);
        draw_quad(texture, 0, 0, 1, 1, 0);
    }
    if (debug_text[0] && !draw_frame_rate())
        return 0;
    if (swap)
        SDL_GL_SwapWindow(stcc_sdl.window);
    return 1;
}

int stcc_platform_present_existing(void) {
    return draw_current(0, 1);
}

static int prepare_rgba(uint32_t width, uint32_t height) {
    size_t count;
    if (!width || !height || width > INT32_MAX || height > INT32_MAX ||
        (size_t)height > SIZE_MAX / (size_t)width || (size_t)width * height > SIZE_MAX / 4) {
        snprintf(stcc_sdl.failure, sizeof stcc_sdl.failure, "invalid game framebuffer");
        return 0;
    }
    count = (size_t)width * height;
    if (capacity < count * 4) {
        uint8_t *next = realloc(rgba, count * 4);
        if (!next) {
            snprintf(stcc_sdl.failure, sizeof stcc_sdl.failure, "OpenGL upload allocation failed");
            return 0;
        }
        rgba = next;
        capacity = count * 4;
    }
    return 1;
}

static int present_rgba(uint32_t width, uint32_t height, int wait) {
    frame_texture = 0;
    frame_width = width;
    frame_height = height;
    return draw_current(wait, 1);
}

static SDL_Surface *pause_bitmap;

void stcc_platform_release_pause(void) {
    SDL_FreeSurface(pause_bitmap);
    pause_bitmap = NULL;
}

const char *stcc_platform_load_pause(const char *path) {
    stcc_platform_release_pause();
    SDL_Surface *loaded = SDL_LoadBMP(path);
    if (!loaded)
        return NULL; /* Missing pause art is optional. */

    pause_bitmap = SDL_ConvertSurfaceFormat(loaded, SDL_PIXELFORMAT_RGBA32, 0);
    SDL_FreeSurface(loaded);
    return pause_bitmap ? NULL : SDL_GetError();
}

const char *stcc_platform_draw_pause(void) {
    if (!pause_bitmap)
        return NULL;

    const unsigned width = pause_bitmap->w;
    const unsigned height = pause_bitmap->h;
    if (!prepare_rgba(width, height))
        return stcc_sdl.failure;

    if (SDL_LockSurface(pause_bitmap) != 0)
        return SDL_GetError();

    const uint8_t *pixels = pause_bitmap->pixels;
    for (size_t row = 0; row < height; ++row)
        memcpy(rgba + row * width * 4, pixels + row * pause_bitmap->pitch, width * 4);

    SDL_UnlockSurface(pause_bitmap);
    return present_rgba(width, height, 0) ? NULL : "Pause bitmap SDL presentation failed";
}

int stcc_platform_present_surface(const StccFrameSurface *surface,
                                  const uint32_t palette[256],
                                  int wait) {
    if (!surface || surface->width <= 0 || surface->height <= 0 || surface->buffer > 1)
        return stcc_sdl_fail("Invalid frame size");

    if (!surface->pixels) {
        frame_texture = stcc_gl_frame_texture(surface);
        if (!frame_texture) {
            snprintf(stcc_sdl.failure, sizeof stcc_sdl.failure, "No OpenGL frame to present");
            return 0;
        }
        frame_width = surface->width;
        frame_height = surface->height;
        return draw_current(wait, 1);
    }

    if ((surface->bits != 8 && surface->bits != 16) || (surface->bits == 8 && !palette) ||
        surface->pitch < surface->width * (int)(surface->bits / 8) ||
        (size_t)surface->height * surface->pitch > surface->bytes ||
        !prepare_rgba(surface->width, surface->height))
        return stcc_sdl_fail("Invalid CPU frame");

    for (int y = 0; y < surface->height; ++y) {
        const uint8_t *source = surface->pixels + y * surface->pitch;
        uint8_t *destination = rgba + (size_t)y * surface->width * 4;
        for (int x = 0; x < surface->width; ++x, destination += 4) {
            if (surface->bits == 8) {
                uint32_t color = palette[source[x]];
                destination[0] = (uint8_t)(color >> 16);
                destination[1] = (uint8_t)(color >> 8);
                destination[2] = (uint8_t)color;
                destination[3] = (uint8_t)(color >> 24);
            } else {
                const uint16_t color = source[x * 2] | (uint16_t)source[x * 2 + 1] << 8;
                unsigned red = color >> 11, green = color >> 5 & 63, blue = color & 31;
                destination[0] = (uint8_t)((red << 3) | (red >> 2));
                destination[1] = (uint8_t)((green << 2) | (green >> 4));
                destination[2] = (uint8_t)((blue << 3) | (blue >> 2));
                destination[3] = 255;
            }
        }
    }
    return present_rgba(surface->width, surface->height, wait);
}

int stcc_sdl_save_frame(const char *path) {
    SDL_Surface *surface;
    int result, w = (int)frame_width, h = (int)frame_height, y;
    uint8_t *pixels = rgba, *capture = NULL;
    if ((!stcc_sdl.context && !rgba) || !frame_width) {
        snprintf(stcc_sdl.failure, sizeof stcc_sdl.failure, "game has not presented a framebuffer");
        return 0;
    }
    if (stcc_sdl.context) {
        if (!draw_current(0, 0))
            return 0;
        SDL_GL_GetDrawableSize(stcc_sdl.window, &w, &h);
        if (w <= 0 || h <= 0 || (size_t)w > SIZE_MAX / 4 / (size_t)h)
            return 0;
        capture = malloc((size_t)w * h * 4);
        if (!capture)
            return 0;
        glReadBuffer(GL_BACK);
        glPixelStorei(GL_PACK_ALIGNMENT, 1);
        glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, capture);
        for (y = 0; y < h / 2; ++y) {
            int x;
            for (x = 0; x < w * 4; ++x) {
                uint8_t t = capture[(size_t)y * w * 4 + x];
                capture[(size_t)y * w * 4 + x] = capture[(size_t)(h - 1 - y) * w * 4 + x];
                capture[(size_t)(h - 1 - y) * w * 4 + x] = t;
            }
        }
        pixels = capture;
    }
    surface = SDL_CreateRGBSurfaceWithFormatFrom(pixels, w, h, 32, w * 4, SDL_PIXELFORMAT_RGBA32);
    if (!surface) {
        free(capture);
        return stcc_sdl_fail("frame capture surface");
    }
    result = SDL_SaveBMP(surface, path);
    SDL_FreeSurface(surface);
    free(capture);
    return result ? stcc_sdl_fail("frame capture") : 1;
}

void stcc_platform_close(void) {
    stcc_sdl.keyboard = NULL;
    stcc_platform_instance_release();
    if (stcc_sdl.context)
        SDL_GL_MakeCurrent(stcc_sdl.window, stcc_sdl.context);
    stcc_hardware_renderer_close();
    if (stcc_sdl.context) {
        glDeleteTextures(1, &texture);
        SDL_GL_DeleteContext(stcc_sdl.context);
        stcc_sdl.context = NULL;
    }
    if (stcc_sdl.window) {
        SDL_DestroyWindow(stcc_sdl.window);
        stcc_sdl.window = NULL;
        SDL_QuitSubSystem(SDL_INIT_VIDEO | SDL_INIT_EVENTS);
    }
    free(rgba);
    rgba = NULL;
    capacity = 0;
    frame_texture = 0;
    frame_width = 0;
    frame_height = 0;
}
