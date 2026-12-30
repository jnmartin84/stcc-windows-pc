#include "option_form.h"
#include "replay.h"
#include "asset_path.h"
#include "application_commands.h"
#include "sound_test_data.h"
#include "frontend.h"
#include "game.h"
#include "display.h"
#include "game_settings.h"
#include "title_lifecycle.h"
#include "cd_player.h"
#include "race_options.h"
#include "race_result.h"
#include "replay_settings.h"
#include "replay_files.h"
#include "session_control.h"
#include "ghost_files.h"
#include "vehicle_learning.h"
#include "sound_events.h"
#include "sound_bank.h"
#include "control_settings.h"
#include "devices.h"
#include "keyboard.h"
#include "installation.h"
#include <stdlib.h>
#include <stdio.h>
#include "platform.h"
#include "game_error.h"

static bool command_enabled(StccCommand command) {
    switch (command) {
    case STCC_CMD_RESTART_RACE:
        return !stcc_frontend.title_active && stcc_display.racing;
    case STCC_CMD_RESTART_GAME:
    case STCC_CMD_ABOUT:
#ifndef STCC_DREAMCAST
    case STCC_CMD_HELP:
#endif
    case STCC_CMD_PAUSE:
    case STCC_CMD_DEVICES:
    case STCC_CMD_SETTINGS:
    case STCC_CMD_OPTIONS:
    case STCC_CMD_SOUND_TEST:
    case STCC_CMD_REPLAY_FILE:
        return true;
    case STCC_CMD_320_8:
    case STCC_CMD_640_8:
    case STCC_CMD_320_16:
    case STCC_CMD_640_16:
        return stcc_display_mode_available(command - STCC_CMD_640_16);
    case STCC_CMD_AI_FILE:
    case STCC_CMD_GHOST_FILE:
        return !stcc_display.racing || stcc_frontend.title_active;
    case STCC_CMD_RESUME:
        return stcc_display.menu_open;
    case STCC_CMD_EXIT:
    case STCC_CMD_SCREEN_MENU:
        return true;
    default:
        return 0;
    }
}

static void device_settings(void) {
    static const char *const kinds[] = {"Keyboard",
                                        "SideWinder Game Pad",
                                        "SideWinder 3D Pro Type",
                                        "Joystick",
                                        "Game Pad",
                                        "Steering Wheel(T2)",
                                        "Per4mer Racing Wheel"};
    const char *actions[] = {
        "Select Devices", "Player 1 Settings", "Player 2 Settings", "OK", "Cancel"};
    unsigned before[2] = {stcc_controls.player[0].kind, stcc_controls.player[1].kind};
    StccOptionField fields[] = {{"Player 1", kinds, 7, before[0]},
                                {"Player 2", kinds, 7, before[1]}};
    int action;
    unsigned player;
    for (;;) {
        action = stcc_platform_choice("Device Settings", "Game Device", actions, 5, 3, 4);
        if (action < 0)
            stcc_fatal(stcc_platform_error());
        if (action == 4 || action == 3)
            break;
        if (action == 0) {
            if (stcc_edit_options("Device Settings", NULL, fields, 2, NULL) < 0) {
                stcc_fatal(stcc_platform_error());
            }
        } else {
            player = stcc_local_player_index((unsigned)action - 1);
            stcc_controls.player[player].kind = fields[player].selected;
            stcc_assign_controllers();
            if (!fields[player].selected)
                stcc_edit_keyboard(player);
            else
                stcc_edit_controller(player, fields[player].selected);
        }
    }
    for (player = 0; player < 2; ++player)
        stcc_controls.player[player].kind = action == 3 ? fields[player].selected : before[player];
    stcc_assign_controllers();
    if (action != 3)
        return;

    for (player = 0; player < 2; ++player)
        if (fields[player].selected == STCC_SIDEWINDER ||
            fields[player].selected == STCC_FORCE_WHEEL)
            stcc_apply_controller_preset(player, fields[player].selected);
    if (stcc_display.racing)
        stcc_result_ui.replay_blocked = true;
}

static void settings(void) {
    static const char *const display[] = {"Non-Interlaced", "Interlaced"};
    static const char *const texture[] = {"High Detail", "Low Detail"};
    static const char *const units[] = {"km/h", "MPH"};
    StccOptionField fields[] = {{"Display Type", display, 2, stcc_settings.half_height},
                                {"Texture Detail", texture, 2, stcc_settings.texture_quality},
                                {"Speedometer", units, 2, stcc_settings.speed_units}};
    int result = stcc_edit_options("Game Settings", NULL, fields, 3, NULL);
    if (result < 0)
        stcc_fatal(stcc_platform_error());
    if (result == 1) {
        stcc_settings.half_height = fields[0].selected;
        stcc_settings.texture_quality = fields[1].selected;
        stcc_settings.speed_units = fields[2].selected;
    }
}

static void options(void) {
    const StccRaceOptions *o = &stcc_options;
    int result;
    static const char *const difficulty[] = {"Easy", "Normal", "Hard", "Expert"};
    static const char *const laps[] = {"2 Laps", "3 Laps", "5 Laps"};
    static const char *const enabled[] = {"On", "Off"};
    StccOptionField fields[7];
    StccRacePreferences arcade = stcc_race_preferences(STCC_SIDE_ARCADE);
    StccRacePreferences pc = stcc_race_preferences(STCC_SIDE_PC);
    fields[0] = (StccOptionField){"Arcade Side - Difficulty", difficulty, 4, arcade.difficulty};
    fields[1] = (StccOptionField){"Arcade Side - Laps", laps, 3, arcade.laps};
    fields[2] = (StccOptionField){"PC Side - Difficulty", difficulty, 4, pc.difficulty};
    fields[3] = (StccOptionField){"PC Side - Laps", laps, 3, pc.laps};
    fields[4] = (StccOptionField){"Boost", enabled, 2, pc.boost != 1};
    fields[5] = (StccOptionField){"Time Compare", enabled, 2, o->show_difference != 1};
    fields[6] = (StccOptionField){"Damage", enabled, 2, pc.damage != 1};
    result = stcc_edit_options(
        "Game Options", "These changes will take effect from the next race", fields, 7, NULL);
    if (result == 1) {
        arcade.difficulty = (uint8_t)fields[0].selected;
        arcade.laps = (uint8_t)fields[1].selected;
        pc.difficulty = (uint8_t)fields[2].selected;
        pc.laps = (uint8_t)fields[3].selected;
        pc.boost = fields[4].selected == 0;
        stcc_options.show_difference = fields[5].selected == 0;
        pc.damage = fields[6].selected == 0;
        stcc_set_race_preferences(STCC_SIDE_ARCADE, arcade);
        stcc_set_race_preferences(STCC_SIDE_PC, pc);
        if (stcc_display.racing)
            stcc_result_ui.replay_blocked = true;
    }
    if (result < 0)
        stcc_fatal(stcc_platform_error());
}

static void sound_test(void) {
    static const char *const types[] = {"BGM", "SE"};
    const char *music[sizeof test_music / sizeof test_music[0]];
    const char *effects[sizeof test_effects / sizeof test_effects[0]];
    const char *actions[] = {"Select", "PLAY", "STOP", "CLOSE"};
    StccOptionField fields[3];
    unsigned i;
    int action;
    for (i = 0; i < sizeof music / sizeof music[0]; ++i)
        music[i] = test_music[i].name;
    for (i = 0; i < sizeof effects / sizeof effects[0]; ++i)
        effects[i] = test_effects[i].name;
    fields[0] = (StccOptionField){"Type", types, 2, 0};
    fields[1] = (StccOptionField){"BGM", music, sizeof music / sizeof music[0], 0};
    fields[2] = (StccOptionField){"SE", effects, sizeof effects / sizeof effects[0], 0};
    stcc_sound.testing = true;
    stcc_sound.restart_after_test = false;
    for (;;) {
        const StccOptionField *list = &fields[fields[0].selected + 1];
        action =
            stcc_platform_choice("Sound Test", list->choices[list->selected], actions, 4, 1, 3);
        if (action < 0 || action == 3)
            break;

        if (action == 0) {
            if (stcc_edit_options("Sound Test", NULL, fields, 3, NULL) < 0) {
                action = -1;
                break;
            }
        } else if (action == 1) {
            stcc_trigger_sound(fields[0].selected ? test_effects[fields[2].selected].event
                                                  : test_music[fields[1].selected].event);
            stcc_sound.restart_after_test = true;
        } else if (fields[0].selected)
            stcc_stop_all_sounds();
        else
            stcc_stop_track();
    }
    stcc_stop_track();
    stcc_stop_all_sounds();
    stcc_sound.restart_after_test = true;
    stcc_sound.testing = false;
    if (action < 0)
        stcc_fatal(stcc_platform_error());
}

#ifndef STCC_DREAMCAST
static void help_contents(void) {
    const char *relative =
        stcc_japanese ? "HELP/Japanese/Jpnhelp/home.htm" : "HELP/English/Enghelp/Ehome.htm";
    char *path = stcc_asset_path(STCC_DISC_DIR, relative);
    FILE *file = path ? fopen(path, "rb") : NULL;
    stcc_set_menu_open(true);
    if (!file) {
        free(path);
        stcc_platform_message(
            (StccMessage){.title = "Help Contents", .text = "Cannot open the game help files."});
        return;
    }
    fclose(file);
    if (!stcc_platform_open_document(path))
        stcc_platform_message(
            (StccMessage){.title = "Help Contents", .text = stcc_platform_error()});
    free(path);
}
#endif

void stcc_application_command(StccCommand command) {
    if (!command_enabled(command))
        return;
    switch (command) {
    case STCC_CMD_ABOUT:
        stcc_platform_message((StccMessage){
            .title = "About SEGA Touring Car Championship for PC",
            .text = "SEGA Touring Car Championship for PC Version 1.0\n"
                    "Copyright (c) SEGA ENTERPRISES, LTD., 1996, 1998",
            .informational = true,
        });
        break;
#ifndef STCC_DREAMCAST
    case STCC_CMD_HELP:
        help_contents();
        break;
#endif
    case STCC_CMD_RESTART_RACE:
        stcc_set_menu_open(false);
        stcc_session.paused = false;
        stcc_start_replay_scene();
        break;
    case STCC_CMD_RESTART_GAME:
        stcc_set_menu_open(false);
        stcc_leave_race();
        break;
    case STCC_CMD_PAUSE:
        stcc_set_menu_open(!stcc_display.menu_open);
        break;
    case STCC_CMD_RESUME:
        stcc_set_menu_open(false);
        break;
    case STCC_CMD_DEVICES:
        stcc_schedule_dialog(device_settings);
        break;
    case STCC_CMD_SETTINGS:
        stcc_schedule_dialog(settings);
        break;
    case STCC_CMD_OPTIONS:
        stcc_schedule_dialog(options);
        break;
    case STCC_CMD_SOUND_TEST:
        stcc_schedule_dialog(sound_test);
        break;
    case STCC_CMD_320_8:
    case STCC_CMD_640_8:
    case STCC_CMD_320_16:
    case STCC_CMD_640_16:
        stcc_change_display_mode(command - STCC_CMD_640_16);
        break;
    case STCC_CMD_AI_FILE:
        stcc_manage_learning_files();
        break;
    case STCC_CMD_GHOST_FILE:
        stcc_manage_ghosts();
        break;
    case STCC_CMD_REPLAY_FILE:
        if (stcc_manage_replays())
            stcc_set_menu_open(false);
        break;
    case STCC_CMD_EXIT:
        stcc_request_quit();
        break;
    default:
        break;
    }
}

void stcc_application_menu(StccMenuGroup group) {
    StccPlatformMenuItem items[] = {
        {"Restart Game     Alt+F2", STCC_CMD_RESTART_GAME, STCC_MENU_GAME, 0, 0},
        {"Restart Race     Alt+R", STCC_CMD_RESTART_RACE, STCC_MENU_GAME, 0, 0},
        {"Pause                 F3", STCC_CMD_PAUSE, STCC_MENU_GAME, 0, 0},
        {"Exit Game        Alt+F4", STCC_CMD_EXIT, STCC_MENU_GAME, 0, 0},
        {"Screen Mode >", STCC_CMD_SCREEN_MENU, STCC_MENU_SETTINGS, 0, 0},
        {"Device Settings...   F5", STCC_CMD_DEVICES, STCC_MENU_SETTINGS, 0, 0},
        {"Game Settings...     F6", STCC_CMD_SETTINGS, STCC_MENU_SETTINGS, 0, 0},
        {"Game Options...      F7", STCC_CMD_OPTIONS, STCC_MENU_SETTINGS, 0, 0},
        {"Multi Player Settings... F8", STCC_CMD_NETWORK, STCC_MENU_SETTINGS, 0, 0},
        {"Sound Test...        F9", STCC_CMD_SOUND_TEST, STCC_MENU_SETTINGS, 0, 0},
        {"A.I. Car File...", STCC_CMD_AI_FILE, STCC_MENU_SETTINGS, 0, 0},
        {"Replay File...", STCC_CMD_REPLAY_FILE, STCC_MENU_SETTINGS, 0, 0},
        {"Ghost Car File", STCC_CMD_GHOST_FILE, STCC_MENU_SETTINGS, 0, 0},
        {"About...", STCC_CMD_ABOUT, STCC_MENU_HELP, 0, 0},
#ifndef STCC_DREAMCAST
        {"Help Contents        F1", STCC_CMD_HELP, STCC_MENU_HELP, 0, 0},
#endif
        {"320x240 8 bit", STCC_CMD_320_8, STCC_MENU_SCREEN, 0, 0},
        {"640x480 8 bit", STCC_CMD_640_8, STCC_MENU_SCREEN, 0, 0},
        {"320x240 16 bit", STCC_CMD_320_16, STCC_MENU_SCREEN, 0, 0},
        {"640x480 16 bit", STCC_CMD_640_16, STCC_MENU_SCREEN, 0, 0}};
    unsigned i;
    StccCommand command;
    stcc_set_menu_open(true);
    for (i = 0; i < sizeof items / sizeof items[0]; ++i) {
        items[i].enabled = command_enabled(items[i].command);
        if (items[i].command == STCC_CMD_PAUSE)
            items[i].checked = stcc_display.menu_open;
        if (items[i].group == STCC_MENU_SCREEN)
            items[i].checked =
                stcc_display.selected_mode == (unsigned)(items[i].command - STCC_CMD_640_16);
    }
    command = stcc_platform_command_menu(items, sizeof items / sizeof items[0], group);
    if (command == STCC_CMD_ERROR) {
        stcc_fatal(stcc_platform_error());
        return;
    }
    if (command)
        stcc_application_command(command);
}
