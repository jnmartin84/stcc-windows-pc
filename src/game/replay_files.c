#include "car_variants.h"
#include "save_record.h"
#include "file_bytes.h"
#include "fixed_point.h"
#include "replay.h"
#include "replay_files.h"
#include "replay_settings.h"
#include "race_result.h"
#include "file_path.h"
#include "save_browser.h"
#include "control_settings.h"
#include "session_control.h"
#include "race_ranking.h"
#include "race_records.h"
#include "platform.h"
#include "startup.h"
#include "game_error.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* A new name replaces the previous one only through its terminator.
 * These remaining bytes also survive a save after playing a loaded file. */
static struct {
    uint8_t name[8], ghost, reserved[4];
} retained;

void stcc_reset_replay_files(void) {
    memset(&retained, 0, sizeof retained);
}

/* The original file stores twenty results by column, then the ranking
 * screen's state. Keep this layout confined to the file transfer. */
static void transfer_standings(StccProfile *file, StccStandings *table) {
    profile_u32(file, &table->name_format);
    for (unsigned i = 0; i < 20; ++i)
        profile_bytes(file, &table->rows[i].transmission, 1);
    for (unsigned i = 0; i < 20; ++i)
        profile_bytes(file, &table->rows[i].course, 1);
    for (unsigned i = 0; i < 20; ++i)
        profile_bytes(file, &table->rows[i].vehicle, 1);
    for (unsigned i = 0; i < 20; ++i)
        profile_u32(file, &table->rows[i].packed_time);
    for (unsigned i = 0; i < 20; ++i) {
        if (!file->loading)
            table->rows[i].name[7] = 0;
        profile_bytes(file, table->rows[i].name, 8);
    }
    profile_u32(file, &table->selected);
}

void stcc_profile_replay(StccProfile *file, StccReplayInfo *info) {
    uint8_t mode = file->loading ? 0 : (uint8_t)info->mode;
    uint8_t side = file->loading ? 0 : (uint8_t)info->side;
    profile_bytes(file, &side, 1);
    if (file->loading)
        info->side = (StccGameSide)side;
    profile_bytes(file, &mode, 1);
    if (file->loading)
        info->mode = (StccGameMode)mode;
    profile_bytes(file, &info->flags, 1);
    profile_bytes(file, &info->transmission, 1);
    profile_bytes(file, &info->vehicle, 1);
    profile_bytes(file, &info->course, 1);
    profile_bytes(file, &info->modifier, 1);
    profile_bytes(file, &info->preferences.laps, 1);
    profile_bytes(file, info->name, sizeof info->name);
    profile_u32(file, &info->time);

    profile_bytes(file, &info->preferences.boost, 1);
    profile_bytes(file, &info->preferences.damage, 1);
    profile_bytes(file, &info->preferences.difficulty, 1);
    profile_bytes(file, &info->has_tuning, 1);
    profile_bytes(file, &info->tuning, sizeof info->tuning);
    profile_bytes(file, &info->controller, 1);
    profile_bytes(file, &info->recorded_vehicle, 1);
    profile_bytes(file, &info->ghost, 1);
    profile_bytes(file, info->reserved, sizeof info->reserved);
    profile_bytes(file, &info->trial_variant, 1);

    profile_u32(file, &info->sample_offset);
    profile_u32(file, &info->result_sequence);
    profile_u32(file, &info->result_sequence_status);
    profile_u32(file, &info->rank);
    profile_u32(file, &info->rank_time);
    transfer_standings(file, &info->standings);
    profile_u32(file, &info->result_phase);
    profile_u32(file, &info->reserved_ticks);
    profile_u32(file, &info->result_status);
}

static void capture_info(uint8_t data[STCC_REPLAY_INFO_BYTES], uint8_t vehicle, uint32_t offset) {
    const StccPlayerSelection *selection = &stcc_session.selection[0];
    StccGameSide side = stcc_active_side();
    const StccVehicleConfiguration *setup =
        stcc_selected_configuration(stcc_grid.body[0].pose.entity);
    StccReplayInfo info = {.side = stcc_options.side,
                           .mode = stcc_options.game_mode,
                           .flags = (uint8_t)selection->flags,
                           .transmission = (uint8_t)selection->transmission,
                           .vehicle = (uint8_t)selection->vehicle,
                           .course = (uint8_t)selection->course,
                           .modifier = (uint8_t)stcc_session.race_modifier,
                           .preferences = stcc_live_preferences(side),
                           .time = stcc_i32(stcc_session.race_ticks) <= 0 ? 0 : stcc_ranking.time,
                           .has_tuning = setup != NULL,
                           .controller = (uint8_t)stcc_controls.player[0].kind,
                           .recorded_vehicle = vehicle,
                           .ghost = retained.ghost,
                           .trial_variant = stcc_options.trial_variant,
                           .sample_offset = offset,
                           .result_sequence = stcc_run.result_sequence,
                           .result_sequence_status = stcc_run.result_sequence_status,
                           .rank = stcc_ranking.position,
                           .rank_time = stcc_ranking.time,
                           .standings = stcc_result.standings,
                           .result_phase = stcc_session.result_phase,
                           .reserved_ticks = stcc_session.replay_reserved_ticks,
                           .result_status = stcc_session.result_status};
    if (setup)
        info.tuning = *setup;

    const uint8_t *end = memchr(stcc_result.name, 0, sizeof stcc_result.name);
    if (!end)
        stcc_fatal("Replay name exceeds seven characters");
    memcpy(retained.name, stcc_result.name, (size_t)(end - stcc_result.name) + 1);
    memcpy(info.name, retained.name, sizeof info.name);
    memcpy(info.reserved, retained.reserved, sizeof info.reserved);
    StccProfile file = {data, STCC_REPLAY_INFO_BYTES, 0, false};
    stcc_profile_replay(&file, &info);
}

void stcc_save_replay(void) {
    const size_t bytes = STCC_REPLAY_BACKING_BYTES;
    uint32_t offset;
    const uint8_t *backing = stcc_encode_recording(&offset);
    uint8_t header[STCC_SAVE_HEADER], info[STCC_REPLAY_INFO_BYTES];

    char *dir = stcc_prepare_save_directory(STCC_SAVE_REPLAY);
    if (!dir)
        return;

    capture_info(info, (uint8_t)stcc_recordings[STCC_MAIN_RECORDING].vehicle, offset);
    StccSaveSlot slot = stcc_create_numbered_save(STCC_SAVE_REPLAY, dir);
    FILE *stream = slot.reserved;
    free(slot.path);
    free(dir);
    if (!stream) {
        stcc_show_message("Record File", "Sorry, you can not save more than 100 files.");
        return;
    }

    stcc_save_header(header, STCC_SAVE_REPLAY, sizeof info, backing, (uint32_t)bytes);
    bool okay = fwrite(header, 1, sizeof header, stream) == sizeof header &&
                fwrite(info, 1, sizeof info, stream) == sizeof info &&
                fwrite(backing, 1, bytes, stream) == bytes;
    if (fclose(stream))
        okay = 0;
    if (!okay)
        stcc_fatal("Replay file write failed");
}

const char *stcc_read_replay(const char *path, StccReplayFile *file) {
    FILE *stream = fopen(path, "rb");
    if (!stream)
        return "Cannot open replay file.";

    uint8_t data[STCC_REPLAY_INFO_BYTES];
    if (!stcc_validate_save(stream, STCC_SAVE_REPLAY) ||
        fread(data, 1, sizeof data, stream) != sizeof data) {
        fclose(stream);
        return "Replay data broken.";
    }

    StccProfile metadata = {data, sizeof data, 0, true};
    stcc_profile_replay(&metadata, &file->info);
    if (!file->backing) {
        file->backing = malloc(STCC_REPLAY_BACKING_BYTES);
        if (!file->backing) {
            fclose(stream);
            return "Replay file allocation failed";
        }
    }
    size_t bytes = fread(file->backing, 1, STCC_REPLAY_BACKING_BYTES, stream);
    fclose(stream);

    uint32_t offset = file->info.sample_offset;
    if (bytes != STCC_REPLAY_BACKING_BYTES || offset > bytes ||
        (uint64_t)stcc_read_le32(file->backing + 20) * sizeof(StccInputPacket) > bytes - offset)
        return "Replay data broken.";
    return NULL;
}

static bool valid_description(const StccReplayInfo *info) {
    return (unsigned)info->side < STCC_SIDE_COUNT && (unsigned)info->mode <= STCC_MODE_EXHIBITION &&
           info->recorded_vehicle < STCC_CAR_COUNT &&
           (info->mode != STCC_MODE_TIME_TRIAL || info->course < 5);
}

const char *stcc_accept_replay(StccReplayFile *file) {
    const StccReplayInfo *info = &file->info;
    if (!file->backing || !stcc_recordings[STCC_MAIN_RECORDING].samples)
        return "Replay storage is unavailable.";
    if (!valid_description(info))
        return "Replay metadata is outside native game limits.";
    for (unsigned i = 0; i < 20; ++i)
        if (info->standings.rows[i].name[7])
            return "Unterminated replay name.";

    if (!stcc_adopt_recording(&file->backing, STCC_REPLAY_BACKING_BYTES, info->sample_offset))
        return "Replay data broken.";

    memcpy(retained.name, info->name, sizeof retained.name);
    memcpy(retained.reserved, info->reserved, sizeof retained.reserved);
    retained.ghost = info->ghost;
    return NULL;
}

/* Display order in the record file browser. */
static const char *const replay_modes[] = {"CHAMPIONSHIP",
                                           "VS 2P",
                                           "TIME ATTACK",
                                           "GRAND PRIX",
                                           "Global Net Event 12/25",
                                           "Global Net Event 2/14",
                                           "Global Net Event 4/1",
                                           "EXHIBITION RACE"};
static const char *const replay_courses[] = {
    "COUNTRY CIRCUIT", "GRUNWALD CIRCUIT", "BRICKWALL TOWN", "URBAN CIRCUIT", "BOOM TOWN CIRCUIT"};

static void describe_replay(const StccReplayInfo *info, char output[512]) {
    uint32_t time = info->time;
    char stamp[10] = {0}, name[9];
    const char *mode, *driver;
    int32_t seconds = (int32_t)(time >> 16);
    unsigned fraction = (time & 65535u) * 1000u / 65536u;
    if (!valid_description(info)) {
        snprintf(output, 512, "Replay data broken.");
        return;
    }
    memcpy(name, info->name, 8);
    name[8] = 0;
    driver = !time ? "RETIRED" : !name[0] ? "OUT OF RANK" : name;
    if (seconds >= 32768)
        seconds -= 65536;
    seconds %= 3600;
    if (time) {
        int32_t minutes = seconds / 60;
        seconds %= 60;
        stamp[0] = (char)('0' + minutes / 10);
        stamp[1] = (char)('0' + minutes % 10);
        stamp[2] = '\'';
        stamp[3] = (char)('0' + seconds / 10);
        stamp[4] = (char)('0' + seconds % 10);
        stamp[5] = '"';
        stamp[6] = (char)('0' + fraction / 100);
        stamp[7] = (char)('0' + fraction / 10 % 10);
        stamp[8] = (char)('0' + fraction % 10);
    }
    mode = info->side == STCC_SIDE_ARCADE && info->mode == STCC_MODE_CHAMPIONSHIP &&
                   info->modifier == 1
               ? "EXPERT MODE"
               : replay_modes[info->mode];
    if (info->mode == STCC_MODE_TIME_TRIAL)
        snprintf(output,
                 512,
                 "%s\n%s / %s\n%s\n%s %s",
                 info->side == STCC_SIDE_PC ? "PC Side" : "Arcade Side",
                 mode,
                 replay_courses[info->course],
                 stcc_car_variants[info->recorded_vehicle].name,
                 driver,
                 stamp);
    else
        snprintf(output,
                 512,
                 "%s\n%s\n%s\n%s %s",
                 info->side == STCC_SIDE_PC ? "PC Side" : "Arcade Side",
                 mode,
                 stcc_car_variants[info->recorded_vehicle].name,
                 driver,
                 stamp);
}

/* The preview owns this selection until playback adopts it. Download and
 * a cancelled delete leave both the metadata and the sample bytes intact. */
static bool preview_recording(const char *selected, StccReplayFile *file) {
    const char *labels[] = {"Replay", "Download Data", "Delete", "Back"};
    const char *name = stcc_file_name(selected);
    const char *error = stcc_read_replay(selected, file);
    char description[512];
    if (!error)
        describe_replay(&file->info, description);

    for (;;) {
        int choice = stcc_platform_choice(name, error ? error : description, labels, 4, 0, 3);
        switch (choice) {
        case 0:
            if (error) {
                stcc_show_message("Error", "Replay data broken.");
                break;
            }

            error = stcc_accept_replay(file);
            if (error)
                stcc_show_message("Error", error);
            return !error;

        case 1:
            stcc_export_save(STCC_SAVE_REPLAY, selected);
            break;

        case 2: {
            char message[1024];
            snprintf(message, sizeof message, "Delete %s?", name);
            if (stcc_confirm("Record File", message)) {
                if (remove(selected))
                    stcc_show_message("Error", "Cannot delete replay file.");
                return false;
            }
            break;
        }

        case 3:
            return false;

        default:
            stcc_show_message("Error", stcc_platform_error());
            return false;
        }
    }
}

bool stcc_manage_replays(void) {
    const char *labels[] = {"Select record", "Upload Data", "Cancel"};
    char *dir = stcc_prepare_save_directory(STCC_SAVE_REPLAY);
    if (!dir)
        return false;

    StccReplayFile file = {0};
    bool loaded = false;
    stcc_set_dialog_focus(true);
    while (!loaded) {
        int choice = stcc_platform_choice("Record File", "Replay data", labels, 3, 0, 2);
        if (choice < 0) {
            stcc_show_message("Error", stcc_platform_error());
            break;
        }
        if (choice == 2)
            break;
        if (choice == 1) {
            free(stcc_import_numbered_save(STCC_SAVE_REPLAY, dir));
            continue;
        }

        char *selected = NULL;
        int result = stcc_platform_choose_file("Record File", dir, ".DAT", &selected);
        if (result > 0)
            loaded = preview_recording(selected, &file);
        free(selected);
        if (result < 0) {
            stcc_show_message("Error", stcc_platform_error());
            break;
        }
    }

    stcc_set_dialog_focus(false);
    free(file.backing);
    free(dir);
    if (loaded)
        stcc_enter_playback(&file.info);
    return loaded;
}
