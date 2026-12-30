#include "binary.h"
#include "../track_math.h"
#include <math.h>

/* Coordinates and corner deltas are normal binary32 values or zero. Do the
 * narrowing explicitly so a host rounding mode cannot move a car across a
 * boundary. Reapplying the exponent to a 24-bit significand is exact. */
static float stored_coordinate(StccBinary value) {
    StccBinary single = stcc_binary_store_float(value);
    float magnitude = ldexpf((float)single.significand, single.exponent);
    return single.negative ? -magnitude : magnitude;
}

StccTrackPoint stcc_project_track_point(const uint32_t position[3]) {
    /* Keep the binary64 scale until the product has been rounded at the
     * active precision. A single-precision multiply changes half-way cases. */
    const StccBinary coefficient = {UINT64_C(0x13333333333333), -71, 0, 0};
    return (StccTrackPoint){
        .x = stored_coordinate(stcc_binary_multiply(stcc_binary_integer(position[0]), coefficient)),
        .z = stored_coordinate(stcc_binary_multiply(stcc_binary_integer(position[2]), coefficient)),
    };
}

/* Edge tests that keep a difference in extended precision round each
 * product separately before checking the sign of their difference. */
static bool extended_edge(float ax, float az, double bx, double bz) {
    StccBinary first =
        stcc_binary_multiply(stcc_binary_from_double(ax), stcc_binary_from_double(bz));
    StccBinary second =
        stcc_binary_multiply(stcc_binary_from_double(bx), stcc_binary_from_double(az));
    StccBinary cross = stcc_binary_subtract(first, second);
    return !cross.significand || !cross.negative;
}

bool stcc_inside_track_face(const StccTrackCorners *corners,
                            const StccTrackPoint *point,
                            StccTrackShape kind) {
    const unsigned count = kind == STCC_FACE_TRIANGLE ? 3u : 4u;
    double x[4], z[4];
    float stored_x[4], stored_z[4];
    for (unsigned i = 0; i < count; ++i) {
        /* Below one, the smallest projected step is 2^-42 and the
         * difference from an 8.8 corner is below 129. Above one, the
         * step is at least 2^-23 and the difference is below 8192.
         * Both subtractions therefore fit in binary64 exactly. */
        x[i] = corners->xz[i][0] * 0x1p-8 - point->x;
        z[i] = corners->xz[i][1] * 0x1p-8 - point->z;
        stored_x[i] = stored_coordinate(stcc_binary_from_double(x[i]));
        stored_z[i] = stored_coordinate(stcc_binary_from_double(z[i]));
    }

    for (unsigned i = 0; i < count; ++i) {
        const unsigned next = i + 1 == count ? 0 : i + 1;
        double bx = stored_x[next], bz = stored_z[next];
        if (kind == STCC_SEGMENT_QUAD && i == 2)
            bz = z[next];
        else if (kind == STCC_FACE_TRIANGLE && i < 2) {
            bx = x[next];
            bz = z[next];
        }

        if (bx != stored_x[next] || bz != stored_z[next]) {
            if (!extended_edge(stored_x[i], stored_z[i], bx, bz))
                return false;
        } else if ((double)stored_x[i] * bz < bx * (double)stored_z[i]) {
            /* Each product needs at most 48 significant bits. Comparing
             * directly keeps equality on the inside of the edge. */
            return false;
        }
    }
    return true;
}

StccEdgePlane
stcc_edge_plane(const uint32_t a[2], const uint32_t b[2], const uint32_t previous[3]) {
    const uint32_t dx = a[0] - b[0], dz = b[1] - a[1];
    const int64_t x = stcc_i32(dx), z = stcc_i32(dz);
    const uint64_t sum = (uint64_t)(x * x) + (uint64_t)(z * z);
    const uint32_t length = stcc_binary_integer_root(sum);
    StccEdgePlane result = {0, 0, 0, 0};
    StccBinary inverse, stored_x, offset, distance, left, right;
    if (!length)
        return result;
    inverse = stcc_binary_divide(stcc_binary_integer(1), stcc_binary_integer(length));
    inverse = stcc_binary_store_float(inverse);
    stored_x = stcc_binary_store_float(stcc_binary_integer(dx));
    left = stcc_binary_multiply(stcc_binary_integer(b[0]), stcc_binary_integer(a[1]));
    right = stcc_binary_multiply(stcc_binary_integer(b[1]), stcc_binary_integer(a[0]));
    offset = stcc_binary_subtract(left, right);
    offset = stcc_binary_multiply(offset, inverse);
    offset = stcc_binary_store_float(offset);
    left = stcc_binary_multiply(stcc_binary_integer(previous[0]), stcc_binary_integer(dz));
    right = stcc_binary_multiply(stcc_binary_integer(previous[2]), stored_x);
    distance = stcc_binary_add(left, right);
    distance = stcc_binary_multiply(distance, inverse);
    distance = stcc_binary_add(distance, offset);
    distance = stcc_binary_store_float(distance);
    left = stcc_binary_multiply(inverse, stcc_binary_integer(dz));
    result.x = stcc_binary_truncate(stcc_binary_scale(left, 16));
    right = stcc_binary_multiply(stored_x, inverse);
    result.z = stcc_binary_truncate(stcc_binary_scale(right, 16));
    result.offset = stcc_binary_truncate(offset);
    result.distance = stcc_abs32(stcc_binary_truncate(distance));
    return result;
}
