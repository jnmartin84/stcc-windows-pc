#include "geometry_view.h"
#include "render.h"
#include "asset_path.h"
#include "fixed_point.h"
#include "display.h"
#include "timer.h"
#include "player_input.h"
#include "session_control.h"
#include "race_options.h"
#include "installation.h"
#include "sound_events.h"
#include "race_assets.h"
#include "media.h"
#include "race_rules.h"
#include "race_resources.h"
#include "effect_nodes.h"
#include "track_scene.h"
#include "vehicle_tuning.h"
#include "palette.h"
#include "images.h"
#include "image_queue.h"
#include "image_present.h"
#include "mrg.h"
#include "bitmap_resources.h"
#include "hardware_renderer.h"
#include <stdlib.h>
#include <string.h>

#include "game_error.h"

typedef struct RacePaths {
    const char *file[2]; /*320/640*/
} RacePaths;

static const RacePaths card_paths[2] = {{{"Res_Usa/EYECT_XE.MRG", "Res_Usa/EYECT_E.MRG"}},
                                        {{"Res_Jpn/EYECAT_X.MRG", "Res_Jpn/EYECATCH.MRG"}}};
static const RacePaths championship_paths[2] = {{{"Res_Usa/CHAMP_XE.MRG", "Res_Usa/CHAMP_E.MRG"}},
                                                {{"Res_Jpn/CHAMP_X.MRG", "Res_Jpn/CHAMP.MRG"}}};
static const RacePaths versus_paths[2] = {{{"Res_Usa/VSGAM_XE.MRG", "Res_Usa/VSGAM_E.MRG"}},
                                          {{"Res_Jpn/VSGAME_X.MRG", "Res_Jpn/VSGAME.MRG"}}};
static const RacePaths time_attack_paths[2] = {{{"Res_Usa/TA_XE.MRG", "Res_Usa/TA_E.MRG"}},
                                               {{"Res_Jpn/TA_X.MRG", "Res_Jpn/TA.MRG"}}};
static const char *const sky_paths16[2][9] = {{"Bg/Mode16/SKY_QX.BMP",
                                               "Bg/Mode16/SKY_X.BMP",
                                               "Bg/Mode16/SKY_ST2X.BMP",
                                               "Bg/Mode16/SKY_ST3X.BMP",
                                               "Bg/Mode16/SKY_QX.BMP",
                                               "Bg/Mode16/SKY_SS2X.BMP",
                                               "Bg/Mode16/SKY_SS3X.BMP",
                                               "Bg/Mode16/SKY_EXX.BMP",
                                               "Bg/Mode16/SKY_NEWX.BMP"},
                                              {"Bg/Mode16/SKY_Q.BMP",
                                               "Bg/Mode16/SKY.BMP",
                                               "Bg/Mode16/SKY_ST2.BMP",
                                               "Bg/Mode16/SKY_ST3.BMP",
                                               "Bg/Mode16/SKY_Q.BMP",
                                               "Bg/Mode16/SKY_SS2.BMP",
                                               "Bg/Mode16/SKY_SS3.BMP",
                                               "Bg/Mode16/SKY_EX.BMP",
                                               "Bg/Mode16/SKY_NEW.BMP"}};
static const char *const special_sky16[2] = {"Bg/Mode16/SKY_NW2X.BMP", "Bg/Mode16/SKY_NEW2.BMP"};
static const char *const sky_paths8[2][9] = {{"Bg/SKY_QX.BMP",
                                              "Bg/SKY_X.BMP",
                                              "Bg/SKY_ST2X.BMP",
                                              "Bg/SKY_ST3X.BMP",
                                              "Bg/SKY_QX.BMP",
                                              "Bg/SKY_SS2X.BMP",
                                              "Bg/SKY_SS3X.BMP",
                                              "Bg/SKY_EXX.BMP",
                                              "Bg/SKY_NEWX.BMP"},
                                             {"Bg/SKY_Q.BMP",
                                              "Bg/SKY.BMP",
                                              "Bg/SKY_ST2.BMP",
                                              "Bg/SKY_ST3.BMP",
                                              "Bg/SKY_Q.BMP",
                                              "Bg/SKY_SS2.BMP",
                                              "Bg/SKY_SS3.BMP",
                                              "Bg/SKY_EX.BMP",
                                              "Bg/SKY_NEW.BMP"}};
static const char *const special_sky8[2] = {"Bg/SKY_NW2X.BMP", "Bg/SKY_NEW2.BMP"};

static void clear_images(void) {
    stcc_clear_images();
    stcc_reset_sprites();
}

void stcc_load_staff(void) {
    clear_images();
    const char *sheet =
        stcc_display_format().width == 320 ? "Resource/STAFF_X.MRG" : "Resource/STAFF.MRG";
    stcc_load_sheet(sheet, 0, 0, 1);
}

typedef struct ChallengeCard {
    unsigned background, notice;
    int x;
} ChallengeCard;

/* Calendar notices depend on the local standard time zone and the active
 * layout. A zero notice leaves the card background unobstructed. */
static ChallengeCard challenge_card(StccGameMode mode, unsigned course) {
    static const int notice_x[2][5] = {{96, 120, 120, 120, 120}, {96, 96, 96, 96, 8}};
    const int *x = notice_x[stcc_options.alternate_layout != 0];
    int zone = stcc_options.timezone;
    switch (mode) {
    case STCC_MODE_MIRROR_CHALLENGE:
        return (ChallengeCard){6, zone >= 8 ? 17 : 0, x[0]};
    case STCC_MODE_PYLON_CHALLENGE:
        if (course >= 5)
            stcc_fatal("Pylon challenge course exceeds the notice table");
        return (ChallengeCard){course + 6, zone < 20 ? 17 + course : 0, x[course]};
    case STCC_MODE_REVERSE_CHALLENGE:
        return (ChallengeCard){10, zone < 11 ? 24 : 0, x[4]};
    default:
        stcc_fatal("Missing challenge card");
    }
}

static void draw_challenge_card(const char *file, StccGameMode mode, unsigned course) {
    ChallengeCard card = challenge_card(mode, course);
    StccImageRun runs[] = {{card.background, card.background, 1}, {card.notice, card.notice, 1}};
    stcc_load_sheet_runs(file, runs, card.notice ? 2 : 1);
    stcc_queue_rows(card.background, 0, 0, 0, 480);
    if (card.notice)
        stcc_queue_rows(card.notice, card.x, 112, 0, 64);
}

static void draw_course_card(const char *file, unsigned course, uint32_t laps) {
    unsigned background = course > 3 ? course - 3 : course;
    unsigned label = stcc_session.race_modifier && course ? course + 9 : course + 12;
    StccImageRun runs[] = {{background, background, 1}, {label, label, 1}, {11, 11, 1}};
    stcc_load_sheet_runs(file, runs, 3);
    stcc_queue_rows(background, 0, 0, 0, 480);
    if (stcc_japanese && course != 7 && stcc_options.game_mode != STCC_MODE_EXHIBITION)
        stcc_queue_rows(label, 348, 216, 0, 80);

    /* The final two glyphs form the unlimited-laps indicator. */
    unsigned leading = laps == UINT32_MAX ? 10 : (stcc_i32(laps) / 10) & 15;
    unsigned trailing = laps == UINT32_MAX ? 11 : (stcc_i32(laps) % 10) & 15;
    if (leading)
        stcc_queue_tile(leading == 10 ? 344 : 352, 315, 11, leading, 72);
    stcc_queue_tile(416, 315, 11, trailing, 72);
}

void stcc_show_race_card(unsigned course, uint32_t laps) {
    stcc_require_race_media();

    stcc_enter_race_display(false);
    stcc_clear_backdrop();
    clear_images();
    const char *file = card_paths[stcc_japanese].file[stcc_display_format().width == 640];
    StccGameMode mode = stcc_options.game_mode;
    if (stcc_is_challenge(mode))
        draw_challenge_card(file, mode, course);
    else
        draw_course_card(file, course, laps);

    stcc_set_presentation(true);
    stcc_clear_frames();
    stcc_apply_palette();
    const StccFrameSurface *frame = stcc_draw_surface();
    if (frame) {
        stcc_present_sprites(frame, &stcc_sprites);
        stcc_present_frame();
    }
    stcc_set_presentation(false);
    stcc_clear_backdrop();
    stcc_release_images(0, 26);
    stcc_reset_sprites();

    if (stcc_is_challenge(mode)) {
        for (unsigned elapsed = 0; elapsed < 150; elapsed += 2) {
            stcc_wait_menu_ticks(2);
            if (stcc_player_inputs[0].pressed & STCC_MENU_START)
                break;
        }
    }
}

static void load_sky(unsigned course, StccDisplayMode display) {
    bool special = !stcc_session.paired_active && stcc_session.interactive &&
                   stcc_options.game_mode == STCC_MODE_MIRROR_CHALLENGE;
    bool rgb = display.pixel_bytes == 2;
#ifdef STCC_DREAMCAST
    /* The 320-wide artwork fits in a 512x256 texture on the console. */
    unsigned scale = 0;
#else
    unsigned scale = display.width == 640;
#endif
    stcc_clear_backdrop();
    const char *name;
    if (special)
        name = rgb ? special_sky16[scale] : special_sky8[scale];
    else {
        if (course >= 9)
            stcc_fatal("Race sky index exceeds the course table");
        name = rgb ? sky_paths16[scale][course] : sky_paths8[scale][course];
    }

    char *path = stcc_asset_path(STCC_DATA_DIR, name);
    if (!path)
        stcc_fatal("Sky path allocation failed");
    StccBitmap image;
    const char *error = stcc_load_bitmap(path, stcc_display.format, &image);
    free(path);
    if (error)
        stcc_fatal(error);

    stcc_use_sky(image.pixels, image.bytes, image.width, image.height, display.pixel_bytes);
}

void stcc_load_race_art(unsigned course) {
    StccDisplayMode display = stcc_display_format();
    load_sky(course, display);
    clear_images();
    if (!stcc_session.interactive)
        return;

    const RacePaths *paths;
    unsigned count;
    if (stcc_session.paired_active) {
        paths = &versus_paths[stcc_japanese];
        count = 90;
    } else if (stcc_options.game_mode == STCC_MODE_TIME_TRIAL ||
               stcc_options.game_mode == STCC_MODE_RIVAL) {
        paths = &time_attack_paths[stcc_japanese];
        count = 92;
    } else {
        paths = &championship_paths[stcc_japanese];
        count = 93;
    }

    StccArchive archive;
    if (!stcc_archive_open_data(&archive, paths->file[display.width == 640]))
        stcc_fatal(stcc_archive_error());

    /* VSGAM_E.MRG has 89 images. Its last entry fills two HUD slots. */
    const char *error = NULL;
    StccArchiveEntry entry = {0};
    for (unsigned slot = 0; slot < count; ++slot) {
        if (slot < archive.count && !stcc_archive_read(&archive, slot, &entry)) {
            error = stcc_archive_error();
            break;
        }
        if (!entry.data || !stcc_decode_image(slot, entry.data, entry.bytes)) {
            error = entry.data ? stcc_image_error() : "Race HUD has no images";
            break;
        }
    }
    stcc_archive_close(&archive);
    if (error)
        stcc_fatal(error);
}

void stcc_prepare_race(unsigned course) {
    stcc_race.participant_count = 0;
    if (stcc_session.interactive) {
        stcc_session.view[0].active = false;
        if (stcc_session.paired_active)
            stcc_session.view[1].active = false;
    }
    stcc_set_view_scale(stcc_session.paired_active ? STCC_DEFAULT_FOCAL_LENGTH / 2
                                                   : STCC_DEFAULT_FOCAL_LENGTH);
    stcc_effects_reset();

    if (stcc_session.interactive && !stcc_session.championship_ending) {
        stcc_reset_sounds();
        if (stcc_race.card_prepared)
            stcc_race.card_prepared = false;
        else
            stcc_show_race_card(course, stcc_race.course.laps);
    }
#ifdef STCC_DREAMCAST
    /* Keep the menu pixels for the return trip but give their VRAM to the course. */
    stcc_drop_sprite_textures();
#endif
    stcc_load_race_resources(course);
    stcc_begin_course(course);
    if (!stcc_session.championship_ending)
        stcc_load_race_art(course);
    stcc_vehicle_set_race_scales();
}
