#ifndef STCC_GAME_DISPLAY_H
#define STCC_GAME_DISPLAY_H
#include "../platform/frame_surface.h"
#include "pixel_format.h"
#include <stdbool.h>

typedef enum StccColorFilter {
    STCC_FILTER_FULL,
    STCC_FILTER_RED,
    STCC_FILTER_GREEN,
    STCC_FILTER_BLUE
} StccColorFilter;

typedef struct StccDisplay {
    bool fullscreen, racing, menu_open;
    bool present, fading_credits;
    unsigned saved_race_mode, saved_menu_mode, menu_depth;
    /* Menu resolution changes preserve the selected gameplay mode. */
    unsigned selected_mode;
    StccPixelFormat format;
    uint16_t transparent_key, sky_gradient[16];
    StccColorFilter filter;
    bool filter_applied;
    StccFrameSurface front, back;
} StccDisplay;

typedef struct StccDisplayMode {
    uint32_t width, height;
    StccPixelFormat pixel_bytes;
} StccDisplayMode;

extern StccDisplay stcc_display;
bool stcc_display_mode_available(unsigned mode);
void stcc_reset_display(void);
void stcc_select_display_format(unsigned mode);
StccDisplayMode stcc_display_format(void);
StccDisplayMode stcc_gameplay_format(void);
void stcc_resize_display(StccDisplayMode mode);
void stcc_close_display(void);

void stcc_change_display_mode(unsigned mode);
void stcc_enter_race_display(bool attract);
void stcc_leave_race_display(void);
void stcc_enter_menu_display(void);
void stcc_leave_menu_display(void);

const StccFrameSurface *stcc_draw_surface(void);
const StccFrameSurface *stcc_presented_surface(void);
void stcc_present_frame(void);
void stcc_clear_frames(void);
#ifndef STCC_DREAMCAST
void stcc_prepare_view(void);
#endif

void stcc_select_color_filter(StccColorFilter filter);
void stcc_set_display_palette(const uint32_t colors[256]);
void stcc_fade_display_palette(uint32_t amount);

#endif
