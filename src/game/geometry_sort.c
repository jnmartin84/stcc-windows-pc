#include "fixed_point.h"
#include "game_error.h"
#include "geometry_sort.h"
#include <limits.h>

/* Use the same pivot, swaps and cutoff as the game to preserve painter
 * order at equal depth. Near faces sort by group before camera depth. */
static int32_t compare_depth(const StccGeometryPacket *first,
                             const StccGeometryPacket *second,
                             int32_t threshold) {
    if (first->depth < threshold && second->depth < threshold && first->layer != second->layer)
        return second->layer - first->layer;
    return stcc_i32((uint32_t)second->depth - (uint32_t)first->depth);
}

static void swap(uint16_t *a, uint16_t *b) {
    uint16_t saved = *a;
    *a = *b;
    *b = saved;
}

static void short_sort(const StccGeometryPacket *packets,
                       uint16_t *order,
                       size_t low,
                       size_t high,
                       int32_t threshold) {
    while (high > low) {
        size_t maximum = low, i;
        for (i = low + 1; i <= high; i++)
            if (compare_depth(&packets[order[i]], &packets[order[maximum]], threshold) > 0)
                maximum = i;
        swap(&order[maximum], &order[high]);
        --high;
    }
}

void stcc_sort_geometry(StccModelFrame *frame, int32_t threshold) {
    enum {
        STACK_COUNT = sizeof(size_t) * CHAR_BIT
    };

    size_t lows[STACK_COUNT], highs[STACK_COUNT], pending = 0, low = 0, high;
    const StccGeometryPacket *packets = frame->packets;
    uint16_t *order = frame->order;
    size_t count = frame->used;
    for (size_t i = 0; i < count; ++i)
        order[i] = (uint16_t)i;
    if (count < 2)
        return;

    high = count - 1;
    for (;;) {
        if (high - low + 1 <= 8)
            short_sort(packets, order, low, high, threshold);
        else {
            size_t left = low, right = high + 1, left_count, right_count;
            swap(&order[low + ((high - low + 1) / 2)], &order[low]);
            for (;;) {
                do {
                    ++left;
                } while (left <= high &&
                         compare_depth(&packets[order[left]], &packets[order[low]], threshold) <=
                             0);
                do {
                    --right;
                } while (right > low &&
                         compare_depth(&packets[order[right]], &packets[order[low]], threshold) >=
                             0);
                if (right < left)
                    break;
                swap(&order[left], &order[right]);
            }
            swap(&order[low], &order[right]);
            left_count = right - low;
            right_count = left <= high ? high - left + 1 : 0;
            /* Push the larger side, continue on the smaller side, exactly
             * as the original byte-distance comparison including ties. */
            if (left_count >= right_count) {
                if (left_count > 1) {
                    if (pending >= STACK_COUNT)
                        stcc_fatal("Geometry sort stack exhausted");
                    lows[pending] = low;
                    highs[pending++] = right - 1;
                }
                if (right_count > 1) {
                    low = left;
                    continue;
                }
            } else {
                if (right_count > 1) {
                    if (pending >= STACK_COUNT)
                        stcc_fatal("Geometry sort stack exhausted");
                    lows[pending] = left;
                    highs[pending++] = high;
                }
                if (left_count > 1) {
                    high = right - 1;
                    continue;
                }
            }
        }
        if (!pending)
            break;
        --pending;
        low = lows[pending];
        high = highs[pending];
    }
}
