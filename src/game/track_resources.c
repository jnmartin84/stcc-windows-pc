#include "track_resources.h"
#include "asset_path.h"
#include "file_bytes.h"
#include "game_error.h"
#include <stdlib.h>

typedef struct StccTrackResource {
    StccTrackSegment *segments;
    StccTrackFace *faces;
    size_t segment_count;
} StccTrackResource;

static StccTrackResource collision;
const StccTrackSegment *stcc_active_segments;

void stcc_release_collision(void) {
    stcc_active_segments = NULL;
    free(collision.segments);
    free(collision.faces);
    collision = (StccTrackResource){0};
}

void stcc_start_collision(void) {
    if (collision.segment_count < STCC_COURSE_SEGMENTS)
        stcc_fatal("Track setup requires a full lap of collision geometry");
    stcc_active_segments = collision.segments;
}

static void corners(StccTrackCorners *out, const uint8_t *record) {
    for (unsigned i = 0; i < 4; ++i) {
        out->xz[i][0] = stcc_read_le_s16(record + 4 * i);
        out->xz[i][1] = stcc_read_le_s16(record + 4 * i + 2);
    }
}

/* A four-corner boundary with one enabled edge also accepts the
 * opposite edge. Decode this once during course loading. */
static uint8_t skipped_edges(unsigned corners, unsigned mask) {
    if (corners >= 4) {
        if (mask == 0xe || mask == 0xb)
            return mask & ~5u;
        if (mask == 0xd || mask == 7)
            return mask & ~10u;
    }
    return mask;
}

/* COLLI stores a 24-byte header and segment records followed by all
 * 36-byte faces in segment order. Ignore the file's pointer fields. */
static const char *read_collision(FILE *file) {
    enum {
        SEGMENT_BYTES = 24,
        FACE_BYTES = 36
    };

    uint8_t record[FACE_BYTES];
    long length;
    if (fseek(file, 0, SEEK_END) || (length = ftell(file)) < SEGMENT_BYTES ||
        (uint64_t)length > SIZE_MAX || fseek(file, 0, SEEK_SET) ||
        fread(record, 1, SEGMENT_BYTES, file) != SEGMENT_BYTES)
        return "Cannot read collision layout header";

    size_t count = stcc_read_le32(record + 16);
    size_t bytes = (size_t)length - SEGMENT_BYTES;
    if (!count || count > INT32_MAX || count > bytes / SEGMENT_BYTES ||
        count > SIZE_MAX / sizeof *collision.segments)
        return "Invalid collision segment count";

    collision.segments = malloc(count * sizeof *collision.segments);
    if (!collision.segments)
        return "Cannot allocate collision segments";
    collision.segment_count = count;

    size_t available = (bytes - count * SEGMENT_BYTES) / FACE_BYTES;
    size_t total = 0;
    for (size_t i = 0; i < count; ++i) {
        if (fread(record, 1, SEGMENT_BYTES, file) != SEGMENT_BYTES)
            return "Truncated collision segments";

        StccTrackSegment *segment = &collision.segments[i];
        corners(&segment->corners, record);
        segment->face_count = stcc_read_le32(record + 16);
        if (segment->face_count > INT32_MAX || segment->face_count > available - total)
            return "Collision face records exceed the file";
        total += segment->face_count;
    }

    if (total > SIZE_MAX / sizeof *collision.faces)
        return "Collision geometry exceeds host size";
    if (total) {
        collision.faces = malloc(total * sizeof *collision.faces);
        if (!collision.faces)
            return "Cannot allocate collision faces";
    }

    size_t next = 0;
    for (size_t i = 0; i < count; ++i) {
        StccTrackSegment *segment = &collision.segments[i];
        segment->faces = segment->face_count ? collision.faces + next : NULL;
        for (size_t j = 0; j < segment->face_count; ++j) {
            if (fread(record, 1, FACE_BYTES, file) != FACE_BYTES)
                return "Truncated collision faces";

            StccTrackFace *face = &collision.faces[next++];
            corners(&face->corners, record);
            for (unsigned axis = 0; axis < 3; ++axis)
                face->normal[axis] = stcc_read_le32(record + 16 + 4 * axis);
            face->offset = stcc_read_le32(record + 28);

            uint32_t flags = stcc_read_le32(record + 32);
            face->corner_count = flags & 7u;
            face->skipped_edges = skipped_edges(face->corner_count, (flags >> 8) & 15u);
            face->wall = (flags & 0x8000u) != 0;
            face->surface = (flags >> 16) & STCC_SURFACE_CODE;
            if (flags & 0x80000000u)
                face->surface |= STCC_SURFACE_MISSING;
        }
    }
    return NULL;
}

void stcc_load_collision(const char *name) {
    stcc_release_collision();
    FILE *file = stcc_open_binary(name);
    if (!file)
        stcc_fatal("Cannot open collision layout");

    const char *error = read_collision(file);
    if (fclose(file) && !error)
        error = "Cannot close collision layout";
    if (error) {
        stcc_release_collision();
        stcc_fatal(error);
    }
}
