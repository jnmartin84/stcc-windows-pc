#ifndef STCC_GAME_FRONTEND_H
#define STCC_GAME_FRONTEND_H

#include <stdbool.h>
#include <stdint.h>

typedef struct StccFrontend {
    bool title_active;
    bool window_inactive;
    int32_t saved_music_track;
} StccFrontend;

extern StccFrontend stcc_frontend;

void stcc_frontend_initialize(void);
void stcc_frontend_close(void);
void stcc_load_pause_background(void);
void stcc_set_menu_open(bool open);
void stcc_schedule_dialog(void (*action)(void));
void stcc_run_pending_dialog(void);
#ifndef STCC_DREAMCAST
void stcc_frontend_focus(bool active);
#endif

#endif
