#include "asset_path.h"
#include "file_bytes.h"
#include "fixed_point.h"
#include "track_guide.h"
#include "track_objects.h"
#include "session_control.h"
#include "starting_path.h"
#include "effect_nodes.h"
#include "vehicle_effects.h"
#include "track_scene.h"
#include "scene_frame.h"
#include "game_error.h"
#include "matrix.h"
#include "math3d.h"
#include "model_geometry.h"
#include "model_owners.h"
#include "timer.h"
#include "race_ranking.h"
#include "vehicle_pose.h"
#include "vehicle_draw.h"
#include "track_resources.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct TrackArea {
    uint32_t corners[4][2], direction[3];
} TrackArea;

enum {
    SECTOR_COUNT = 60,
    SECTIONS_PER_SECTOR = 5
};

/* Each view sees a consecutive run in one direction around the circuit.
 * Vehicles and scenery use the main view even when a mirror is present. */
typedef struct TrackRun {
    int first, step;
    unsigned count;
} TrackRun;

StccTrackScene stcc_track_scene;
static StccTrackCenter *centers;
static size_t center_count;
static TrackArea *areas;
static unsigned last_sector;
static TrackRun visible;

static int wrap_sector(int sector) {
    sector %= SECTOR_COUNT;
    return sector < 0 ? sector + SECTOR_COUNT : sector;
}

void stcc_release_track_layout(void) {
    free(areas);
    areas = NULL;
    free(centers);
    centers = NULL;
    center_count = 0;
    visible = (TrackRun){0};
}

static void load_areas(const char *name) {
    FILE *file = stcc_open_binary(name);
    if (!file)
        return;

    areas = malloc(SECTOR_COUNT * sizeof *areas);
    if (!areas) {
        fclose(file);
        stcc_fatal("Cannot allocate track areas");
    }
    for (unsigned i = 0; i < SECTOR_COUNT; ++i) {
        uint8_t record[48];
        if (fread(record, 1, sizeof record, file) != sizeof record) {
            fclose(file);
            stcc_fatal("Truncated track areas");
        }

        TrackArea *area = &areas[i];
        for (unsigned j = 0; j < 4; ++j) {
            area->corners[j][0] = stcc_read_le32(record + 8 * j);
            area->corners[j][1] = stcc_read_le32(record + 8 * j + 4);
        }
        for (unsigned axis = 0; axis < 3; ++axis)
            area->direction[axis] = stcc_read_le32(record + 32 + axis * 4);
    }
    bool complete = fgetc(file) == EOF && !ferror(file);
    if (fclose(file) || !complete)
        stcc_fatal("Invalid track area length");
}

void stcc_load_track_layout(const char *area_file, const char *center_file) {
    stcc_release_track_layout();
    load_areas(area_file);

    FILE *file = stcc_open_binary(center_file);
    if (!file)
        return;
    long length;
    if (fseek(file, 0, SEEK_END) || (length = ftell(file)) <= 0 || length % 24 ||
        (uint64_t)length / 24 > SIZE_MAX / sizeof *centers || fseek(file, 0, SEEK_SET)) {
        fclose(file);
        stcc_fatal("Invalid track centerline size");
    }

    center_count = (size_t)length / 24;
    centers = malloc(center_count * sizeof *centers);
    if (!centers) {
        fclose(file);
        stcc_fatal("Cannot allocate track centerline");
    }

    for (size_t i = 0; i < center_count; ++i) {
        uint8_t record[24];
        if (fread(record, 1, sizeof record, file) != sizeof record) {
            fclose(file);
            stcc_fatal("Truncated track centerline");
        }
        for (unsigned axis = 0; axis < 3; ++axis) {
            centers[i].origin[axis] = stcc_read_le32(record + 4 * axis);
            centers[i].direction[axis] = stcc_read_le32(record + 12 + 4 * axis);
        }
    }
    fclose(file);
}

/* Search the previous sector first, then alternate both directions.
 * A camera outside the course keeps its last sector. */
static unsigned find_sector(const uint32_t position[3]) {
    for (unsigned n = 0; n < SECTOR_COUNT; ++n) {
        int step = (int)(n + 1) / 2;
        if (n & 1)
            step = -step;
        unsigned candidate = wrap_sector((int)last_sector + step);
        const TrackArea *area = &areas[candidate];
        uint32_t relative[4][2];
        for (unsigned i = 0; i < 4; ++i) {
            relative[i][0] = area->corners[i][0] - position[0];
            relative[i][1] = area->corners[i][1] - position[2];
        }

        unsigned edge = 0;
        while (edge < 4 && stcc_i32(stcc_cross_high(relative[edge], relative[(edge + 1) % 4])) >= 0)
            ++edge;
        if (edge == 4) {
            last_sector = candidate;
            break;
        }
    }
    return last_sector;
}

const StccTrackCenter *stcc_track_center(uint32_t section) {
    if (!centers || section >= center_count)
        stcc_fatal("Track section has no centerline");
    return &centers[section];
}

static int camera_sector(uint32_t *alignment) {
    if (!areas)
        stcc_fatal("Track camera has no area resource");
    const uint32_t *matrix = stcc_current_matrix();
    uint32_t position[3];
    stcc_view_origin(position, matrix);
    memcpy(stcc_track_scene.camera_forward, matrix + 8, sizeof stcc_track_scene.camera_forward);

    unsigned sector = find_sector(position);
    *alignment = stcc_q16_dot(matrix + 8, areas[sector].direction);
    return sector;
}

void stcc_begin_course(unsigned course) {
    stcc_track_scene.course = course;
    stcc_track_scene.active = true;
    stcc_start_collision();
    last_sector = 0;
    if (stcc_track_guide)
        stcc_track_guide->active = true;
    stcc_prepare_rolling_grid(course);
    stcc_effects_reset();
    stcc_reset_vehicle_effects();
    stcc_reset_surface_effects();
    stcc_spawn_course_objects(course);
}

static bool contains(const TrackRun *run, int sector) {
    if ((unsigned)sector >= SECTOR_COUNT)
        return false;

    int distance = (sector - run->first) * run->step;
    if (distance < 0)
        distance += SECTOR_COUNT;
    return (unsigned)distance < run->count;
}

bool stcc_track_visible(uint32_t section) {
    return contains(&visible, stcc_i32(section) / SECTIONS_PER_SECTOR);
}

static void draw_nearby(const TrackRun *run, bool markers) {
    stcc_order_nearby_cars(0);
    unsigned cars = stcc_session.classified_count;
    if (cars <= 1)
        return;

    for (unsigned i = markers ? 0 : 1; i < cars; ++i) {
        const StccVehiclePose *car = stcc_grid.nearby[i];
        int sector = stcc_i16(car->section) / SECTIONS_PER_SECTOR;

        /* The six rear slots used the main view's count. The two spare
         * slots always held sector zero when the count exceeded six. */
        if (!contains(run, sector) && !(markers && visible.count > 6 && !sector))
            continue;

        if (markers)
            stcc_draw_vehicle_marker(car);
        else
            stcc_draw_optional_vehicle(car);
    }
}

static TrackRun visible_sectors(unsigned count) {
    uint32_t alignment;
    int sector = camera_sector(&alignment);
    int step = stcc_i32(alignment) < 0 ? -1 : 1;
    return (TrackRun){wrap_sector(sector - step), step, count};
}

static void draw_sectors(const TrackRun *run, StccCourseView view, bool middle_distance) {
    int sector = run->first;
    for (unsigned i = 0; i < run->count; ++i) {
        /* The first three pieces have the most detail. Only a full-size
         * single-player view uses the intermediate mesh for piece four. */
        unsigned model = 2;
        if (i < 3)
            model = view == STCC_COURSE_DRIVING ? 0 : 3;
        else if (i == 3 && middle_distance)
            model = 1;

        StccModelResource *resource = stcc_models.stage[model];
        if (!resource || !resource->anchors || (unsigned)sector >= resource->header_count)
            stcc_fatal("Track piece has no course anchor");

        stcc_push_matrix();
        stcc_scene_translate(resource->anchors[sector]);
        stcc_submit_model(resource, sector, i < 3 ? STCC_MESH_SPLIT_COURSE : STCC_MESH_COURSE);
        stcc_pop_matrix();
        sector = wrap_sector(sector + run->step);
    }
}

void stcc_draw_course(StccCourseView view) {
    if (!stcc_track_scene.active)
        return;

    bool single = !stcc_session.paired_active;
    visible = visible_sectors(single && view == STCC_COURSE_DRIVING ? 8 : 6);
    if (stcc_frame_due())
        draw_sectors(&visible, view, single);
}

static const uint32_t rear_offset[3] = {0, 0, 0xfffc0000};

void stcc_draw_mirror(StccCourseView view) {
    if (!stcc_track_scene.active)
        return;

    stcc_geometry_begin_second_view();
    stcc_scene.view_mode = STCC_LAYOUT_MIRROR;
    stcc_geometry_set_focal_length(stcc_session.view_scale.horizontal >> 1);

    stcc_push_matrix();
    stcc_reflect_depth(rear_offset[2]);
    TrackRun mirror = visible_sectors(4);
    if (stcc_frame_due()) {
        draw_sectors(&mirror, view, false);
        draw_nearby(&mirror, false);
    }
    stcc_pop_matrix();
}

void stcc_draw_rear_markers(void) {
    if (!stcc_track_scene.active)
        return;

    /* Visibility is determined using the reflected camera. Marker positions
     * are projected with a half-turn about Y from the original camera. */
    uint32_t view[12], alignment;
    memcpy(view, stcc_current_matrix(), sizeof view);
    stcc_push_matrix();
    stcc_reflect_depth(rear_offset[2]);
    int sector = camera_sector(&alignment);

    stcc_scene_identity();
    stcc_scene_translate(rear_offset);
    stcc_scene_rotate(STCC_Y, 0x3243f);
    stcc_scene_compose(view);

    int step = stcc_i32(alignment) < 0 ? -1 : 1;
    uint32_t shift = 0x10000u - stcc_abs32(alignment);
    if (step < 0)
        shift = 0u - shift;
    int first = wrap_sector(sector - stcc_i32(stcc_sar32(shift * 2u, 16)));
    TrackRun rear = {first, step, visible.count < 6 ? visible.count : 6};
    draw_nearby(&rear, true);
    stcc_pop_matrix();
}
