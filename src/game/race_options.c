#include "race_options.h"
#include "configuration_file.h"
#include "fixed_point.h"
#include "game_error.h"
#include <string.h>

typedef struct StccRacePersistentExtras {
    uint16_t record_codes[50][4];
    uint32_t reserved_records[3], reserved_orders[3], reserved_tuning, reserved_tail;
    /* Preserve bytes with no offline gameplay readers, including the two
     * unused player names and both sides of the replay adjustment slice. */
    uint32_t prefix[3];
    uint8_t player_names[16], reserved42, reserved47;
    uint8_t before_adjustments[9], after_adjustments[9], reserved66, reserved77;
    uint8_t vehicle_order[3][2][10];
} StccRacePersistentExtras;

StccRaceOptions stcc_options;
StccVehicleConfiguration stcc_garage[STCC_GARAGE_SLOTS];

_Static_assert(sizeof(StccCarSetup) == 14, "The garage editor updates fourteen bytes");
_Static_assert(sizeof(StccVehicleConfiguration) == 16,
               "Each profile slot includes two reserved bytes");

static StccRacePersistentExtras extras;

void stcc_reset_race_options(void) {
    stcc_options = (StccRaceOptions){0};
    memset(&extras, 0, sizeof extras);
    memset(stcc_garage, 0, sizeof stcc_garage);
}

void stcc_race_options_defaults(void) {
    static const uint16_t record_code[4] = {0x147, 0x16e, 0x7ae, 0x171};
    static const uint8_t vehicle_order[3][10] = {{1, 0, 1, 6, 6, 6, 5, 4, 7, 7},
                                                 {6, 2, 0, 6, 3, 1, 7, 7, 5, 4},
                                                 {6, 4, 4, 6, 5, 5, 1, 0, 7, 7}};

    stcc_options = (StccRaceOptions){.difficulty = {1, 1},
                                     .name_format = 3,
                                     .replay_adjustments = {0, 127, 0, 127, 0, 255, 0, 255},
                                     .side = STCC_SIDE_PC,
                                     .drafting = 1,
                                     .ghost = 1,
                                     .timezone = -1,
                                     .ghost_preference = 1};

    extras = (StccRacePersistentExtras){.player_names = "AAA\0BBB",
                                        .after_adjustments = {0, 127, 0, 127, 0, 255, 0, 255, 0}};
    memset(stcc_garage, 0, sizeof stcc_garage);
    for (unsigned i = 0; i < 50; ++i)
        memcpy(extras.record_codes[i], record_code, sizeof record_code);

    for (unsigned mode = 0; mode < 3; ++mode)
        for (unsigned player = 0; player < 2; ++player)
            memcpy(extras.vehicle_order[mode][player], vehicle_order[mode], 10);

    for (unsigned slot = 0; slot < STCC_GARAGE_SLOTS; ++slot)
        stcc_garage[slot].setup.vehicle = UINT8_MAX;
}

StccGameSide stcc_active_side(void) {
    if ((unsigned)stcc_options.side >= STCC_SIDE_COUNT)
        stcc_fatal("Race settings require Arcade Side or PC Side");
    return stcc_options.side;
}

/* Offsets below are positions in the first section of STCC.DAT. The other
 * regions contain times, rankings, unlocks and the driving history. */
void stcc_profile_options(StccProfile *file) {
    file->offset = 0x534;
    for (unsigned i = 0; i < 50; ++i)
        for (unsigned j = 0; j < 4; ++j)
            profile_u16(file, &extras.record_codes[i][j]);

    file->offset = 0x2a14;
    for (unsigned i = 0; i < 3; ++i)
        profile_u32(file, &extras.reserved_records[i]);

    file->offset = 0x2a24;
    for (unsigned i = 0; i < 3; ++i)
        profile_u32(file, &extras.prefix[i]);

    profile_bytes(file, extras.player_names, sizeof extras.player_names);
    profile_bytes(file, &stcc_options.alternate_layout, 1);
    profile_bytes(file, &stcc_options.alternate_camera, 1);
    profile_bytes(file, &extras.reserved42, 1);
    profile_bytes(file, stcc_options.difficulty, sizeof stcc_options.difficulty);

    uint8_t mode = (uint8_t)stcc_options.game_mode;
    profile_bytes(file, &mode, 1);
    if (file->loading)
        stcc_options.game_mode = (StccGameMode)mode;

    profile_bytes(file, &stcc_options.preferred_car, 1);
    profile_bytes(file, &extras.reserved47, 1);
    profile_bytes(file, stcc_options.lap_setting, sizeof stcc_options.lap_setting);
    profile_bytes(file, &stcc_options.name_format, 1);
    profile_bytes(file, &stcc_options.first_race, 1);

    /* The eight bytes at 0x2a55 span two partial adjustment words.
     * Keep their file order so replay capture needs no byte shuffling. */
    profile_bytes(file, extras.before_adjustments, sizeof extras.before_adjustments);
    profile_bytes(file, stcc_options.replay_adjustments, sizeof stcc_options.replay_adjustments);
    profile_bytes(file, extras.after_adjustments, sizeof extras.after_adjustments);
    profile_bytes(file, &extras.reserved66, 1);

    uint8_t side = (uint8_t)stcc_options.side;
    profile_bytes(file, &side, 1);
    if (file->loading)
        stcc_options.side = (StccGameSide)side;

    profile_bytes(file, &stcc_options.course, 1);
    profile_bytes(file, &stcc_options.course_variant, 1);
    profile_bytes(file, &stcc_options.drafting, 1);
    profile_bytes(file, &stcc_options.handicap, 1);
    profile_bytes(file, &stcc_options.trial_course, 1);
    profile_bytes(file, &stcc_options.trial_variant, 1);
    profile_bytes(file, &stcc_options.ghost, 1);
    profile_bytes(file, &stcc_options.boost, 1);
    profile_bytes(file, &stcc_options.damage, 1);
    profile_bytes(file, &stcc_options.show_difference, 1);
    profile_bytes(file, &stcc_options.special_opponents, 1);
    profile_bytes(file, &stcc_options.selected_car, 1);
    profile_bytes(file, &stcc_options.timezone, 1);
    profile_bytes(file, &stcc_options.record_flags, 1);
    profile_bytes(file, &stcc_options.ghost_preference, 1);
    profile_bytes(file, &extras.reserved77, 1);

    file->offset = 0x2a84;
    for (unsigned i = 0; i < 3; ++i)
        profile_u32(file, &extras.reserved_orders[i]);
    profile_bytes(file, extras.vehicle_order, sizeof extras.vehicle_order);
    profile_bytes(file, stcc_garage, sizeof stcc_garage);
    profile_u32(file, &extras.reserved_tuning);

    file->offset = 0x3730;
    profile_u32(file, &extras.reserved_tail);
}
