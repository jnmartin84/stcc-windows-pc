#include "fixed_point.h"
#include "selection_assets.h"
#include "installation.h"
#include "race_options.h"
#include <time.h>
#include <string.h>
#include "timer.h"
#include "image_present.h"
#include "session_control.h"
#include "menu.h"
#include "sound_events.h"
#include "render.h"
#include "player_input.h"
#include "menu_lifecycle.h"
#include "saved_car.h"
#include "game_error.h"
#include "platform.h"
#include "title.h"
#include "title_assets.h"
#include "menu_assets.h"
#include "image_queue.h"
#include "race_records.h"
#include "title_lifecycle.h"
#include <stddef.h>

StccMenuControls stcc_menu;

void stcc_initialize_menu(void) {
    /* Network play stays hidden at PC Side row 6. */
    stcc_menu = (StccMenuControls){
        .page = STCC_PAGE_BOOT,
        .mode_available = {{1, 0, 0, 1}, {1, 1, 1, 1, 1, 1, 0, 0}},
    };
}

static void sample_menu_input(void) {
    const uint32_t now = stcc_elapsed_ms();
    for (unsigned player = 0; player < 2; ++player)
        stcc_repeat_menu_keys(&stcc_menu.repeat, player, now, 200);

    /* Page Down and Page Up supplement the first pad after the repeat step. */
    if (stcc_sample_key(STCC_KEY_PAGE_DOWN).held)
        stcc_player_inputs[0].held |= STCC_MENU_PAGE_DOWN;
    if (stcc_sample_key(STCC_KEY_PAGE_UP).held)
        stcc_player_inputs[0].held |= STCC_MENU_PAGE_UP;
}

static void start_mode_menu(void) {
    stcc_refresh_mode_unlocks();
    stcc_set_presentation(true);
    if (stcc_menu.challenge_unlocked == 1)
        stcc_menu.mode_available[STCC_SIDE_PC][7] = 1;
    stcc_menu.challenge_override = 0;
    memset(stcc_session.pair_wins, 0, sizeof stcc_session.pair_wins);
    stcc_menu.title_shade = 0;
    stcc_load_mode_menu();
    stcc_set_presentation(true);
    stcc_session.interactive = false;
    stcc_menu.page = STCC_PAGE_MODE_INPUT;
}

/* The paired row remains visible even when only one input is connected.
 * It becomes selectable after the second progression milestone as well. */
static int can_pair(void) {
    return (!stcc_player_inputs[0].unavailable && !stcc_player_inputs[1].unavailable) ||
           stcc_progression.pc_progress >= 2;
}

static StccMenuPage mode_page(StccGameSide side, unsigned choice) {
    if (side == STCC_SIDE_ARCADE)
        return choice == 3 ? STCC_PAGE_RECORDS_START : STCC_PAGE_START_GAME;

    switch (choice) {
    case 4:
        return STCC_PAGE_GARAGE_START;
    case 5:
        return STCC_PAGE_RECORDS_START;
    case 6:
        return STCC_PAGE_NETWORK_DISABLED;
    default:
        return STCC_PAGE_START_GAME;
    }
}

static int select_challenge(void) {
    int level = (int8_t)stcc_menu.unlock_level;
    uint16_t held = stcc_player_inputs[0].held;
    if (level >= 1 && (held & 0x40))
        stcc_menu.challenge_override = 1;
    else if (level >= 2 && (held & 0x20))
        stcc_menu.challenge_override = 2;
    else if (level >= 3 && (held & 0x10))
        stcc_menu.challenge_override = 3;
    else
        return stcc_menu.calendar_mode != 0;
    return 1;
}

static void confirm_mode(StccGameSide side, unsigned choice) {
    int paired = side == STCC_SIDE_PC && choice == 3;
    if (paired && !can_pair())
        return;
    stcc_release_mode_menu();

    if (side == STCC_SIDE_PC && choice == 7 && stcc_menu.challenge_unlocked == 1 &&
        !select_challenge())
        return;

    stcc_trigger_sound(99);
    stcc_wait_menu_ticks(30);
    stcc_set_presentation(false);
    stcc_session.paired_active = paired;
    stcc_menu.page = mode_page(side, choice);
    stcc_show_loading_strip();
}

static void update_mode_menu(void) {
    StccGameSide side = stcc_active_side();
    unsigned count = side == STCC_SIDE_PC ? 8 : 4;
    unsigned selected = stcc_menu.mode_choice[side];
    const uint8_t *available = stcc_menu.mode_available[side];
    if (selected >= count)
        stcc_fatal("Invalid menu choice");

    /* Each entry names the highlighted sprite. Its neighbor is the dimmed version. */
    static const uint8_t mode_images[2][8] = {{4, 8, 12, 18}, {4, 6, 20, 22, 2, 18, 14, 10}};
    int y = 72;
    for (unsigned row = 0; row < count; ++row) {
        if (!available[row])
            continue;
        stcc_queue_image(mode_images[side][row] + (row != selected), 56, y);
        y += 40;
    }

    uint16_t pressed = stcc_player_inputs[0].pressed;
    if (pressed & STCC_MENU_CONFIRM) {
        confirm_mode(side, selected);
        return;
    }

    if (pressed & STCC_MENU_CANCEL) {
        stcc_release_mode_menu();
        stcc_trigger_sound(98);
        stcc_wait_menu_ticks(20);
        stcc_load_title_sheet();
        stcc_menu.page = STCC_PAGE_TITLE_START;
        return;
    }

    uint16_t keys = stcc_menu.repeat.keys[0];
    if (!(keys & (STCC_MENU_DOWN | STCC_MENU_UP)))
        return;

    stcc_trigger_sound(97);
    unsigned step = keys & STCC_MENU_DOWN ? 1 : count - 1;
    for (unsigned attempts = 0; attempts < count; ++attempts) {
        selected = (selected + step) % count;
        if (available[selected] && !(side == STCC_SIDE_PC && selected == 3 && !can_pair())) {
            stcc_menu.mode_choice[side] = (uint8_t)selected;
            return;
        }
    }
    stcc_fatal("Menu has no selectable mode");
}

static StccGameMode challenge_mode(void) {
    if (stcc_menu.challenge_unlocked == 1 && stcc_menu.challenge_override)
        return (StccGameMode)(STCC_MODE_MIRROR_CHALLENGE + stcc_menu.challenge_override - 1);

    unsigned event = stcc_menu.calendar_mode;
    unsigned index = event == 1 ? 0 : event == 2 ? 1 : 2;
    stcc_record_challenge_entry(index);
    return (StccGameMode)(STCC_MODE_MIRROR_CHALLENGE + index);
}

/* Calendar challenges use the local standard offset, independent of daylight saving time. */
static int32_t standard_time_zone(void) {
    time_t now = time(NULL), standard;
    struct tm utc, *current = gmtime(&now);
    int32_t bias;
    if (!current)
        return INT32_MIN;
    utc = *current;
    utc.tm_isdst = 0;
    standard = mktime(&utc);
    if (standard == (time_t)-1)
        return INT32_MIN;
    bias = (int32_t)(difftime(standard, now) / 60.0);
    return 11 - bias / 60;
}

static void start_selected_mode(void) {
    if (stcc_session.return_to_menu) {
        stcc_session.return_to_menu = false;
        stcc_menu.page = STCC_PAGE_MODE_START;
        return;
    }

    StccGameSide side = stcc_active_side();
    unsigned selected = stcc_menu.mode_choice[side];
    stcc_session.race_modifier = side == STCC_SIDE_ARCADE && selected == 1;
    stcc_set_presentation(false);
    if (side == STCC_SIDE_ARCADE)
        stcc_options.game_mode = selected == 2 ? STCC_MODE_GRAND_PRIX : STCC_MODE_CHAMPIONSHIP;
    else {
        switch (selected) {
        case 1:
            stcc_options.game_mode = STCC_MODE_EXHIBITION;
            break;
        case 2:
            stcc_options.game_mode = STCC_MODE_TIME_TRIAL;
            break;
        case 3:
            stcc_options.game_mode = STCC_MODE_PAIRED;
            break;
        case 7:
            stcc_options.game_mode = challenge_mode();
            break;
        case 6:
            stcc_fatal("Network menu is disabled in this build");
        default:
            stcc_options.game_mode = STCC_MODE_CHAMPIONSHIP;
            break;
        }
    }

    stcc_session.phase = STCC_SESSION_BEGIN;
    stcc_session.scene = STCC_SCENE_RACE;
}

static uint8_t packed_decimal(unsigned number) {
    return (uint8_t)((number / 10u << 4) | (number % 10u));
}

static uint8_t date_component(const uint8_t *digits) {
    return (uint8_t)((digits[0] - '0') * 10 + digits[1] - '0');
}

StccMenuDate stcc_menu_date(void) {
    time_t now = time(NULL);
    struct tm *local = localtime(&now);
    if (!local)
        stcc_fatal("Calendar local time query failed");

    unsigned year = local->tm_year + 1900;
    StccMenuDate date = {packed_decimal(year / 100),
                         packed_decimal(year % 100),
                         (uint8_t)(local->tm_mon + 1),
                         packed_decimal(local->tm_mday),
                         packed_decimal(local->tm_hour),
                         packed_decimal(local->tm_min)};

    /* A command-line date override leaves the local time of day intact. */
    const uint8_t *name = stcc_menu.date_name;
    if (name[0]) {
        date.century = packed_decimal(date_component(name));
        date.year = packed_decimal(date_component(name + 2));
        date.month = date_component(name + 4);
        date.day = packed_decimal(date_component(name + 6));
    }
    return date;
}

static void prepare_calendar(int after_countdown) {
    StccMenuDate now = stcc_menu_date();
    uint32_t date = ((uint32_t)now.century << 24) | ((uint32_t)now.year << 16) |
                    ((uint32_t)(now.month & 15) << 8) | now.day;
    /* Preserve the game's +20 hours and its special March/April rollover. */
    int hour = (now.hour & 15) + 10 * (now.hour >> 4) + 20 - stcc_options.timezone % 24;
    uint8_t level = 0;
    uint32_t entries = stcc_progression.challenge_entries[2];
    if (hour < 0) {
        hour += 24;
        date = date == 0x19980401 ? 0x19980331 : date - 1;
    } else if (hour > 23) {
        hour -= 24;
        ++date;
    }
    if (date < 0x19980402 || (date == 0x19980402 && hour < 9)) {
        stcc_menu.page = STCC_PAGE_EVENT_START;
        if (!memcmp(stcc_menu.date_name, "19971225", 9)) {
            stcc_menu.calendar_selection = 4;
            stcc_menu.calendar_mode = 1;
        } else if (!memcmp(stcc_menu.date_name, "19980214", 9)) {
            stcc_menu.calendar_selection = 5;
            stcc_menu.calendar_mode = 2;
        } else if (date > 0x19980401 || (date == 0x19980401 && hour >= 9)) {
            if (stcc_i32(entries) < 1440) {
                stcc_menu.calendar_selection = 6;
                stcc_menu.calendar_mode = 3;
            }
        } else if (!stcc_run.title_returned && (date > 0x19980325 || after_countdown) &&
                   stcc_i32(entries) < 1440)
            stcc_menu.calendar_selection = 2;
        else
            stcc_menu.page = STCC_PAGE_TITLE_INIT;
    } else
        stcc_menu.page = STCC_PAGE_TITLE_INIT;
    if (date > 0x19980402 || (date == 0x19980402 && hour >= 9))
        level = 3;
    else if (date > 0x19980215 || (date == 0x19980215 && hour >= 0))
        level = 2;
    else if (date > 0x19970c26 || (date == 0x19970c26 && hour >= 12))
        level = 1;
    stcc_menu.unlock_level = level;
}

static void calendar_countdown(void) {
    uint32_t count = stcc_menu.title_countdown - 1;
    stcc_menu.title_countdown = count;
    if (stcc_i32(count) <= 0)
        prepare_calendar(1);
}

static void calendar_start(void) {
    int zone = stcc_options.timezone;
    unsigned page = stcc_menu.calendar_selection;
    switch (page) {
    case 0:
    case 4:
        stcc_load_calendar(page, zone < 8 ? 1 : 2, zone < 8 ? zone + 16 : zone - 8);
        break;
    case 1:
    case 5:
        stcc_load_calendar(page, zone < 20 ? 0 : 1, zone < 20 ? zone + 4 : zone - 20);
        break;
    case 2:
    case 6:
        stcc_load_calendar(zone < 11 ? page + 1 : page,
                           zone < 11 ? 3 : 4 - stcc_japanese,
                           zone < 11 ? zone + 13 : zone - 11);
        break;
    }
    stcc_set_presentation(true);
    stcc_menu.page = STCC_PAGE_EVENT_SHOW;
    stcc_menu.title_countdown = 0;
}

static void calendar_step(void) {
    uint32_t count = stcc_menu.title_countdown + 1;
    stcc_menu.title_countdown = count;
    if (stcc_i32(count) > 120 && stcc_player_inputs[0].pressed) {
        count = 1800;
        stcc_menu.title_countdown = count;
    }
    if (stcc_i32(count) >= 900) {
        stcc_trigger_sound(99);
        stcc_menu.title_countdown = 20;
        stcc_menu.page = STCC_PAGE_EVENT_RELEASE;
    }
}

static void calendar_release(void) {
    uint32_t count = stcc_menu.title_countdown - 1;
    stcc_menu.title_countdown = count;
    if (stcc_i32(count) <= 0) {
        stcc_release_calendar();
        stcc_set_presentation(false);
        stcc_menu.page = STCC_PAGE_TITLE_INIT;
    }
}

static void saved_car_return(void) {
    stcc_release_garage();
    stcc_menu.page = STCC_PAGE_MODE_START;
}

int stcc_update_menu(void) {
    stcc_menu.title_transition = 0;
    if (stcc_menu.page == STCC_PAGE_BOOT) {
        stcc_begin_menu_repeat(&stcc_menu.repeat);
        int32_t timezone = standard_time_zone();
        if (timezone == INT32_MIN)
            stcc_fatal("Cannot determine the standard time zone");
        stcc_options.timezone = (int8_t)timezone;
        prepare_calendar(0);
    } else {
        sample_menu_input();
    }

    switch (stcc_menu.page) {
    case STCC_PAGE_TITLE_INIT:
        stcc_initialize_title();
        break;
    case STCC_PAGE_ALTERNATE_START:
        stcc_begin_splash(false);
        break;
    case STCC_PAGE_ALTERNATE_SHOW:
        stcc_update_splash(false);
        break;
    case STCC_PAGE_TITLE_START:
        stcc_begin_title();
        break;
    case STCC_PAGE_TITLE_INPUT:
        stcc_title_input();
        break;
    case STCC_PAGE_PRIMARY_START:
        stcc_begin_splash(true);
        break;
    case STCC_PAGE_PRIMARY_SHOW:
        stcc_update_splash(true);
        break;
    case STCC_PAGE_MODE_START:
        start_mode_menu();
        break;
    case STCC_PAGE_MODE_INPUT:
        update_mode_menu();
        break;
    case STCC_PAGE_RECORDS_START:
        stcc_open_records();
        break;
    case STCC_PAGE_RECORDS_INPUT:
        stcc_update_records();
        break;
    case STCC_PAGE_GARAGE_START:
        stcc_open_garage();
        break;
    case STCC_PAGE_GARAGE_EDIT:
        stcc_update_garage_editor();
        break;
    case STCC_PAGE_GARAGE_EXIT:
        saved_car_return();
        break;
    case STCC_PAGE_START_GAME:
        start_selected_mode();
        break;
    case STCC_PAGE_EVENT_COUNTDOWN:
        calendar_countdown();
        break;
    case STCC_PAGE_EVENT_START:
        calendar_start();
        break;
    case STCC_PAGE_EVENT_SHOW:
        calendar_step();
        break;
    case STCC_PAGE_EVENT_RELEASE:
        calendar_release();
        break;
    case STCC_PAGE_NETWORK_DISABLED:
        stcc_fatal("Network menu is disabled in this build");
    default:
        stcc_fatal("Unknown menu page");
    }
    return stcc_menu.title_transition;
}
