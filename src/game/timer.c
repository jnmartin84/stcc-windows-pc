#include "timer.h"
#include "fixed_point.h"
#include "game.h"

enum {
    FRAME_MS = 33,
    SKIP_WINDOW = 4,
    PRESENT_WINDOW = 3
};

static uint64_t start_ms;

typedef struct FramePacing {
    uint32_t updates[SKIP_WINDOW];
    unsigned next_update;
    unsigned skipped, skip_limit;
    bool hold;
    uint32_t presented[PRESENT_WINDOW];
    unsigned next_present;
} FramePacing;

static FramePacing pacing;

void stcc_clock_start(void) {
    start_ms = stcc_host_ticks();
}

uint32_t stcc_elapsed_ms(void) {
    return (uint32_t)(stcc_host_ticks() - start_ms);
}

void stcc_wait_menu_ticks(uint32_t ticks) {
    const uint32_t start = stcc_elapsed_ms();
    const uint32_t duration = ticks * FRAME_MS;
    while (stcc_elapsed_ms() - start < duration) {
        /* The menu samples elapsed time even for a zero-tick wait. */
    }
}

void stcc_reset_frame_timer(void) {
    const uint32_t now = stcc_elapsed_ms();
    pacing = (FramePacing){.skip_limit = 1};
    for (unsigned i = 0; i < SKIP_WINDOW; ++i)
        pacing.updates[i] = now;
}

void stcc_set_frame_skip_limit(unsigned limit) {
    pacing.skip_limit = limit;
}

void stcc_hold_frame(void) {
    pacing.hold = true;
}

bool stcc_frame_due(void) {
    return !pacing.hold && pacing.skipped == 0;
}

bool stcc_begin_render(void) {
    /* Model loads can request a hold while building the scene. A filter
     * can also request one after drawing, which suppresses the swap and
     * the next update's geometry. Only this boundary consumes a hold. */
    const bool due = stcc_frame_due();
    pacing.hold = false;
    return due;
}

void stcc_record_frame_time(void) {
    /* Only the difference from four updates ago matters. Preserve the
     * signed comparison after wrapping the millisecond counter. */
    const unsigned index = pacing.next_update;
    const uint32_t now = stcc_elapsed_ms();
    const int32_t elapsed = stcc_i32(now - pacing.updates[index]);
    pacing.updates[index] = now;
    pacing.next_update = (index + 1) % SKIP_WINDOW;

    if (pacing.skipped < pacing.skip_limit && elapsed >= SKIP_WINDOW * FRAME_MS)
        ++pacing.skipped;
    else
        pacing.skipped = 0;
}

void stcc_wait_for_presentation(void) {
    /* Pace three presentations over 100 ms, waiting at most one update. */
    const uint32_t start = stcc_elapsed_ms();
    const unsigned index = pacing.next_present;
    uint32_t now = start;
    while (now - pacing.presented[index] < 100u && now - start < FRAME_MS)
        now = stcc_elapsed_ms();

    pacing.presented[index] = now;
    pacing.next_present = (index + 1) % PRESENT_WINDOW;
}
