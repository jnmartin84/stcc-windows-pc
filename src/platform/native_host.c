#include "keyboard_state.h"
#include "effects_audio.h"
#include "music.h"
#include "game/game.h"
#include "game/asset_path.h"
#include "game/game_error.h"
#include "game/native_state.h"
#include "game/platform.h"
#include "keymap.h"
#include "game/frontend.h"
#include "game/display.h"
#include "game/application_commands.h"
#include "platform_sdl.h"
#include "instance.h"
#include <setjmp.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <errno.h>
#include <sys/stat.h>
#ifdef _WIN32
#include <direct.h>
#else
#include <unistd.h>
#endif

static jmp_buf exit_target;
static bool can_exit;
static int exit_code;
static bool effects_muted;
static char failure[512];
static StccKeyboardState keyboard;
static char *disc_root, *save_root;

/* A key sample can poll SDL in the middle of an update. Dispatch commands
 * only at the next game-loop boundary, in the order SDL delivered them. */
typedef enum EventKind {
    COMMAND,
    MENU,
    FOCUS
} EventKind;

typedef struct PendingEvent {
    EventKind kind;
    unsigned value;
} PendingEvent;

static PendingEvent *events;
static size_t event_count, event_capacity;

_Noreturn void stcc_fatal(const char *message) {
    snprintf(failure, sizeof failure, "%s", message ? message : "Native game failure");
    exit_code = 1;
    if (can_exit)
        longjmp(exit_target, 1);
    fprintf(stderr, "STCC: %s\n", failure);
    abort();
}

_Noreturn void stcc_host_exit(int code) {
    exit_code = code;
    longjmp(exit_target, 1);
}

uint64_t stcc_host_ticks(void) {
    return SDL_GetTicks64();
}

static void queue_event(EventKind kind, unsigned value) {
    if (event_count == event_capacity) {
        size_t capacity = event_capacity ? event_capacity * 2 : 16;
        if (capacity < event_capacity || capacity > SIZE_MAX / sizeof *events)
            stcc_fatal("Too many pending window events");
        PendingEvent *next = realloc(events, capacity * sizeof *events);
        if (!next)
            stcc_fatal("Cannot allocate pending window events");
        events = next;
        event_capacity = capacity;
    }
    events[event_count++] = (PendingEvent){kind, value};
}

static void shortcut(const SDL_Keysym *key) {
    unsigned modifiers = key->mod & (KMOD_SHIFT | KMOD_CTRL | KMOD_ALT);
    if (modifiers & (KMOD_SHIFT | KMOD_CTRL))
        return;
    if (modifiers & KMOD_ALT) {
        switch (key->sym) {
        case SDLK_r:
            queue_event(COMMAND, STCC_CMD_RESTART_RACE);
            break;
        case SDLK_F2:
            queue_event(COMMAND, STCC_CMD_RESTART_GAME);
            break;
        case SDLK_F4:
            queue_event(COMMAND, STCC_CMD_EXIT);
            break;
        case SDLK_g:
            queue_event(MENU, STCC_MENU_GAME);
            break;
        case SDLK_s:
            queue_event(MENU, STCC_MENU_SETTINGS);
            break;
        case SDLK_h:
            queue_event(MENU, STCC_MENU_HELP);
            break;
        }
        return;
    }

    switch (key->sym) {
    case SDLK_ESCAPE:
        queue_event(COMMAND, STCC_CMD_RESUME);
        break;
    case SDLK_F1:
        queue_event(COMMAND, STCC_CMD_HELP);
        break;
    case SDLK_F3:
        queue_event(COMMAND, STCC_CMD_PAUSE);
        break;
    case SDLK_F5:
        queue_event(COMMAND, STCC_CMD_DEVICES);
        break;
    case SDLK_F6:
        queue_event(COMMAND, STCC_CMD_SETTINGS);
        break;
    case SDLK_F7:
        queue_event(COMMAND, STCC_CMD_OPTIONS);
        break;
    case SDLK_F9:
        queue_event(COMMAND, STCC_CMD_SOUND_TEST);
        break;
    case SDLK_F10:
        queue_event(MENU, STCC_MENU_GAME);
        break;
    }
}

static void poll_events(void) {
    SDL_Event event;
    SDL_Window *window = stcc_sdl.window;
    uint32_t id = window ? SDL_GetWindowID(window) : 0;

    while (SDL_PollEvent(&event)) {
        switch (event.type) {
        case SDL_QUIT:
            queue_event(COMMAND, STCC_CMD_EXIT);
            break;

        case SDL_KEYDOWN:
        case SDL_KEYUP:
            if (!event.key.windowID || event.key.windowID == id) {
                uint32_t key = stcc_key_from_sdl(event.key.keysym.sym);
                bool down = event.type == SDL_KEYDOWN;
                stcc_keyboard_event(&keyboard, key, down, event.key.repeat);
                if (down)
                    shortcut(&event.key.keysym);
            }
            break;

        case SDL_MOUSEBUTTONDOWN:
        case SDL_MOUSEBUTTONUP:
            if (!event.button.windowID || event.button.windowID == id) {
                /* Saved controls use virtual key numbers for mouse buttons. */
                static const uint8_t keys[] = {[SDL_BUTTON_LEFT] = 1,
                                               [SDL_BUTTON_RIGHT] = 2,
                                               [SDL_BUTTON_MIDDLE] = 4,
                                               [SDL_BUTTON_X1] = 5,
                                               [SDL_BUTTON_X2] = 6};
                unsigned button = event.button.button;
                if (button < sizeof keys && keys[button]) {
                    uint32_t key = keys[button];
                    stcc_keyboard_event(&keyboard,
                                        key,
                                        event.type == SDL_MOUSEBUTTONDOWN,
                                        stcc_keyboard_held(&keyboard, key));
                }
            }
            break;

        case SDL_WINDOWEVENT:
            if (event.window.windowID && event.window.windowID != id)
                break;
            if (event.window.event == SDL_WINDOWEVENT_CLOSE) {
                queue_event(COMMAND, STCC_CMD_EXIT);
            } else if (event.window.event == SDL_WINDOWEVENT_FOCUS_GAINED ||
                       event.window.event == SDL_WINDOWEVENT_FOCUS_LOST) {
                bool active = event.window.event == SDL_WINDOWEVENT_FOCUS_GAINED;
                stcc_sdl_effects_audible(!effects_muted && active);
                queue_event(FOCUS, active);
            }
            break;
        }
    }
}

static void window_focus(bool active) {
    SDL_Window *window = stcc_sdl.window;

    if (window && !(SDL_GetWindowFlags(window) & SDL_WINDOW_HIDDEN) &&
        active == stcc_frontend.window_inactive) {
        if (!active) {
            SDL_MinimizeWindow(window);
        } else if (stcc_display.fullscreen) {
            /* A fullscreen window is already restored by the host. */
            SDL_Rect bounds;
            SDL_SetWindowAlwaysOnTop(window, SDL_TRUE);
            SDL_RaiseWindow(window);
            if (SDL_GetDisplayBounds(0, &bounds) < 0 || bounds.w <= 0 || bounds.h <= 0)
                stcc_fatal("Cannot restore primary display bounds");
            SDL_SetWindowPosition(window, bounds.x, bounds.y);
            SDL_SetWindowSize(window, bounds.w, bounds.h);
        } else {
            SDL_RestoreWindow(window);
            SDL_ShowWindow(window);
            SDL_RaiseWindow(window);
        }
    }

    stcc_frontend_focus(active);
}

void stcc_host_pump(void) {
    const char *music_error = stcc_sdl_music_error();
    if (music_error)
        stcc_fatal(music_error);

    poll_events();
    for (size_t i = 0; i < event_count; ++i) {
        PendingEvent event = events[i];
        switch (event.kind) {
        case COMMAND:
            stcc_application_command((StccCommand)event.value);
            break;
        case MENU:
            stcc_application_menu((StccMenuGroup)event.value);
            break;
        case FOCUS:
            window_focus(event.value != 0);
            break;
        }
    }
    event_count = 0;
}

StccKeySample stcc_sample_key(uint32_t key) {
    poll_events();
    return stcc_keyboard_sample(&keyboard, key);
}

#ifdef _WIN32
static int fold(int c) {
    return c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c;
}
#endif

static bool make_directories(char *path) {
    size_t i = 1, n = strlen(path);
    if (!n)
        return false;
#ifdef _WIN32
    if (n >= 3 && path[1] == ':')
        i = 3;
#endif
    for (; i <= n; ++i) {
        if (path[i] != '/' && path[i] != '\\' && path[i] != 0)
            continue;
        char saved = path[i];
        path[i] = 0;
#ifdef _WIN32
        int status = _mkdir(path);
#else
        int status = mkdir(path, 0755);
#endif
        path[i] = saved;
        if (status && errno != EEXIST)
            return false;
    }
    return true;
}

static char *canonical_destination(const char *name) {
#ifdef _WIN32
    return _fullpath(NULL, name, 0);
#else
    char *absolute = stcc_platform_absolute_path(name), *resolved;
    size_t cut;
    if (!absolute)
        return NULL;
    cut = strlen(absolute);
    for (;;) {
        char saved = absolute[cut];
        absolute[cut] = 0;
        resolved = realpath(absolute, NULL);
        absolute[cut] = saved;
        if (resolved) {
            size_t n = strlen(resolved), tail = strlen(absolute + cut);
            char *out = malloc(n + tail + 1);
            if (out) {
                memcpy(out, resolved, n);
                memcpy(out + n, absolute + cut, tail + 1);
            }
            free(resolved);
            free(absolute);
            return out;
        }
        while (cut && absolute[cut - 1] != '/')
            --cut;
        if (cut > 1)
            --cut;
        else if (cut == 1) {
            cut = 0;
        } else
            break;
    }
    free(absolute);
    return NULL;
#endif
}

static int within(const char *path, const char *root) {
    size_t i, n = strlen(root);
    if (strlen(path) < n)
        return 0;
    for (i = 0; i < n; ++i) {
#ifdef _WIN32
        if (fold((unsigned char)path[i]) != fold((unsigned char)root[i]))
            return 0;
#else
        if (path[i] != root[i])
            return 0;
#endif
    }
    return path[n] == 0 || path[n] == '/' || path[n] == '\\';
}

static void configure_roots(const char *disc, const char *save) {
    struct stat info;
    disc_root = canonical_destination(disc);
    save_root = canonical_destination(save);
    if (!disc_root || !save_root)
        stcc_fatal("Cannot resolve native data/save directories");
    if (within(disc_root, save_root) || within(save_root, disc_root))
        stcc_fatal("Data and save directories must be disjoint");
    if (stat(disc_root, &info))
        stcc_fatal("Game data missing. Run python3 tools/prepare.py with your CUE file first.");
#ifdef _WIN32
    if ((info.st_mode & _S_IFMT) != _S_IFDIR)
        stcc_fatal("Native data path is not a directory");
#else
    if (!S_ISDIR(info.st_mode))
        stcc_fatal("Native data path is not a directory");
#endif
    if (!make_directories(save_root))
        stcc_fatal("Cannot create native save directory");
    stcc_paths = (StccPaths){.disc = disc_root, .saves = save_root};
}

typedef struct LaunchOptions {
    const char *disc, *save, *cue, *frame;
    StccWindowMode mode;
    uint64_t duration;
    bool muted, fullscreen;
    char game_options[4096];
} LaunchOptions;

static bool add_game_option(LaunchOptions *options, const char *value) {
    size_t used = strlen(options->game_options);
    size_t bytes = strlen(value);
    if (bytes + used + 2 > sizeof options->game_options) {
        fprintf(stderr, "Game options exceed launch capacity\n");
        return false;
    }

    if (used)
        options->game_options[used++] = ' ';
    memcpy(options->game_options + used, value, bytes + 1);
    return true;
}

static bool parse_options(LaunchOptions *options, int argc, char **argv) {
    for (int i = 1; i < argc; ++i) {
        const char *arg = argv[i];
        if (!strcmp(arg, "--visible"))
            options->mode = STCC_WINDOW_VISIBLE;
        else if (!strcmp(arg, "--headless-gl"))
            options->mode = STCC_WINDOW_HIDDEN;
        else if (!strcmp(arg, "--headless"))
            options->mode = STCC_WINDOW_NONE;
        else if (!strcmp(arg, "--mute"))
            options->muted = true;
        else if (!strcmp(arg, "--sound"))
            options->muted = false;
        else if (!strcmp(arg, "--windowed"))
            options->fullscreen = false;
        else if (!strcmp(arg, "--fullscreen"))
            options->fullscreen = true;
        else if (arg[0] == '/' && arg[1] && strchr("DdNn", arg[1])) {
            if (!add_game_option(options, arg))
                return false;
        } else {
            if (++i >= argc) {
                fprintf(stderr, "Missing value for %s\n", arg);
                return false;
            }
            const char *value = argv[i];
            if (!strcmp(arg, "--disc"))
                options->disc = value;
            else if (!strcmp(arg, "--save"))
                options->save = value;
            else if (!strcmp(arg, "--cue"))
                options->cue = value;
            else if (!strcmp(arg, "--frame-out"))
                options->frame = value;
            else if (!strcmp(arg, "--game-options")) {
                if (!add_game_option(options, value))
                    return false;
            } else if (!strcmp(arg, "--duration-ms")) {
                char *end;
                errno = 0;
                options->duration = strtoull(value, &end, 10);
                if (errno || end == value || *end || *value == '-') {
                    fprintf(stderr, "Invalid duration: %s\n", value);
                    return false;
                }
            } else {
                fprintf(stderr, "Unsupported option: %s\n", arg);
                return false;
            }
        }
    }
    return true;
}

static int run_session(const LaunchOptions *launch) {
    configure_roots(launch->disc, launch->save);
    stcc_initialize_state();

    const char *music_error =
        stcc_sdl_music_open(launch->cue, launch->mode != STCC_WINDOW_VISIBLE || launch->muted);
    if (music_error)
        stcc_fatal(music_error);
    if (!stcc_sdl_open(launch->mode, &keyboard))
        stcc_fatal(stcc_platform_error());
    if (!stcc_platform_instance_acquire())
        stcc_fatal(stcc_platform_instance_error());
    SDL_StopTextInput();

    effects_muted = launch->muted;
    SDL_Window *window = stcc_sdl.window;
    bool active = !window || (SDL_GetWindowFlags(window) & SDL_WINDOW_INPUT_FOCUS);
    stcc_sdl_effects_audible(!effects_muted && active);
    return stcc_game_run(launch->duration, launch->fullscreen, launch->game_options);
}

int main(int argc, char **argv) {
    LaunchOptions launch = {.disc = "build/disc",
                            .save = "saves",
                            .cue = "build/music.cue",
                            .mode = STCC_WINDOW_VISIBLE};
    if (!parse_options(&launch, argc, argv))
        return 2;

    can_exit = true;
    exit_code = 0;
    failure[0] = 0;
    if (setjmp(exit_target) == 0)
        exit_code = run_session(&launch);
    if (failure[0])
        fprintf(stderr, "STCC: %s\n", failure);
    if (launch.frame && !stcc_sdl_save_frame(launch.frame))
        fprintf(stderr, "STCC frame: %s\n", stcc_platform_error());

    if (setjmp(exit_target) == 0)
        stcc_game_close();
    else
        fprintf(stderr, "STCC cleanup: %s\n", failure);
    can_exit = false;
    stcc_music_close();
    stcc_sdl_effects_close();
    free(events);
    events = NULL;
    event_count = event_capacity = 0;
    stcc_paths = (StccPaths){0};
    free(disc_root);
    free(save_root);
    disc_root = save_root = NULL;

    return exit_code;
}
