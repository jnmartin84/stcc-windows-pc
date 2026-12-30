#ifndef STCC_SDL_PLATFORM_H
#define STCC_SDL_PLATFORM_H

#include "keyboard_state.h"
#include <SDL.h>

typedef enum StccWindowMode {
    STCC_WINDOW_NONE,
    STCC_WINDOW_VISIBLE,
    STCC_WINDOW_HIDDEN
} StccWindowMode;

typedef struct StccSdlDisplay {
    SDL_Window *window;
    SDL_GLContext context;
    StccKeyboardState *keyboard;
    char failure[512];
} StccSdlDisplay;

extern StccSdlDisplay stcc_sdl;

int stcc_sdl_fail(const char *operation);
void stcc_dialog_text(
    SDL_Surface *surface, int x, int y, const char *text, uint32_t color, int scale);
int stcc_sdl_open(StccWindowMode mode, StccKeyboardState *keys);
int stcc_sdl_save_frame(const char *path);

#endif
