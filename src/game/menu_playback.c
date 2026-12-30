#include "geometry_view.h"
#include "race_ranking.h"
#include "fixed_point.h"
#include "session_control.h"
#include "race_options.h"
#include "sound_events.h"
#include "race_assets.h"
#include "attract_ranking.h"
#include "attract_controller.h"
#include "image_queue.h"
#include "menu_playback.h"
#include "menu.h"
#include "race_records.h"
#include "scene_playback.h"
#include "fixed_trig.h"
#include "display.h"
#include "game_error.h"
#include "vehicle_body.h"
#include "vehicle_pose.h"
#include "vehicle_ai.h"
#include "vehicle_draw.h"
#include "race_vehicle_setup.h"
#include "starting_path.h"
#include "effect_nodes.h"
#include "model_owners.h"
#include "model_geometry.h"
#include "render.h"
#include "track_scene.h"
#include "matrix.h"
#include "math3d.h"
#include "sky.h"
#include "view_direction.h"
#include <string.h>

#include "menu_camera_presets.inc"

typedef struct {
    uint16_t ticks;
    uint16_t duration;
    uint8_t displacement[2];
    uint8_t subject;
} RecordedDynamicPreset;

typedef struct {
    uint16_t ticks;
    uint8_t subjects[2];
    uint8_t offsets[2];
} RecordedPairPreset;

typedef struct {
    uint16_t ticks, duration, scale;
} RecordedCameraPreset;

#include "recorded_camera_presets.inc"

/* The ranking reel opens on the lead car, then travels down the grid
 * on ten splines and back along eight. */
enum {
    FIRST_FORWARD = 1,
    FIRST_REVERSE = 11,
    END_OF_REEL = 19
};

/* The third film starts with orbit steps that continue the preceding
 * film's camera. Only explicit setup commands reset these angles. */
static struct {
    uint32_t position[3], radius[3], rotation[3], speed;
} orbit;

static void begin_orbit(uint32_t pitch, uint32_t roll, uint32_t vertical_radius) {
    orbit.position[1] = 0x10000;
    orbit.radius[0] = 0x20000;
    orbit.radius[1] = vertical_radius;
    orbit.radius[2] = 0xfffc0000;
    orbit.rotation[0] = pitch;
    orbit.rotation[1] = 0;
    orbit.rotation[2] = roll;
    orbit.speed = 0x45a;
}

typedef enum {
    REC_END,
    REC_BEGIN,
    REC_STEP
} RecordedOperation;

typedef enum {
    REC_UNCHANGED,
    REC_RED,
    REC_GREEN,
    REC_BLUE,
    REC_CLEAR
} RecordedColor;

typedef struct {
    uint8_t operation, family, preset, color;
} RecordedCommand;

#include "recorded_sequences.inc"

typedef struct DemoFilm {
    unsigned course, cars, overlay_start;
    const RecordedCommand *sequence;
    size_t command_count;
    const uint32_t (*anchors)[3];
    size_t anchor_count;
    const RecordedCameraPreset *shots;
    size_t shot_count;
} DemoFilm;

#define COUNT(a) (sizeof(a) / sizeof((a)[0]))

static const DemoFilm films[] = {[STCC_DEMO_FIRST] =
                                     {
                                         1,
                                         4,
                                         74,
                                         recorded_sequence_primary,
                                         COUNT(recorded_sequence_primary),
                                         recorded_anchors_primary,
                                         COUNT(recorded_anchors_primary),
                                         recorded_primary,
                                         COUNT(recorded_primary),
                                     },
                                 [STCC_DEMO_SECOND] =
                                     {
                                         2,
                                         5,
                                         10,
                                         recorded_sequence_secondary,
                                         COUNT(recorded_sequence_secondary),
                                         recorded_anchors_secondary,
                                         COUNT(recorded_anchors_secondary),
                                         recorded_secondary,
                                         COUNT(recorded_secondary),
                                     },
                                 [STCC_DEMO_THIRD] = {
                                     3,
                                     4,
                                     64,
                                     recorded_sequence_tertiary,
                                     COUNT(recorded_sequence_tertiary),
                                     recorded_anchors_tertiary,
                                     COUNT(recorded_anchors_tertiary),
                                     recorded_tertiary,
                                     COUNT(recorded_tertiary),
                                 }};

bool stcc_trackside_camera(unsigned family, unsigned index, uint32_t position[3], uint32_t *scale) {
    if (family >= COUNT(films) || index >= films[family].anchor_count)
        return false;

    const DemoFilm *film = &films[family];
    memcpy(position, film->anchors[index], sizeof film->anchors[index]);
    *scale = film->shots[index].scale;
    return true;
}

static struct {
    uint16_t scroll, split;
    bool visible, finished;
    unsigned phase, ticks;
} overlay;

static struct {
    unsigned phase, ticks, duration, subjects[2];
    StccDemoFrame frame;
    const DemoFilm *film;
    StccVehiclePose cars[5];
} recorded;

static struct {
    uint32_t position[3], scale;
} trackside;

static struct {
    unsigned elapsed;
    const uint32_t *offsets[2];
} tracking_pair;

enum {
    PAIR_TICKS = 50
};

static struct {
    unsigned shot, ticks, duration, elapsed;
    StccDemoRanking ranking;
    StccDemoFrame frame;
    const StccVehiclePose *subjects[4];
    const uint32_t *offsets[4];
} playback;

static void initialize_projection(void) {
    stcc_session.view_scale.horizontal = 0x88cccd;
    stcc_session.view_scale.vertical = stcc_options.alternate_camera == 1 ? 0x95a000 : 0x720000;
}

static void camera_point(uint32_t out[3], const StccVehiclePose *car, const uint32_t offset[3]) {
    if (!car || !offset)
        stcc_fatal("Missing attract camera control point");

    uint32_t rotation[12];
    stcc_matrix_from_rotation(rotation, car->rotation);
    stcc_transform_vector(out, rotation, offset);
    for (unsigned i = 0; i < 3; ++i)
        out[i] += car->position[i];
}

static void initialize_grid(void) {
    static const uint8_t codes[] = {0, 2, 4, 6};
    unsigned i;
    stcc_session.view[0].active = true;
    stcc_session.race_index = UINT32_MAX;
    stcc_prepare_rolling_grid(STCC_RANKING_GRID);
    stcc_start_lead_car();

    for (i = 0; i < 8; ++i) {
        StccVehiclePose *values = &stcc_grid.body[i].pose;
        StccVehicleBody *vehicle = &stcc_grid.body[i];
        stcc_place_grid_car(values, i);
        values->kind = codes[i & 3u];
        values->slot = (uint8_t)i;
        values->entity = (uint8_t)i;
        stcc_setup_opponent(vehicle);
        stcc_prepare_starting_car(vehicle);
    }
    stcc_session.player_status[0] = STCC_DRIVER_ROLLING_START;
}

void stcc_begin_ranking_demo(void) {
    initialize_projection();
    stcc_session.race_index = 0;
    stcc_load_lead_car();
    stcc_prepare_race(1);
    stcc_effects_reset();
    initialize_grid();
    memset(&playback, 0, sizeof playback);
}

static void draw_grid(void) {
    struct CarDepth {
        StccVehiclePose *car;
        int32_t depth;
    } order[8];

    stcc_advance_grid();
    const uint32_t *matrix = stcc_current_matrix();
    for (unsigned i = 0; i < 8; ++i) {
        StccVehicleBody *body = &stcc_grid.body[i];

        order[i].car = &body->pose;
        order[i].depth = stcc_i32(stcc_q16_dot(matrix + 8, body->pose.position) + matrix[11]);
    }

    /* Keep the original pairwise ordering, including equal depths. */
    for (unsigned i = 0; i < 7; ++i) {
        for (unsigned j = i + 1; j < 8; ++j) {
            if (order[i].depth > order[j].depth) {
                struct CarDepth swap = order[i];
                order[i] = order[j];
                order[j] = swap;
            }
        }
    }

    unsigned drawn = 0;
    for (unsigned i = 0; i < 8; ++i) {
        if (order[i].depth < 0)
            continue;

        StccVehiclePose *car = order[i].car;
        car->display_kind = car->kind;
        stcc_draw_vehicle(car, drawn < 2);
        ++drawn;
    }

    for (unsigned i = 0; i < 8; ++i)
        stcc_step_opponent(&stcc_grid.body[i]);
}

/* The opening camera zooms toward the lead car from a fixed anchor. */
static void fixed_camera(void) {
    uint32_t translation[3] = {0, 0, 0}, scale;
    const StccVehiclePose *subject = playback.subjects[0];
    if (!subject)
        stcc_fatal("Missing lead car for opening camera");

    const uint32_t *position = subject->position;
    ++playback.ticks;
    stcc_scene_identity();
    scale = stcc_q16_mul(playback.ticks << 16, 0x106) + 0x51eb;
    const uint32_t to_anchor[3] = {
        -0x1180000u - position[0], 0x20000u - position[1], -0x1ccccu - position[2]};
    translation[2] = stcc_q16_mul(0u - stcc_vector_length(to_anchor), scale);
    stcc_scene_translate(translation);
    stcc_aim_camera((uint32_t[]){position[0] + 0x1180000, 0, position[2] + 0x1cccc});
    translation[0] = 0x1180000;
    translation[1] = 0xfffe0000;
    translation[2] = 0x1cccc;
    stcc_scene_translate(translation);
}

/* Truncate each XZ product before adding. Height and orientation interpolate
 * between the two inner cars of the four-point spline. */
static void spline_camera(bool reverse) {
    uint32_t points[4][3], heading[3], translation[3] = {0}, weights[4], phase;
    unsigned i, j, index;
    if (!stcc_q16_divide(&phase, playback.ticks << 16, playback.duration << 16) || phase > 0x10000u)
        stcc_fatal("Invalid menu camera spline duration");

    ++playback.ticks;
    for (i = 0; i < 4; ++i)
        camera_point(points[i], playback.subjects[i], playback.offsets[i]);

    stcc_spline_weights(phase & 0xffffu, weights);
    index = phase >> 16;
    /* At exactly 1.0 the fourth weight is zero. The original's unused fifth
     * stack point contributes zero; no out-of-bounds C read is necessary. */
    for (i = 0; i < 4; ++i)
        if (weights[i]) {
            translation[0] -= stcc_q16_mul(weights[i], points[index + i][0]);
            translation[2] -= stcc_q16_mul(weights[i], points[index + i][2]);
        }

    for (j = 0; j < 3; ++j) {
        uint32_t from = playback.subjects[1]->velocity[j];
        uint32_t to = playback.subjects[2]->velocity[j];
        heading[j] = stcc_q16_mul(phase, from - to) - from;
        if (reverse)
            heading[j] = 0u - heading[j];
    }
    stcc_scene_identity();
    stcc_aim_camera(heading);
    translation[1] = 0u - (points[1][1] + stcc_q16_mul(points[2][1] - points[1][1], phase));
    stcc_scene_translate(translation);
}

static void begin_spline(bool reverse, unsigned index) {
    if (index >= (reverse ? 9u : 10u))
        stcc_fatal("Invalid menu camera preset");

    const MenuCameraPreset *preset = reverse ? &reverse_presets[index] : &forward_presets[index];
    for (unsigned i = 0; i < 4; ++i) {
        unsigned source = reverse ? 3 - i : i;
        unsigned subject = preset->subjects[source];
        playback.subjects[i] = subject < 8 ? &stcc_grid.body[subject].pose : &stcc_lead_car;
        playback.offsets[i] = menu_camera_offsets[preset->offsets[source]];
    }

    playback.ticks = 0;
    playback.duration = preset->duration;
}

static void begin_fixed_camera(void) {
    const FixedCameraPreset *preset = &fixed_presets[0];
    playback.subjects[0] = &stcc_lead_car;
    playback.ticks = preset->ticks;
    playback.duration = preset->duration;
    uint32_t angle = camera_displacements[preset->rotation];
    begin_orbit(angle, angle, 0);
}

StccDemoFrame stcc_update_ranking_demo(void) {
    stcc_apply_view_scale();

    if (!stcc_session.interactive && playback.ranking.phase != STCC_RANK_IDLE)
        stcc_update_demo_ranking(&playback.ranking);
    if (!playback.elapsed) {
        stcc_trigger_sound(stcc_progression.pc_progress >= 1 ? 0x7d : 0x24);
    }

    if (!stcc_session.interactive && playback.elapsed >= 390) {
        if (playback.elapsed < 540)
            stcc_queue_image(87, 0, 0);
        else if (playback.elapsed < 690)
            stcc_queue_image(88, 0, 0);
        else if (playback.elapsed < 900)
            stcc_queue_image(89, 0, 0);
    }
    if (playback.elapsed == 630)
        playback.frame.reveal = true;

    if (playback.shot == END_OF_REEL) {
        playback.frame.finished = true;
        stcc_lead_animation = STCC_LEAD_RELEASING;
        return playback.frame;
    }

    if (!playback.shot) {
        if (!playback.ticks)
            begin_fixed_camera();
        fixed_camera();
    } else {
        bool reverse = playback.shot >= FIRST_REVERSE;
        if (!playback.ticks) {
            unsigned index = reverse ? END_OF_REEL - playback.shot : playback.shot - FIRST_FORWARD;
            begin_spline(reverse, index);
        }
        spline_camera(reverse);
    }

    if (playback.elapsed == 900 || playback.ticks >= playback.duration) {
        ++playback.shot;
        playback.ticks = 0;
    }

    stcc_draw_course(STCC_COURSE_DRIVING);
    draw_grid();
    stcc_update_sky(0);
    ++playback.elapsed;
    return playback.frame;
}

typedef enum {
    CAMERA_TRACKSIDE,
    CAMERA_PAIR,
    CAMERA_ORBIT
} RecordedView;

static void trackside_view(const StccVehiclePose *car) {
    uint32_t direction[3], translation[3] = {0};
    for (unsigned i = 0; i < 3; ++i)
        direction[i] = car->position[i] - trackside.position[i];

    translation[2] = stcc_q16_mul(0u - stcc_vector_length(direction), trackside.scale);
    stcc_scene_translate(translation);
    stcc_aim_camera(direction);

    for (unsigned i = 0; i < 3; ++i)
        translation[i] = 0u - trackside.position[i];
    stcc_scene_translate(translation);
}

static void pair_view(const StccVehiclePose *first, const StccVehiclePose *second) {
    uint32_t phase, start[3], end[3], translation[3], direction[3];
    if (!stcc_q16_divide(&phase, tracking_pair.elapsed << 16, PAIR_TICKS << 16))
        stcc_fatal("Invalid camera interpolation duration");
    if (tracking_pair.elapsed < PAIR_TICKS)
        ++tracking_pair.elapsed;

    camera_point(start, first, tracking_pair.offsets[0]);
    camera_point(end, second, tracking_pair.offsets[1]);

    for (unsigned i = 0; i < 3; ++i) {
        direction[i] =
            stcc_q16_mul(first->velocity[i] - second->velocity[i], phase) - first->velocity[i];
        translation[i] = 0u - (start[i] + stcc_q16_mul(end[i] - start[i], phase));
    }
    stcc_aim_camera(direction);
    stcc_scene_translate(translation);
}

static void orbit_view(const StccVehiclePose *car) {
    uint32_t translation[3];
    for (unsigned i = 0; i < 3; ++i) {
        orbit.rotation[i] = stcc_wrap_angle(orbit.rotation[i] + orbit.speed);
        uint32_t offset = i == 2 ? stcc_scaled_cos(orbit.rotation[i], orbit.radius[i])
                                 : stcc_scaled_sin(orbit.rotation[i], orbit.radius[i]);
        translation[i] = 0u - (offset + orbit.position[i]);
    }

    stcc_orbit_vehicle(car, translation);
}

void stcc_begin_recorded_demo(StccDemo demo) {
    if ((unsigned)demo >= COUNT(films))
        stcc_fatal("Unknown recorded attract mode");

    const DemoFilm *film = &films[demo];
    initialize_projection();
    stcc_session.race_index = UINT32_MAX;
    stcc_prepare_race(film->course);
    stcc_load_attract_playback(film->course);
    stcc_effects_reset();
    recorded.film = film;
    recorded.ticks = 0;
    recorded.phase = 0;
    recorded.frame = (StccDemoFrame){0};
    recorded.duration = 0;
    recorded.subjects[0] = 0;
}

/* The tertiary film has fourteen extra shots with an explicit subject
 * and anchor. The other shots use a regular grid of car and anchor pairs. */
static void begin_trackside(unsigned family, unsigned index) {
    const DemoFilm *film = &films[family];
    if (index >= film->shot_count)
        stcc_fatal("Invalid recorded trackside shot");

    unsigned anchor = index / film->cars;
    unsigned subject = index % film->cars;

    if (family == 2 && index >= 28) {
        anchor = recorded_tertiary_tail[index - 28][0];
        subject = recorded_tertiary_tail[index - 28][1];
    }
    if (anchor >= film->anchor_count)
        stcc_fatal("Invalid recorded camera anchor");

    const RecordedCameraPreset *preset = &film->shots[index];
    recorded.subjects[0] = subject;
    recorded.ticks = preset->ticks;
    recorded.duration = preset->duration;
    memcpy(trackside.position, film->anchors[anchor], sizeof trackside.position);
    trackside.position[1] += family == 1 ? 0x3b333 : 0x33333;
    trackside.scale = preset->scale - (family == 2 ? 0x1999u : 0u);
}

static RecordedView begin_shot(unsigned family, unsigned index) {
    RecordedView view;

    if (family < COUNT(films)) {
        begin_trackside(family, index);
        view = CAMERA_TRACKSIDE;
    } else if (family == 3) {
        if (index >= COUNT(recorded_pairs))
            stcc_fatal("Invalid recorded pair preset");
        const RecordedPairPreset *preset = &recorded_pairs[index];
        for (unsigned i = 0; i < 2; ++i) {
            recorded.subjects[i] = preset->subjects[i];
            tracking_pair.offsets[i] = recorded_pair_offsets[preset->offsets[i]];
        }
        tracking_pair.elapsed = 0;
        recorded.ticks = preset->ticks;
        recorded.duration = preset->ticks + PAIR_TICKS;
        view = CAMERA_PAIR;
    } else {
        if (family > 5 || index >= COUNT(recorded_dynamic))
            stcc_fatal("Invalid recorded orbit preset");
        const RecordedDynamicPreset *preset = &recorded_dynamic[index];
        recorded.subjects[0] = preset->subject;
        recorded.ticks = preset->ticks;
        recorded.duration = preset->duration + 1u;

        /* The tertiary script overrides the pitch of its fourth orbit. */
        unsigned pitch = family == 5 && index == 3 ? 4 : preset->displacement[0];
        begin_orbit(
            camera_displacements[pitch], camera_displacements[preset->displacement[1]], 0xffff0000);
        view = CAMERA_ORBIT;
    }

    ++recorded.phase;
    return view;
}

void stcc_stop_demo_logo(void) {
    overlay.visible = false;
}

static void begin_overlay(void) {
    overlay.phase = 0;
    overlay.ticks = 0;
    overlay.finished = false;
    if (!stcc_session.interactive) {
        overlay.scroll = 0;
        overlay.visible = false;
        overlay.split = 0;
    }
}

static void step_overlay(void) {
    unsigned ticks = overlay.ticks;
    if (overlay.phase) {
        if (stcc_current_demo() != STCC_DEMO_SECOND && overlay.split)
            stcc_queue_rows(75, 0, 130, 0, 220);

        if (ticks < 22) {
            stcc_queue_rows(131, 0, 0, 0, 240 - overlay.split);
            stcc_queue_rows(131, 0, 240 + overlay.split, 0, 240 - overlay.split);
            if (overlay.split + 11 < 110 && ticks > 0)
                overlay.split += 11;
        }

        if (ticks > 10)
            stcc_queue_image(77, ticks < 21 ? (21 - ticks) * 60 : 0, 130);
        if (ticks > 21) {
            stcc_queue_rows(52, 0, 0, 0, 130);
            stcc_queue_rows(52, 0, 350, 350, 130);
        }
        if (ticks > 31)
            ++overlay.phase;
    }

    if (ticks == 138)
        stcc_set_presentation(true);
    stcc_geometry_set_focal_length(0xefff10);

    switch (overlay.phase) {
    case 0:
        overlay.visible = true;
        if (++overlay.ticks > 209) {
            overlay.visible = false;
            ++overlay.phase;
            overlay.ticks = 0;
        }
        break;
    case 1:
    case 2:
        ++overlay.ticks;
        break;
    case 3:
        overlay.finished = true;
        break;
    }
}

void stcc_draw_demo_logo(void) {
    if (!overlay.visible)
        return;

    static const int source_y[] = {0, 720, 360};
    int x = -stcc_i16(overlay.scroll);
    overlay.scroll += 68;

    /* The logo consists of three strips from the same twenty sprite sheets. */
    for (unsigned strip = 0; strip < 3; ++strip) {
        for (int image = 90; image < 110 && x < 640; ++image, x += 240)
            stcc_queue_rows(image, x, 0, source_y[strip], 480);
    }
    for (int tail = 0; tail < 3 && x < 640; ++tail, x += 240)
        stcc_queue_image(110, x, 0);
}

static void recorded_color(RecordedColor color) {
    switch (color) {
    case REC_UNCHANGED:
        break;
    case REC_CLEAR:
        if (!stcc_menu.title_shade)
            stcc_select_color_filter(STCC_FILTER_FULL);
        break;
    case REC_RED:
        stcc_select_color_filter(STCC_FILTER_RED);
        break;
    case REC_GREEN:
        stcc_select_color_filter(STCC_FILTER_GREEN);
        break;
    case REC_BLUE:
        stcc_select_color_filter(STCC_FILTER_BLUE);
        break;
    }
}

/* Read each pose once. The camera sees the original pose, while the
 * cars are drawn with the recording's suspension correction. */
static void draw_recording(RecordedView view) {
    unsigned count = recorded.film->cars;
    if (recorded.subjects[0] >= count || (view == CAMERA_PAIR && recorded.subjects[1] >= count))
        stcc_fatal("Invalid recorded camera subject");

    for (unsigned i = 0; i < count; ++i)
        stcc_sample_recording(&recorded.cars[i], i, recorded.ticks);

    const StccVehiclePose *car = &recorded.cars[recorded.subjects[0]];
    stcc_apply_view_scale();
    stcc_push_matrix();
    stcc_scene_identity();
    switch (view) {
    case CAMERA_TRACKSIDE:
        trackside_view(car);
        break;
    case CAMERA_PAIR:
        pair_view(car, &recorded.cars[recorded.subjects[1]]);
        break;
    case CAMERA_ORBIT:
        orbit_view(car);
        break;
    default:
        stcc_fatal("Invalid recorded camera view");
    }

    stcc_draw_course(STCC_COURSE_DRIVING);
    stcc_update_sky(0);
    for (unsigned i = 0; i < count; ++i) {
        StccVehiclePose *vehicle = &recorded.cars[i];
        if (i == 4)
            vehicle->kind = 6;
        vehicle->display_kind = vehicle->kind;

        for (unsigned wheel = 0; wheel < 4; ++wheel)
            vehicle->height[wheel] -= 0x2e14;
        vehicle->position[1] += 0x2e14;
        stcc_draw_vehicle(vehicle, 1);
    }
    stcc_pop_matrix();
}

StccDemoFrame stcc_update_recorded_demo(void) {
    if (!recorded.film || recorded.phase >= recorded.film->command_count)
        stcc_fatal("Invalid recorded camera sequence");

    if (recorded.phase == recorded.film->overlay_start) {
        stcc_effects_reset();
        begin_overlay();
        recorded.frame.reveal = true;
    }

    const RecordedCommand *command = &recorded.film->sequence[recorded.phase];
    if (command->operation == REC_END) {
        if (overlay.finished) {
            recorded.ticks = 0;
            recorded.phase = 0;
            recorded.frame.finished = true;
        }
    } else {
        recorded_color(command->color);
        RecordedView view = command->operation == REC_BEGIN
                                ? begin_shot(command->family, command->preset)
                                : (RecordedView)command->family;
        draw_recording(view);
        if (++recorded.ticks >= recorded.duration)
            ++recorded.phase;
    }

    if (recorded.phase > recorded.film->overlay_start) {
        stcc_apply_view_scale();
        step_overlay();
    }
    return recorded.frame;
}
