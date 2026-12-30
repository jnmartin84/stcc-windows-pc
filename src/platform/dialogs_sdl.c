#include "platform_sdl.h"
#include "game/platform.h"
#include "game/option_form.h"
#include "keymap.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

bool stcc_platform_message(StccMessage message) {
    /* Hidden development runs report real game errors without opening an
     * interactive dialog or manufacturing a successful import. */
    if (!stcc_sdl.window || (SDL_GetWindowFlags(stcc_sdl.window) & SDL_WINDOW_HIDDEN)) {
        fprintf(stderr, "%s: %s\n", message.title, message.text);
        return true;
    }
    uint32_t flags = message.informational ? SDL_MESSAGEBOX_INFORMATION : SDL_MESSAGEBOX_ERROR;
    if (SDL_ShowSimpleMessageBox(flags, message.title, message.text, stcc_sdl.window) < 0)
        return stcc_sdl_fail("Game message");
    if (stcc_sdl.context)
        SDL_GL_MakeCurrent(stcc_sdl.window, stcc_sdl.context);
    return true;
}

/* Small bitmap font shared with the optional frame-rate overlay. */
static const uint8_t dialog_letters[52][7] = {
    {14, 17, 17, 31, 17, 17, 17}, {30, 17, 17, 30, 17, 17, 30}, {14, 17, 16, 16, 16, 17, 14},
    {30, 17, 17, 17, 17, 17, 30}, {31, 16, 16, 30, 16, 16, 31}, {31, 16, 16, 30, 16, 16, 16},
    {14, 17, 16, 23, 17, 17, 15}, {17, 17, 17, 31, 17, 17, 17}, {14, 4, 4, 4, 4, 4, 14},
    {7, 2, 2, 2, 18, 18, 12},     {17, 18, 20, 24, 20, 18, 17}, {16, 16, 16, 16, 16, 16, 31},
    {17, 27, 21, 21, 17, 17, 17}, {17, 25, 25, 21, 19, 19, 17}, {14, 17, 17, 17, 17, 17, 14},
    {30, 17, 17, 30, 16, 16, 16}, {14, 17, 17, 17, 21, 18, 13}, {30, 17, 17, 30, 20, 18, 17},
    {15, 16, 16, 14, 1, 1, 30},   {31, 4, 4, 4, 4, 4, 4},       {17, 17, 17, 17, 17, 17, 14},
    {17, 17, 17, 17, 17, 10, 4},  {17, 17, 17, 21, 21, 21, 10}, {17, 17, 10, 4, 10, 17, 17},
    {17, 17, 10, 4, 4, 4, 4},     {31, 1, 2, 4, 8, 16, 31},     {0, 0, 14, 1, 15, 17, 15},
    {16, 16, 30, 17, 17, 17, 30}, {0, 0, 14, 16, 16, 17, 14},   {1, 1, 15, 17, 17, 17, 15},
    {0, 0, 14, 17, 31, 16, 14},   {6, 9, 8, 28, 8, 8, 8},       {0, 15, 17, 17, 15, 1, 14},
    {16, 16, 30, 17, 17, 17, 17}, {4, 0, 12, 4, 4, 4, 14},      {2, 0, 6, 2, 2, 18, 12},
    {16, 16, 17, 18, 28, 18, 17}, {12, 4, 4, 4, 4, 4, 14},      {0, 0, 26, 21, 21, 21, 21},
    {0, 0, 30, 17, 17, 17, 17},   {0, 0, 14, 17, 17, 17, 14},   {0, 30, 17, 17, 30, 16, 16},
    {0, 15, 17, 17, 15, 1, 1},    {0, 0, 22, 25, 16, 16, 16},   {0, 0, 15, 16, 14, 1, 30},
    {8, 8, 28, 8, 8, 9, 6},       {0, 0, 17, 17, 17, 19, 13},   {0, 0, 17, 17, 17, 10, 4},
    {0, 0, 17, 17, 21, 21, 10},   {0, 0, 17, 10, 4, 10, 17},    {0, 17, 17, 17, 15, 1, 14},
    {0, 0, 31, 2, 4, 8, 31}};
static const uint8_t dialog_digits[10][7] = {{14, 17, 19, 21, 25, 17, 14},
                                             {4, 12, 4, 4, 4, 4, 14},
                                             {14, 17, 1, 2, 4, 8, 31},
                                             {30, 1, 1, 14, 1, 1, 30},
                                             {2, 6, 10, 18, 31, 2, 2},
                                             {31, 16, 16, 30, 1, 1, 30},
                                             {14, 16, 16, 30, 17, 17, 14},
                                             {31, 1, 2, 4, 8, 8, 8},
                                             {14, 17, 17, 14, 17, 17, 14},
                                             {14, 17, 17, 15, 1, 1, 14}};

void stcc_dialog_text(
    SDL_Surface *surface, int x, int y, const char *text, uint32_t color, int scale) {
    int start = x;
    unsigned row, col;
    for (; *text; ++text) {
        unsigned char c = (unsigned char)*text;
        uint8_t bits[7] = {0};
        const uint8_t *glyph = bits;
        /* Native German dialog labels use UTF-8 umlauts. Keep the bitmap font,
         * including the two dots, with the same small bitmap font. */
        int umlaut = 0;
        if (c == 0xc3 && text[1]) {
            unsigned char accent = (unsigned char)text[1];
            if (accent == 0x84 || accent == 0xa4) {
                c = accent == 0x84 ? 'A' : 'a';
                umlaut = 1;
                ++text;
            } else if (accent == 0x96 || accent == 0xb6) {
                c = accent == 0x96 ? 'O' : 'o';
                umlaut = 1;
                ++text;
            } else if (accent == 0x9c || accent == 0xbc) {
                c = accent == 0x9c ? 'U' : 'u';
                umlaut = 1;
                ++text;
            }
        }
        if (c == '\n' || x > surface->w - 12 * scale) {
            x = start;
            y += 12 * scale;
            if (c == '\n')
                continue;
        }
        if (y > surface->h - 10 * scale)
            return;
        if (c >= 'A' && c <= 'Z')
            glyph = dialog_letters[c - 'A'];
        else if (c >= 'a' && c <= 'z')
            glyph = dialog_letters[26 + c - 'a'];
        else if (c >= '0' && c <= '9')
            glyph = dialog_digits[c - '0'];
        else if (c == '.')
            bits[6] = 4;
        else if (c == '_')
            bits[6] = 31;
        else if (c == '-')
            bits[3] = 31;
        else if (c == '/' || c == '\\')
            for (row = 0; row < 7; ++row)
                bits[row] = (uint8_t)(1u << (c == '/' ? row * 4 / 6 : 4 - row * 4 / 6));
        else if (c == ':') {
            bits[2] = 4;
            bits[5] = 4;
        } else if (c == '(') {
            bits[0] = 2;
            bits[1] = 4;
            bits[2] = bits[3] = bits[4] = 8;
            bits[5] = 4;
            bits[6] = 2;
        } else if (c == ')') {
            bits[0] = 8;
            bits[1] = 4;
            bits[2] = bits[3] = bits[4] = 2;
            bits[5] = 4;
            bits[6] = 8;
        } else if (c != ' ') {
            bits[0] = 14;
            bits[1] = 17;
            bits[2] = 2;
            bits[3] = 4;
            bits[5] = 4;
        }
        if (umlaut) {
            SDL_Rect a = {x + scale, y - 2 * scale, scale, scale},
                     b = {x + 3 * scale, y - 2 * scale, scale, scale};
            SDL_FillRect(surface, &a, color);
            SDL_FillRect(surface, &b, color);
        }
        for (row = 0; row < 7; ++row)
            for (col = 0; col < 5; ++col)
                if (glyph[row] & (16u >> col)) {
                    SDL_Rect dot = {x + (int)col * scale, y + (int)row * scale, scale, scale};
                    SDL_FillRect(surface, &dot, color);
                }
        x += 6 * scale;
    }
}

typedef struct ModalDialog {
    SDL_Window *window;
    uint32_t id;
    bool failed;
} ModalDialog;

static bool open_dialog(ModalDialog *dialog, const char *title, int width, int height) {
    if (!stcc_sdl.window) {
        snprintf(stcc_sdl.failure, sizeof stcc_sdl.failure, "No window for %s", title);
        return false;
    }

    uint32_t flags = SDL_GetWindowFlags(stcc_sdl.window) & SDL_WINDOW_HIDDEN;
    dialog->window = SDL_CreateWindow(
        title, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, width, height, flags);
    if (!dialog->window)
        return stcc_sdl_fail(title);
    if (!flags)
        SDL_SetWindowModalFor(dialog->window, stcc_sdl.window);
    dialog->id = SDL_GetWindowID(dialog->window);
    dialog->failed = false;
    return true;
}

static SDL_Surface *dialog_surface(ModalDialog *dialog) {
    SDL_Surface *surface = SDL_GetWindowSurface(dialog->window);
    if (!surface) {
        stcc_sdl_fail("Get dialog surface");
        dialog->failed = true;
    }
    return surface;
}

static bool dialog_event(ModalDialog *dialog, SDL_Event *event) {
    if (SDL_UpdateWindowSurface(dialog->window) < 0 || !SDL_WaitEvent(event)) {
        stcc_sdl_fail("Update dialog");
        dialog->failed = true;
        return false;
    }

    /* A key released during a modal prompt must stay up when play resumes. */
    if (event->type == SDL_KEYUP)
        stcc_keyboard_event(
            stcc_sdl.keyboard, stcc_key_from_sdl(event->key.keysym.sym), false, false);

    bool closing = event->type == SDL_WINDOWEVENT && event->window.event == SDL_WINDOWEVENT_CLOSE;
    if (event->type == SDL_QUIT ||
        (closing && event->window.windowID == SDL_GetWindowID(stcc_sdl.window))) {
        SDL_PushEvent(event);
        return false;
    }
    return !closing || event->window.windowID != dialog->id;
}

static bool close_dialog(ModalDialog *dialog) {
    SDL_DestroyWindow(dialog->window);
    if (stcc_sdl.context && SDL_GL_MakeCurrent(stcc_sdl.window, stcc_sdl.context))
        return stcc_sdl_fail("Resume game display");
    return !dialog->failed;
}

int stcc_platform_choice(const char *title,
                         const char *message,
                         const char *const *labels,
                         unsigned count,
                         int accept,
                         int cancel) {
    enum {
        VISIBLE = 8,
        ROW = 38,
        TOP = 286
    };

    ModalDialog dialog;
    SDL_Event event;
    unsigned focus = (unsigned)accept, first = 0;
    int chosen = cancel;
    if (!labels || focus >= count || (unsigned)cancel >= count) {
        snprintf(stcc_sdl.failure, sizeof stcc_sdl.failure, "Invalid choices in %s", title);
        return -1;
    }
    if (!open_dialog(&dialog, title, 800, 640))
        return -1;

    for (;;) {
        uint32_t ink, paper, highlight;
        SDL_Rect clip = {24, 24, 752, 238};
        if (focus < first)
            first = focus;
        else if (focus >= first + VISIBLE)
            first = focus - VISIBLE + 1;
        SDL_Surface *surface = dialog_surface(&dialog);
        if (!surface)
            break;

        ink = SDL_MapRGB(surface->format, 25, 25, 25);
        paper = SDL_MapRGB(surface->format, 250, 250, 250);
        highlight = SDL_MapRGB(surface->format, 190, 215, 250);
        SDL_FillRect(surface, NULL, SDL_MapRGB(surface->format, 225, 225, 225));
        SDL_SetClipRect(surface, &clip);
        if (message)
            stcc_dialog_text(surface, 24, 24, message, ink, 1);
        SDL_SetClipRect(surface, NULL);
        for (unsigned i = first; i < count && i < first + VISIBLE; ++i) {
            SDL_Rect row = {24, TOP + (int)(i - first) * ROW, 752, ROW - 4};
            SDL_FillRect(surface, &row, i == focus ? highlight : paper);
            SDL_SetClipRect(surface, &row);
            stcc_dialog_text(surface, row.x + 12, row.y + 9, labels[i], ink, 2);
            SDL_SetClipRect(surface, NULL);
        }
        stcc_dialog_text(
            surface, 24, 610, "Arrows / Tab: select    Enter: confirm    Escape: cancel", ink, 1);
        if (!dialog_event(&dialog, &event))
            break;

        if (event.type == SDL_MOUSEBUTTONDOWN && event.button.windowID == dialog.id) {
            if (event.button.x >= 24 && event.button.x < 776 && event.button.y >= TOP) {
                unsigned row = (unsigned)(event.button.y - TOP) / ROW;
                if (row < VISIBLE && first + row < count &&
                    (event.button.y - TOP) % ROW < ROW - 4) {
                    chosen = (int)(first + row);
                    break;
                }
            }
        } else if (event.type == SDL_KEYDOWN && event.key.windowID == dialog.id) {
            SDL_Keycode key = event.key.keysym.sym;
            if (key == SDLK_ESCAPE)
                break;
            else if (key == SDLK_RETURN || key == SDLK_KP_ENTER) {
                chosen = (int)focus;
                break;
            } else if (key == SDLK_UP || key == SDLK_LEFT ||
                       (key == SDLK_TAB && (event.key.keysym.mod & KMOD_SHIFT)))
                focus = focus ? focus - 1 : count - 1;
            else if (key == SDLK_DOWN || key == SDLK_RIGHT || key == SDLK_TAB)
                focus = (focus + 1) % count;
            else if (key == SDLK_HOME)
                focus = 0;
            else if (key == SDLK_END)
                focus = count - 1;
            else if (key >= SDLK_1 && key <= SDLK_9) {
                unsigned number = (unsigned)(key - SDLK_1);
                if (number < count && labels[number][0] == '1' + (int)number &&
                    labels[number][1] == 0) {
                    chosen = (int)number;
                    break;
                }
            }
        }
    }
    return close_dialog(&dialog) ? chosen : -1;
}

enum {
    FILE_PATH_CAPACITY = 4096
};

typedef struct PathEntry {
    char *text;
    size_t length;
    bool selected;
} PathEntry;

static void enter_path(PathEntry *path, const char *input) {
    size_t at = path->selected ? 0 : path->length;
    size_t bytes = strcspn(input, "\r\n");
    if (bytes >= FILE_PATH_CAPACITY - at)
        return;
    memcpy(path->text + at, input, bytes);
    path->length = at + bytes;
    path->text[path->length] = '\0';
    path->selected = false;
}

static void delete_character(PathEntry *path) {
    if (path->selected)
        path->length = 0;
    else if (path->length) {
        /* Remove an entire UTF-8 character, including continuation bytes. */
        do {
            --path->length;
        } while (path->length && ((unsigned char)path->text[path->length] & 0xc0) == 0x80);
    }
    path->text[path->length] = '\0';
    path->selected = false;
}

int stcc_platform_save_file(const char *title, const char *initial, char **selected) {
    ModalDialog dialog;
    SDL_Rect field = {20, 90, 760, 290}, save = {440, 420, 140, 40}, cancel = {620, 420, 140, 40};
    *selected = NULL;

    PathEntry path = {.length = strlen(initial)};
    if (path.length >= FILE_PATH_CAPACITY) {
        snprintf(stcc_sdl.failure, sizeof stcc_sdl.failure, "File path too long");
        return -1;
    }
    path.text = malloc(FILE_PATH_CAPACITY);
    if (!path.text) {
        snprintf(stcc_sdl.failure, sizeof stcc_sdl.failure, "File path allocation failed");
        return -1;
    }
    memcpy(path.text, initial, path.length + 1);

    bool was_text = SDL_IsTextInputActive();
    if (!open_dialog(&dialog, title, 800, 480)) {
        free(path.text);
        return -1;
    }
    SDL_StartTextInput();

    bool accepted = false;
    for (;;) {
        SDL_Surface *surface = dialog_surface(&dialog);
        if (!surface)
            break;

        uint32_t ink = SDL_MapRGB(surface->format, 25, 25, 25);
        uint32_t paper = SDL_MapRGB(surface->format, 250, 250, 250);
        SDL_FillRect(surface, NULL, SDL_MapRGB(surface->format, 225, 225, 225));
        SDL_FillRect(
            surface, &field, path.selected ? SDL_MapRGB(surface->format, 190, 215, 250) : paper);
        stcc_dialog_text(surface, 20, 24, title, ink, 2);
        stcc_dialog_text(surface, 20, 54, "File path (Enter to save, Escape to cancel)", ink, 2);
        stcc_dialog_text(surface, 30, 106, path.text, ink, 2);
        SDL_FillRect(surface, &save, paper);
        SDL_FillRect(surface, &cancel, paper);
        stcc_dialog_text(surface,
                         478,
                         432,
                         "Save",
                         path.length ? ink : SDL_MapRGB(surface->format, 150, 150, 150),
                         2);
        stcc_dialog_text(surface, 654, 432, "Cancel", ink, 2);

        SDL_Event event;
        if (!dialog_event(&dialog, &event))
            break;
        if (event.type == SDL_MOUSEBUTTONDOWN && event.button.windowID == dialog.id) {
            SDL_Point point = {event.button.x, event.button.y};
            if (SDL_PointInRect(&point, &cancel))
                break;
            if (path.length && SDL_PointInRect(&point, &save)) {
                accepted = true;
                break;
            }
        } else if (event.type == SDL_TEXTINPUT && event.text.windowID == dialog.id) {
            enter_path(&path, event.text.text);
        } else if (event.type == SDL_KEYDOWN && event.key.windowID == dialog.id) {
            SDL_Keycode key = event.key.keysym.sym;
            bool shortcut = event.key.keysym.mod & (KMOD_CTRL | KMOD_GUI);
            if (key == SDLK_ESCAPE)
                break;
            if (path.length && (key == SDLK_RETURN || key == SDLK_KP_ENTER)) {
                accepted = true;
                break;
            }
            if (key == SDLK_a && shortcut)
                path.selected = true;
            else if (key == SDLK_BACKSPACE || key == SDLK_DELETE)
                delete_character(&path);
            else if (key == SDLK_v && shortcut) {
                char *clip = SDL_GetClipboardText();
                if (clip) {
                    enter_path(&path, clip);
                    SDL_free(clip);
                }
            }
        }
    }

    if (!was_text)
        SDL_StopTextInput();
    bool ok = close_dialog(&dialog);
    if (accepted && ok)
        *selected = path.text;
    else
        free(path.text);
    return ok ? accepted : -1;
}

int stcc_platform_show_options(const char *title, const char *heading, StccOptionForm *form) {
    ModalDialog dialog;
    SDL_Event event;
    const StccOptionField *fields = form->fields;
    unsigned count = form->count, row = 0, i;

    enum {
        ROWS,
        ACCEPT,
        CANCEL
    } focus = ROWS;

    bool accepted = false;
    int height = count > 8 ? (int)count * 40 + 140 : 480;
    SDL_Rect accept = {420, height - 60, 150, 40}, cancel = {620, height - 60, 150, 40};

    if (!open_dialog(&dialog, title, 800, height))
        return -1;

    for (;;) {
        uint32_t ink, paper, highlight;
        SDL_Surface *surface = dialog_surface(&dialog);
        if (!surface)
            break;

        ink = SDL_MapRGB(surface->format, 25, 25, 25);
        paper = SDL_MapRGB(surface->format, 250, 250, 250);
        highlight = SDL_MapRGB(surface->format, 190, 215, 250);
        SDL_FillRect(surface, NULL, SDL_MapRGB(surface->format, 225, 225, 225));
        stcc_dialog_text(surface, 24, 16, title, ink, 2);
        if (heading)
            stcc_dialog_text(surface, 24, 46, heading, ink, 1);
        for (i = 0; i < count; ++i) {
            SDL_Rect area = {24, 72 + (int)i * 40, 752, 34};
            SDL_FillRect(surface, &area, focus == ROWS && row == i ? highlight : paper);
            stcc_dialog_text(surface, 34, 82 + (int)i * 40, fields[i].label, ink, 2);
            stcc_dialog_text(
                surface, 440, 82 + (int)i * 40, fields[i].choices[form->values[i]], ink, 2);
        }
        SDL_FillRect(surface, &accept, focus == ACCEPT ? highlight : paper);
        SDL_FillRect(surface, &cancel, focus == CANCEL ? highlight : paper);
        stcc_dialog_text(surface, 432, accept.y + 12, "OK", ink, 2);
        stcc_dialog_text(surface, 632, cancel.y + 12, "Cancel", ink, 2);
        if (!dialog_event(&dialog, &event))
            break;
        if (event.type == SDL_MOUSEBUTTONDOWN && event.button.windowID == dialog.id &&
            event.button.button == SDL_BUTTON_LEFT) {
            SDL_Point point = {event.button.x, event.button.y};
            if (SDL_PointInRect(&point, &accept)) {
                accepted = true;
                break;
            }
            if (SDL_PointInRect(&point, &cancel))
                break;

            for (i = 0; i < count; ++i) {
                SDL_Rect area = {24, 72 + (int)i * 40, 752, 34};
                if (SDL_PointInRect(&point, &area)) {
                    row = i;
                    focus = ROWS;
                    stcc_change_option(form, row, false);
                    break;
                }
            }
        } else if (event.type == SDL_KEYDOWN && event.key.windowID == dialog.id) {
            SDL_Keycode key = event.key.keysym.sym;
            if (key == SDLK_ESCAPE)
                break;
            if (key == SDLK_TAB)
                focus = (focus + ((event.key.keysym.mod & KMOD_SHIFT) ? 2 : 1)) % 3;
            else if (key == SDLK_RETURN || key == SDLK_KP_ENTER ||
                     (key == SDLK_SPACE && focus != ROWS)) {
                accepted = focus != CANCEL;
                break;
            } else if (focus == ROWS) {
                if (key == SDLK_UP)
                    row = row ? row - 1 : count - 1;
                else if (key == SDLK_DOWN)
                    row = (row + 1) % count;
                else if (key == SDLK_LEFT || key == SDLK_RIGHT || key == SDLK_SPACE)
                    stcc_change_option(form, row, key == SDLK_LEFT);
            }
        }
    }
    return close_dialog(&dialog) ? accepted : -1;
}

StccCommand
stcc_platform_command_menu(const StccPlatformMenuItem *items, unsigned count, StccMenuGroup group) {
    static const char *const headings[] = {"Game", "Settings", "Help", "Screen Mode"};
    ModalDialog dialog;
    SDL_Event event;
    unsigned rows[16], row = 0, n, i;
    StccCommand result = STCC_CMD_NONE;
    if (!stcc_sdl.window || group > STCC_MENU_HELP)
        return STCC_CMD_NONE;
    if (!open_dialog(&dialog, "Sega Touring Car Championship", 640, 540))
        return STCC_CMD_ERROR;

    for (;;) {
        uint32_t ink, paper, highlight, disabled;
        n = 0;
        for (i = 0; i < count && n < 16; ++i)
            if (items[i].group == group)
                rows[n++] = i;
        if (!n)
            break;
        if (row >= n)
            row = 0;
        SDL_Surface *surface = dialog_surface(&dialog);
        if (!surface)
            break;

        ink = SDL_MapRGB(surface->format, 20, 20, 20);
        paper = SDL_MapRGB(surface->format, 240, 240, 240);
        highlight = SDL_MapRGB(surface->format, 185, 212, 250);
        disabled = SDL_MapRGB(surface->format, 140, 140, 140);
        SDL_FillRect(surface, NULL, paper);
        for (i = 0; i < 3; ++i) {
            SDL_Rect tab = {16 + (int)i * 200, 12, 190, 36};
            SDL_FillRect(surface, &tab, i == group ? highlight : paper);
            stcc_dialog_text(surface, 28 + (int)i * 200, 22, headings[i], ink, 2);
        }
        if (group == STCC_MENU_SCREEN)
            stcc_dialog_text(surface, 24, 60, headings[group], ink, 2);
        for (i = 0; i < n; ++i) {
            const StccPlatformMenuItem *item = &items[rows[i]];
            SDL_Rect line = {16, 88 + (int)i * 34, 608, 32};
            if (i == row)
                SDL_FillRect(surface, &line, highlight);
            if (item->checked)
                stcc_dialog_text(surface, 26, line.y + 8, "*", ink, 2);
            stcc_dialog_text(
                surface, 48, line.y + 8, item->label, item->enabled ? ink : disabled, 2);
        }
        stcc_dialog_text(
            surface, 24, 508, "Escape: close    Arrow keys: select    Enter: open", ink, 1);
        if (!dialog_event(&dialog, &event))
            break;

        bool activate = false;
        if (event.type == SDL_MOUSEBUTTONDOWN && event.button.windowID == dialog.id &&
            event.button.button == SDL_BUTTON_LEFT) {
            int x = event.button.x, y = event.button.y;
            if (y >= 12 && y < 48 && x >= 16 && x < 616) {
                group = (unsigned)(x - 16) / 200;
                row = 0;
            } else if (y >= 88 && y < 88 + (int)n * 34) {
                row = (unsigned)(y - 88) / 34;
                activate = true;
            }
        } else if (event.type == SDL_KEYDOWN && event.key.windowID == dialog.id) {
            SDL_Keycode key = event.key.keysym.sym;
            if (key == SDLK_ESCAPE) {
                if (group != STCC_MENU_SCREEN)
                    break;
                group = STCC_MENU_SETTINGS;
                row = 0;
            } else if (key == SDLK_LEFT || key == SDLK_RIGHT) {
                group = group == STCC_MENU_SCREEN ? STCC_MENU_SETTINGS
                                                  : (group + (key == SDLK_LEFT ? 2 : 1)) % 3;
                row = 0;
            } else if (key == SDLK_UP)
                row = row ? row - 1 : n - 1;
            else if (key == SDLK_DOWN)
                row = (row + 1) % n;
            else if (key == SDLK_RETURN || key == SDLK_KP_ENTER || key == SDLK_SPACE)
                activate = true;
        }

        if (activate) {
            const StccPlatformMenuItem *item = &items[rows[row]];
            if (!item->enabled)
                continue;
            if (item->command == STCC_CMD_SCREEN_MENU) {
                group = STCC_MENU_SCREEN;
                row = 0;
            } else {
                result = item->command;
                break;
            }
        }
    }
    return close_dialog(&dialog) ? result : STCC_CMD_ERROR;
}
