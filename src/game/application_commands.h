#ifndef STCC_GAME_APPLICATION_COMMANDS_H
#define STCC_GAME_APPLICATION_COMMANDS_H

typedef enum StccCommand {
    STCC_CMD_ERROR = -1,
    STCC_CMD_NONE,
    STCC_CMD_SCREEN_MENU,
    STCC_CMD_RESTART_RACE,
    STCC_CMD_RESTART_GAME,
    STCC_CMD_ABOUT,
    STCC_CMD_HELP,
    STCC_CMD_DEVICES,
    STCC_CMD_PAUSE,
    STCC_CMD_SETTINGS,
    STCC_CMD_OPTIONS,
    STCC_CMD_NETWORK,
    STCC_CMD_SOUND_TEST,
    STCC_CMD_AI_FILE,
    STCC_CMD_REPLAY_FILE,
    STCC_CMD_GHOST_FILE,
    STCC_CMD_RESUME,
    STCC_CMD_EXIT,
    STCC_CMD_640_16,
    STCC_CMD_320_16,
    STCC_CMD_640_8,
    STCC_CMD_320_8,
} StccCommand;

typedef enum StccMenuGroup {
    STCC_MENU_GAME,
    STCC_MENU_SETTINGS,
    STCC_MENU_HELP,
    STCC_MENU_SCREEN
} StccMenuGroup;

void stcc_application_command(StccCommand command);
void stcc_application_menu(StccMenuGroup group);

#endif
