#ifndef STCC_GAME_PLATFORM_H
#define STCC_GAME_PLATFORM_H
#include <stdint.h>
#include "application_commands.h"
#include "platform/keyboard_state.h"
#include <stddef.h>
/* The caller frees returned paths. File dialogs return 1 for a selection,
 * 0 for cancellation and -1 for a platform error. */
char *stcc_platform_absolute_path(const char *path);
int stcc_platform_choose_file(const char *title,
                              const char *initial,
                              const char *extension,
                              char **selected);

typedef struct StccMessage {
    const char *title;
    const char *text;
    bool informational;
} StccMessage;

bool stcc_platform_message(StccMessage message);
int stcc_platform_choice(const char *title,
                         const char *message,
                         const char *const *labels,
                         unsigned count,
                         int accept,
                         int cancel);

typedef struct StccPlatformMenuItem {
    const char *label;
    StccCommand command;
    StccMenuGroup group;
    bool enabled, checked;
} StccPlatformMenuItem;

StccCommand
stcc_platform_command_menu(const StccPlatformMenuItem *items, unsigned count, StccMenuGroup group);

int stcc_platform_save_file(const char *title, const char *initial, char **selected);
/* Each observation consumes this key's pending press. */
StccKeySample stcc_sample_key(uint32_t key);
int stcc_platform_configure(uint32_t width, uint32_t height, int fullscreen);
/* Menus can cover the game with PAUSE_BG.BMP. Errors are borrowed. */
const char *stcc_platform_load_pause(const char *path);
const char *stcc_platform_draw_pause(void);
void stcc_platform_release_pause(void);
#ifndef STCC_DREAMCAST
struct StccFrameSurface;
int stcc_platform_open_document(const char *path);
bool stcc_platform_cursor(bool show);
int stcc_platform_present_surface(const struct StccFrameSurface *surface,
                                  const uint32_t palette[256],
                                  int wait);
#endif

/* Present the retained frame or finish a pending PowerVR scene. */
int stcc_platform_present_existing(void);
/* NULL clears the current diagnostic text. */
void stcc_platform_debug_text(const char *text);
const char *stcc_platform_error(void);
void stcc_platform_close(void);
#endif
