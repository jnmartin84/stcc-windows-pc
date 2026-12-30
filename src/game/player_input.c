#include "race_camera.h"
#include "platform.h"
#include "display.h"
#include "render.h"
#include "race_result.h"
#include "race_rules.h"
#include "session_control.h"
#include "pause_menu.h"
#include "race_options.h"
#include "control_settings.h"
#include "sound_events.h"
#include "player_input.h"
#include "keyboard.h"
#include "replay.h"
#include "replay_settings.h"
#include "driving_input.h"
#include "track_scene.h"
#include "vehicle_tuning.h"
#include <string.h>

StccPlayerInput stcc_player_inputs[2];
static StccDrivingInput paused_driving[2];

void stcc_sample_viewport_keys(void) {
    if (!stcc_display.racing)
        return;

    stcc_controls.viewport_key = STCC_VIEWPORT_IDLE;
    if (!stcc_sample_key(STCC_KEY_CTRL).held)
        return;

    /* Both keys consume their pending presses. Subtract wins a tie. */
    if (stcc_sample_key(STCC_KEY_ADD).held)
        stcc_controls.viewport_key = STCC_VIEWPORT_GROW;
    if (stcc_sample_key(STCC_KEY_SUBTRACT).held)
        stcc_controls.viewport_key = STCC_VIEWPORT_SHRINK;
}

void stcc_begin_menu_repeat(StccMenuRepeat *repeat) {
    /* Repeat timestamps survive re-entry to the same input context. */
    repeat->previous[0] = repeat->previous[1] = UINT16_MAX;
    repeat->keys[0] = repeat->keys[1] = 0;
}

void stcc_repeat_menu_keys(StccMenuRepeat *repeat,
                           unsigned player,
                           uint32_t now,
                           uint32_t delay_ms) {
    const StccPlayerInput *input = &stcc_player_inputs[player];
    uint16_t direction = input->held & STCC_MENU_DIRECTIONS;
    uint16_t keys = input->pressed;

    if (keys & STCC_MENU_DIRECTIONS) {
        repeat->last_repeat[player] = now;
    } else if (direction == (repeat->previous[player] & STCC_MENU_DIRECTIONS) &&
               now - repeat->last_repeat[player] > delay_ms) {
        repeat->last_repeat[player] = now;
        keys |= direction;
    }

    repeat->keys[player] = keys;
    repeat->previous[player] = input->held;
}

void stcc_clear_player_inputs(void) {
    memset(stcc_player_inputs, 0, sizeof stcc_player_inputs);
    memset(stcc_driving, 0, sizeof stcc_driving);
    memset(paused_driving, 0, sizeof paused_driving);
}

/* The recorder owns the sample array. Live pause and camera buttons can
 * override playback, so change only this tick's local copy. */
static int playback_input(unsigned player, StccControlSample *sample, unsigned kind) {
    StccReplay *replay = &stcc_recordings[stcc_local_player_index(player)];
    if (replay->cursor >= replay->length)
        return 0;

    uint16_t live = sample->held;
    *sample = stcc_decode_input(&replay->samples[replay->cursor++]);
    sample->held &= (uint16_t)~STCC_MENU_START;
    if (kind < STCC_CONTROL_KIND_COUNT)
        sample->held &= (uint16_t)~STCC_DRIVE_CHANGE_VIEW;
    if (player == 0 && !stcc_session.championship_ending) {
        sample->held |= live & STCC_MENU_START;
        stcc_apply_camera_input(true);
    }
    stcc_player_inputs[player].unavailable = kind >= STCC_CONTROL_KIND_COUNT;
    return 1;
}

/* Each player update polls both devices in order. A read consumes key
 * presses and the second device inherits axes that it does not supply. */
static StccControlSample sample_controls(unsigned player) {
    StccControlSample first = {0};
    first.held = stcc_sample_buttons(0, &first.axes);

    StccControlSample second = {.axes = first.axes};
    second.held = stcc_sample_buttons(1, &second.axes);
    return player == 0 ? first : second;
}

/* Live controls always own menu navigation, even during a recording. */
static void update_player(unsigned player, bool active) {
    StccPlayerInput *input = &stcc_player_inputs[player];
    StccControlSample sample = sample_controls(player);
    unsigned live_kind = stcc_controls.player[player].kind;
    input->unavailable = live_kind >= STCC_CONTROL_KIND_COUNT;
    uint16_t buttons = input->unavailable ? 0 : sample.held;
    input->pressed = buttons & ~input->held;
    input->held = buttons;

    unsigned primary_kind =
        stcc_playback.active ? stcc_playback.controller : stcc_controls.player[0].kind;
    if (!stcc_session.was_paused) {
        if (player == 0 && stcc_session.replay_mode == STCC_REPLAY_PLAYING) {
            if (!playback_input(0, &sample, primary_kind)) {
                stcc_session.race_ticks = 0;
                return;
            }
        } else if (player == 0 && stcc_session.replay_mode == STCC_REPLAY_RECORDING) {
            StccInputPacket packet = stcc_encode_input(&sample);
            stcc_record_input(&packet);
        } else if (player == 1 && stcc_options.game_mode == STCC_MODE_TIME_TRIAL &&
                   stcc_replay_course_running() && stcc_options.ghost) {
            if (!playback_input(1, &sample, primary_kind)) {
                stcc_session.player_status[1] = STCC_DRIVER_FINISHING;
                return;
            }
            stcc_map_driving(1, live_kind, &sample);
            return;
        }
    }

    if (!active)
        return;
    const uint16_t exit_chord = STCC_MENU_CONFIRM | STCC_MENU_CANCEL;
    if ((input->held & exit_chord) == exit_chord) {
        if (!stcc_session.exit_chord) {
            stcc_session.exit_chord = true;
            stcc_exit_to_title();
        }
        return;
    }
    stcc_session.exit_chord = false;
    if (stcc_session.was_paused && stcc_session.pause_player != player)
        return;

    stcc_map_driving(player, player == 0 ? primary_kind : live_kind, &sample);
    stcc_handle_pause(player);
}

void stcc_update_controls(void) {
    bool paused = stcc_session.paused;
    if (stcc_session.was_paused && !paused)
        memcpy(stcc_driving, paused_driving, sizeof paused_driving);
    stcc_session.was_paused = stcc_session.paused;

    /* The first player's menu can change the second player's eligibility. */
    update_player(0, true);
    update_player(1, stcc_session.paired_active);
    if (!paused && stcc_session.paused)
        memcpy(paused_driving, stcc_driving, sizeof paused_driving);
}

void stcc_reset_race_controls(void) {
    stcc_track_scene.active = false;
    stcc_session.local_player_count = 1;
    stcc_run.pause_allowed = false;
    stcc_session.replay_mode = STCC_REPLAY_OFF;
    stcc_run.input_delay = 0;
    stcc_session.championship_ending = false;
    stcc_timing.flipped = false;
    stcc_playback.active = 0;
    stcc_result_ui.replay_blocked = false;
    stcc_session.scores_active = false;
    stcc_run.special_player = 0;
    stcc_session.view_suspended = false;
    stcc_result_ui.replay_used = false;
}

void stcc_exit_to_title(void) {
    stcc_set_presentation(false);
    if (stcc_session.race_entered) {
        stcc_session.scene = STCC_SCENE_TITLE;
        stcc_session.phase = STCC_SESSION_BEGIN;
        if (stcc_session.paused) {
            stcc_trigger_sound(3);
            stcc_trigger_sound(0);
        }
        stcc_session.paused = false;
        stcc_session.pause_player = UINT8_MAX;
        stcc_restore_replay_car();
        stcc_reset_race_controls();
    }
}
