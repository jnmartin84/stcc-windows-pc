#include "track_guide.h"
#include "track_objects.h"
#include "asset_path.h"
#include "file_bytes.h"
#include "game_error.h"
#include "installation.h"
#include <stdlib.h>

StccTrackGuide *stcc_track_guide;

enum {
    PYLON_CAPACITY = 150
};

typedef struct PylonViews {
    StccTrackAudienceSector audience[STCC_TRACK_AUDIENCE_SECTORS];
    StccTrackCameraLine cameras[PYLON_CAPACITY / 3];
} PylonViews;

static PylonViews *pylon_views;

void stcc_release_track_guide(void) {
    free(stcc_track_guide);
    stcc_track_guide = NULL;
    free(pylon_views);
    pylon_views = NULL;
}

const StccTrackAudienceSector *stcc_track_audience(void) {
    if (stcc_track_guide)
        return stcc_track_guide->audience;
    return pylon_views ? pylon_views->audience : NULL;
}

const StccTrackCameraLine *stcc_track_camera_line(unsigned section) {
    if (section >= STCC_COURSE_SEGMENTS)
        return NULL;
    if (stcc_track_guide)
        return &stcc_track_guide->lines[section].path;
    if (!pylon_views)
        return NULL;

    /* The original zeroed the rest of the guide when loading PYLNC. */
    static const StccTrackCameraLine empty;
    if (section >= PYLON_CAPACITY / 3)
        return &empty;
    return &pylon_views->cameras[section];
}

static bool end_of_records(FILE *file) {
    bool valid = fgetc(file) == EOF && !ferror(file);
    return fclose(file) == 0 && valid;
}

static void load_audience(unsigned course, StccTrackAudienceSector *audience) {
    char name[24];
    snprintf(name, sizeof name, "AUDIE_C%u.BIN", course);
    FILE *file = stcc_open_binary(name);
    if (!file)
        stcc_fatal("Cannot open audience sectors");

    for (unsigned i = 0; i < STCC_TRACK_AUDIENCE_SECTORS; ++i) {
        uint8_t record[16];
        if (fread(record, 1, sizeof record, file) != sizeof record) {
            fclose(file);
            stcc_fatal("Truncated audience sectors");
        }
        for (unsigned axis = 0; axis < 3; ++axis)
            audience[i].position[axis] = stcc_read_le32(record + 4 * axis);
        audience[i].flags = stcc_read_le32(record + 12);
    }
    if (!end_of_records(file))
        stcc_fatal("Invalid audience sector file");
}

static void decode_camera(StccTrackCameraLine *path, const uint8_t *data) {
    for (unsigned axis = 0; axis < 2; ++axis) {
        path->center[axis] = stcc_read_le32(data + 4 * axis);
        path->direction[axis] = stcc_read_le32(data + 8 + 4 * axis);
    }
}

static void load_lines(unsigned course, StccTrackGuideLine *lines) {
    char name[20];
    snprintf(name, sizeof name, "GUIDE%u.BIN", course);
    FILE *file = stcc_open_binary(name);
    if (!file)
        stcc_fatal("Cannot open track guide");

    for (unsigned i = 0; i < STCC_COURSE_SEGMENTS; ++i) {
        uint8_t record[48];
        if (fread(record, 1, sizeof record, file) != sizeof record) {
            fclose(file);
            stcc_fatal("Truncated track guide");
        }

        StccTrackGuideLine *line = &lines[i];
        for (unsigned axis = 0; axis < 2; ++axis) {
            line->left_origin[axis] = stcc_read_le32(record + 4 * axis);
            line->left_normal[axis] = stcc_read_le32(record + 8 + 4 * axis);
            line->right_origin[axis] = stcc_read_le32(record + 16 + 4 * axis);
            line->right_normal[axis] = stcc_read_le32(record + 24 + 4 * axis);
        }
        decode_camera(&line->path, record + 32);
    }
    if (!end_of_records(file))
        stcc_fatal("Invalid track guide length");
}

static bool read_opponents(FILE *file, uint8_t *data, size_t bytes) {
    if (!file)
        return false;
    size_t read = fread(data, 1, bytes, file);
    return end_of_records(file) && read == bytes;
}

static void load_opponents(unsigned course, StccTrackGuide *guide) {
    char name[32];
    snprintf(name, sizeof name, "Data/Bin/OCDATA%u.BIN", course);
    bool alternating = course <= 3;
    size_t length = alternating ? 904 : 600;
    uint8_t data[904];

    if (!read_opponents(stcc_open_binary(name), data, length) &&
        !read_opponents(stcc_open_installed_asset(name), data, length))
        stcc_fatal("Cannot load opponent racing lines");

    /* OCDATA starts its lane directory at 0x108. The game shifts the
     * byte offset in eight bits. The second value 312 wraps to 224
     * after scaling. Each lane starts with one unused header word. */
    const unsigned offsets[] = {32, 224};
    for (unsigned lane = 0; lane < (alternating ? 2u : 1u); ++lane) {
        const uint8_t *samples = data + 0x108 + offsets[lane] + 4;
        for (unsigned j = 0; j < STCC_COURSE_SEGMENTS / 4; ++j)
            guide->lanes[lane][j] = stcc_read_le32(samples + 4 * j);
    }
    for (unsigned i = 0; i < 8; ++i) {
        StccOpponentProfile *opponent = &guide->opponents[i];
        opponent->curve_factor = stcc_read_le32(data + 8 * i);
        opponent->base_speed = stcc_read_le32(data + 8 * i + 4);
        opponent->lane = guide->lanes[alternating ? (i & 1u) : 0];
    }
}

void stcc_load_track_guide(unsigned course) {
    if (course >= 6)
        stcc_fatal("Invalid course for track guide");

    stcc_release_track_guide();
    stcc_track_guide = malloc(sizeof *stcc_track_guide);
    if (!stcc_track_guide)
        stcc_fatal("Cannot allocate track guide");

    /* Qualifying shares the first course's files. */
    unsigned number = course ? course : 1;
    stcc_track_guide->active = false;
    load_lines(number, stcc_track_guide->lines);
    load_audience(number, stcc_track_guide->audience);
    load_opponents(number, stcc_track_guide);
}

void stcc_load_pylons(unsigned course) {
    if (course >= 3)
        stcc_fatal("Invalid pylon course");
    stcc_release_track_guide();

    char name[20];
    snprintf(name, sizeof name, "PYLNC%u.BIN", course + 1);
    FILE *file = stcc_open_binary(name);
    if (!file)
        stcc_fatal("Cannot open challenge placements");

    uint8_t data[8 + PYLON_CAPACITY * 16] = {0};
    size_t bytes = fread(data, 1, sizeof data, file);
    if (!end_of_records(file) || bytes < 8)
        stcc_fatal("Cannot read challenge placements");

    uint32_t count = stcc_read_le32(data);
    if (count > PYLON_CAPACITY || bytes != 8 + count * 16)
        stcc_fatal("Invalid pylon count");

    pylon_views = malloc(sizeof *pylon_views);
    if (!pylon_views)
        stcc_fatal("Cannot allocate challenge placements");

    /* Results keep reading camera coordinates at a 48-byte stride from
     * the start of the replacement file, including the eight-byte header. */
    for (unsigned i = 0; i < PYLON_CAPACITY / 3; ++i)
        decode_camera(&pylon_views->cameras[i], data + 48 * i + 32);

    load_audience(course + 1, pylon_views->audience);
    stcc_spawn_pylons(data + 8, count);
}
