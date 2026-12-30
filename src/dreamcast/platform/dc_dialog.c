#include "game/option_form.h"
#include "dreamcast/gfx/vram_heap.h"
/* Controller-driven Dreamcast replacements for the PC modal dialogs.
 * Dialogs are native PVR scenes backed by one transient 512x256 RGB565 UI
 * texture. */
#include "game/hardware_renderer.h"
#include "game/platform.h"
#include "dc_platform.h"

#include <dc/biosfont.h>
#include <dc/maple.h>
#include <dc/maple/controller.h>
#include <dc/pvr.h>
#include <kos/thread.h>

#include <dirent.h>
#include <malloc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    UI_WIDTH = 512,
    UI_HEIGHT = 256,
    UI_BYTES = UI_WIDTH * UI_HEIGHT * 2,
    VISIBLE_ROWS = 7,
};

enum DialogAction {
    ACTION_NONE,
    ACTION_UP,
    ACTION_DOWN,
    ACTION_LEFT,
    ACTION_RIGHT,
    ACTION_ACCEPT,
    ACTION_CANCEL,
};

typedef struct DialogSurface {
    uint16_t *pixels;
    pvr_ptr_t texture;
    uint32_t previous_buttons;
} DialogSurface;

static uint16_t rgb565(unsigned red, unsigned green, unsigned blue) {
    return (uint16_t)(((red >> 3) << 11) | ((green >> 2) << 5) | (blue >> 3));
}

static void fill_rect(DialogSurface *surface,
                      unsigned x,
                      unsigned y,
                      unsigned width,
                      unsigned height,
                      uint16_t color) {
    unsigned row;
    unsigned column;

    if (x >= UI_WIDTH || y >= UI_HEIGHT)
        return;
    if (width > UI_WIDTH - x)
        width = UI_WIDTH - x;
    if (height > UI_HEIGHT - y)
        height = UI_HEIGHT - y;
    for (row = 0; row < height; ++row)
        for (column = 0; column < width; ++column)
            surface->pixels[(size_t)(y + row) * UI_WIDTH + x + column] = color;
}

static void
draw_text(DialogSurface *surface, unsigned x, unsigned y, const char *text, uint16_t color) {
    char line[43];
    size_t length;
    size_t index;

    if (!text || x >= UI_WIDTH || y + BFONT_HEIGHT > UI_HEIGHT)
        return;
    length = (UI_WIDTH - x) / BFONT_THIN_WIDTH;
    if (length >= sizeof line)
        length = sizeof line - 1;
    for (index = 0; index < length && text[index] && text[index] != '\n'; ++index) {
        unsigned char character = (unsigned char)text[index];

        line[index] = character >= 32 && character < 127 ? (char)character : '?';
    }
    line[index] = 0;
    bfont_draw_str_ex(
        surface->pixels + (size_t)y * UI_WIDTH + x, UI_WIDTH, color, 0, 16, false, line);
}

static unsigned draw_wrapped(DialogSurface *surface,
                             unsigned x,
                             unsigned y,
                             const char *text,
                             unsigned rows,
                             uint16_t color) {
    char line[39];
    const char *cursor = text ? text : "";
    unsigned row = 0;

    while (*cursor && row < rows) {
        size_t length = 0;
        size_t break_at = 0;

        while (cursor[length] && cursor[length] != '\n' && length < sizeof line - 1) {
            if (cursor[length] == ' ')
                break_at = length;
            ++length;
        }
        if (cursor[length] && cursor[length] != '\n' && break_at)
            length = break_at;
        memcpy(line, cursor, length);
        line[length] = 0;
        draw_text(surface, x, y + row * BFONT_HEIGHT, line, color);
        cursor += length;
        while (*cursor == ' ' || *cursor == '\n')
            ++cursor;
        ++row;
    }
    return row;
}

static int surface_open(DialogSurface *surface) {
    memset(surface, 0, sizeof *surface);
    surface->pixels = memalign(32, UI_BYTES);
    surface->texture = stcc_dc_allocate_dialog_texture(UI_BYTES);
    if (!surface->pixels || !surface->texture) {
        free(surface->pixels);
        if (surface->texture)
            stcc_dc_vram_free(surface->texture);
        stcc_dreamcast_platform_fail("Dreamcast dialog allocation failed");
        return 0;
    }
    bfont_set_encoding(BFONT_CODE_ISO8859_1);
    return 1;
}

static void surface_close(DialogSurface *surface) {
    pvr_wait_render_done();
    stcc_dc_vram_free(surface->texture);
    free(surface->pixels);
    memset(surface, 0, sizeof *surface);
}

static void present(DialogSurface *surface) {
    pvr_poly_cxt_t context;
    pvr_poly_hdr_t header;
    pvr_vertex_t vertex;

    pvr_wait_render_done();
    pvr_txr_load(surface->pixels, surface->texture, UI_BYTES);
    pvr_wait_ready();
    pvr_scene_begin();
    pvr_list_begin(PVR_LIST_OP_POLY);
    pvr_poly_cxt_txr(&context,
                     PVR_LIST_OP_POLY,
                     PVR_TXRFMT_RGB565 | PVR_TXRFMT_NONTWIDDLED,
                     UI_WIDTH,
                     UI_HEIGHT,
                     surface->texture,
                     PVR_FILTER_BILINEAR);
    context.gen.culling = PVR_CULLING_NONE;
    context.gen.fog_type = PVR_FOG_DISABLE;
    context.txr.env = PVR_TXRENV_REPLACE;
    context.depth.comparison = PVR_DEPTHCMP_ALWAYS;
    context.depth.write = PVR_DEPTHWRITE_DISABLE;
    pvr_poly_compile(&header, &context);
    pvr_prim(&header, sizeof header);
    vertex = (pvr_vertex_t){PVR_CMD_VERTEX, 0, 0, 1, 0, 0, UINT32_MAX, 0};
    pvr_prim(&vertex, sizeof vertex);
    vertex = (pvr_vertex_t){PVR_CMD_VERTEX, 640, 0, 1, 1, 0, UINT32_MAX, 0};
    pvr_prim(&vertex, sizeof vertex);
    vertex = (pvr_vertex_t){PVR_CMD_VERTEX, 0, 480, 1, 0, 1, UINT32_MAX, 0};
    pvr_prim(&vertex, sizeof vertex);
    vertex = (pvr_vertex_t){PVR_CMD_VERTEX_EOL, 640, 480, 1, 1, 1, UINT32_MAX, 0};
    pvr_prim(&vertex, sizeof vertex);
    pvr_list_finish();
    pvr_scene_finish();
}

static uint32_t controller_buttons(void) {
    maple_device_t *device = maple_enum_type(0, MAPLE_FUNC_CONTROLLER);
    const cont_state_t *state = device ? maple_dev_status(device) : NULL;

    return state ? state->buttons : 0;
}

static enum DialogAction wait_action(DialogSurface *surface) {
    const uint32_t relevant = CONT_DPAD_UP | CONT_DPAD_DOWN | CONT_DPAD_LEFT | CONT_DPAD_RIGHT |
                              CONT_A | CONT_B | CONT_START;

    for (;;) {
        uint32_t buttons;
        uint32_t pressed;

        if (!maple_enum_type(0, MAPLE_FUNC_CONTROLLER)) {
            stcc_dreamcast_platform_fail("Dreamcast dialog requires a controller in port A");
            return ACTION_CANCEL;
        }
        buttons = controller_buttons() & relevant;
        pressed = buttons & ~surface->previous_buttons;
        surface->previous_buttons = buttons;
        if (pressed & CONT_DPAD_UP)
            return ACTION_UP;
        if (pressed & CONT_DPAD_DOWN)
            return ACTION_DOWN;
        if (pressed & CONT_DPAD_LEFT)
            return ACTION_LEFT;
        if (pressed & CONT_DPAD_RIGHT)
            return ACTION_RIGHT;
        if (pressed & (CONT_A | CONT_START))
            return ACTION_ACCEPT;
        if (pressed & CONT_B)
            return ACTION_CANCEL;
        thd_sleep(16);
    }
}

static void draw_dialog(DialogSurface *surface,
                        const char *title,
                        const char *message,
                        const char *const *labels,
                        unsigned count,
                        unsigned selected) {
    const uint16_t background = rgb565(8, 20, 48);
    const uint16_t panel = rgb565(18, 48, 88);
    const uint16_t highlight = rgb565(32, 104, 160);
    const uint16_t white = rgb565(240, 244, 255);
    const uint16_t yellow = rgb565(255, 220, 64);
    unsigned first = selected >= VISIBLE_ROWS ? selected - VISIBLE_ROWS + 1 : 0;
    unsigned row;
    unsigned message_rows;

    fill_rect(surface, 0, 0, UI_WIDTH, UI_HEIGHT, background);
    fill_rect(surface, 12, 8, UI_WIDTH - 24, 34, panel);
    draw_text(surface, 22, 13, title ? title : "SEGA TOURING CAR", yellow);
    message_rows = draw_wrapped(surface, 22, 48, message, 2, white);
    for (row = first; row < count && row < first + VISIBLE_ROWS; ++row) {
        unsigned y = 54 + message_rows * BFONT_HEIGHT + (row - first) * 24;

        fill_rect(surface, 18, y, UI_WIDTH - 36, 23, row == selected ? highlight : panel);
        draw_text(surface, 28, y, labels[row], row == selected ? yellow : white);
    }
    draw_text(surface, 22, 232, "D-PAD: SELECT    A: OK    B: CANCEL", white);
}

int stcc_platform_choice(const char *title,
                         const char *message,
                         const char *const *labels,
                         unsigned count,
                         int accept,
                         int cancel) {
    DialogSurface surface;
    unsigned selected;

    if (!labels || !count || accept < 0 || (unsigned)accept >= count || cancel < 0 ||
        (unsigned)cancel >= count) {
        stcc_dreamcast_platform_fail("Dreamcast choice input is invalid");
        return -1;
    }
    if (!surface_open(&surface))
        return -1;
    (void)stcc_hardware_renderer_present_scene();
    surface.previous_buttons = controller_buttons();
    selected = (unsigned)accept;
    for (;;) {
        enum DialogAction action;

        draw_dialog(&surface, title, message, labels, count, selected);
        present(&surface);
        action = wait_action(&surface);
        if (action == ACTION_UP)
            selected = selected ? selected - 1 : count - 1;
        else if (action == ACTION_DOWN)
            selected = (selected + 1) % count;
        else if (action == ACTION_ACCEPT)
            break;
        else if (action == ACTION_CANCEL) {
            selected = (unsigned)cancel;
            break;
        }
    }
    surface_close(&surface);
    return (int)selected;
}

bool stcc_platform_message(StccMessage message) {
    static const char *const labels[] = {"OK"};
    return stcc_platform_choice(message.title, message.text, labels, 1, 0, 0) >= 0;
}

int stcc_platform_show_options(const char *title, const char *heading, StccOptionForm *form) {
    DialogSurface surface;
    const StccOptionField *fields = form->fields;
    unsigned count = form->count;
    unsigned row = 0;
    unsigned index;

    if (!surface_open(&surface))
        return -1;
    (void)stcc_hardware_renderer_present_scene();
    surface.previous_buttons = controller_buttons();
    for (;;) {
        const uint16_t background = rgb565(8, 20, 48);
        const uint16_t panel = rgb565(18, 48, 88);
        const uint16_t highlight = rgb565(32, 104, 160);
        const uint16_t white = rgb565(240, 244, 255);
        const uint16_t yellow = rgb565(255, 220, 64);
        unsigned first = row >= VISIBLE_ROWS ? row - VISIBLE_ROWS + 1 : 0;
        enum DialogAction action;

        fill_rect(&surface, 0, 0, UI_WIDTH, UI_HEIGHT, background);
        fill_rect(&surface, 12, 8, UI_WIDTH - 24, 34, panel);
        draw_text(&surface, 22, 13, title, yellow);
        if (heading)
            draw_text(&surface, 22, 40, heading, white);
        for (index = first; index < count && index < first + VISIBLE_ROWS; ++index) {
            char line[96];
            unsigned y = 58 + (index - first) * 24;

            snprintf(line,
                     sizeof line,
                     "%s: %s",
                     fields[index].label,
                     fields[index].choices[form->values[index]]);
            fill_rect(&surface, 18, y, UI_WIDTH - 36, 23, index == row ? highlight : panel);
            draw_text(&surface, 28, y, line, index == row ? yellow : white);
        }
        draw_text(&surface, 18, 232, "LEFT/RIGHT: CHANGE  A: OK  B: CANCEL", white);
        present(&surface);
        action = wait_action(&surface);
        if (action == ACTION_UP)
            row = row ? row - 1 : count - 1;
        else if (action == ACTION_DOWN)
            row = (row + 1) % count;
        else if (action == ACTION_LEFT || action == ACTION_RIGHT) {
            stcc_change_option(form, row, action == ACTION_LEFT);
        } else if (action == ACTION_ACCEPT) {
            surface_close(&surface);
            return 1;
        } else if (action == ACTION_CANCEL) {
            surface_close(&surface);
            return 0;
        }
    }
}

StccCommand
stcc_platform_command_menu(const StccPlatformMenuItem *items, unsigned count, StccMenuGroup group) {
    const char *labels[17];
    StccCommand commands[16];
    unsigned index;
    unsigned used = 0;
    int selected;

    for (index = 0; items && index < count && used < 16; ++index)
        if (items[index].group == group && items[index].enabled) {
            labels[used] = items[index].label;
            commands[used++] = items[index].command;
        }
    if (!used)
        return 0;
    labels[used] = "Cancel";
    selected =
        stcc_platform_choice("SEGA Touring Car Championship", NULL, labels, used + 1, 0, used);
    if (selected < 0)
        return STCC_CMD_ERROR;
    return (unsigned)selected < used ? commands[selected] : STCC_CMD_NONE;
}

static int suffix_equal(const char *name, const char *suffix) {
    size_t name_bytes = strlen(name);
    size_t suffix_bytes = strlen(suffix);
    size_t index;

    if (suffix_bytes > name_bytes)
        return 0;
    name += name_bytes - suffix_bytes;
    for (index = 0; index < suffix_bytes; ++index) {
        unsigned char a = (unsigned char)name[index];
        unsigned char b = (unsigned char)suffix[index];

        if (a >= 'A' && a <= 'Z')
            a = (unsigned char)(a - 'A' + 'a');
        if (b >= 'A' && b <= 'Z')
            b = (unsigned char)(b - 'A' + 'a');
        if (a != b)
            return 0;
    }
    return 1;
}

int stcc_platform_choose_file(const char *title,
                              const char *initial,
                              const char *extension,
                              char **selected) {
    char *directory;
    DIR *stream;
    struct dirent *entry;
    char *names[64];
    const char *labels[65];
    unsigned count = 0;
    unsigned index;
    int choice;

    if (!selected) {
        stcc_dreamcast_platform_fail("Dreamcast file selection output is invalid");
        return -1;
    }
    *selected = NULL;
    directory = stcc_platform_absolute_path(initial ? initial : "/ram");
    stream = directory ? opendir(directory) : NULL;
    if (!stream) {
        free(directory);
        stcc_dreamcast_platform_fail("Dreamcast file selection directory is unavailable");
        return -1;
    }
    while ((entry = readdir(stream)) && count < 64) {
        size_t bytes;

        if (entry->d_name[0] == '.' || (extension && !suffix_equal(entry->d_name, extension)))
            continue;
        bytes = strlen(entry->d_name) + 1;
        names[count] = malloc(bytes);
        if (!names[count])
            break;
        memcpy(names[count], entry->d_name, bytes);
        labels[count] = names[count];
        ++count;
    }
    closedir(stream);
    labels[count] = "Cancel";
    choice = stcc_platform_choice(title, directory, labels, count + 1, 0, count);
    if (choice >= 0 && (unsigned)choice < count) {
        size_t bytes = strlen(directory) + strlen(names[choice]) + 2;

        *selected = malloc(bytes);
        if (*selected)
            snprintf(*selected, bytes, "%s/%s", directory, names[choice]);
        else
            choice = -1;
    }
    for (index = 0; index < count; ++index)
        free(names[index]);
    free(directory);
    if (choice < 0) {
        stcc_dreamcast_platform_fail("Dreamcast file selection allocation failed");
        return -1;
    }
    return (unsigned)choice < count;
}

int stcc_platform_save_file(const char *title, const char *initial, char **selected) {
    static const char *const labels[] = {"Save", "Cancel"};
    const char *name;
    size_t bytes;
    int choice;

    if (!selected || !initial) {
        stcc_dreamcast_platform_fail("Dreamcast save-file input is invalid");
        return -1;
    }
    *selected = NULL;
    name = strrchr(initial, '/');
    if (!name)
        name = strrchr(initial, '\\');
    name = name ? name + 1 : initial;
    choice = stcc_platform_choice(title, name, labels, 2, 0, 1);
    if (choice != 0)
        return choice < 0 ? -1 : 0;
    bytes = strlen(name) + sizeof "/ram/";
    *selected = malloc(bytes);
    if (!*selected) {
        stcc_dreamcast_platform_fail("Dreamcast save-file allocation failed");
        return -1;
    }
    snprintf(*selected, bytes, "/ram/%s", name);
    return 1;
}
