#include "race_text.h"
#include "fixed_point.h"

/* Each digit occupies a nibble, starting with hours in the least significant
 * nibble. Preserve signed truncation and the pattern of a negative time. */
uint32_t stcc_pack_race_time(uint32_t time) {
    int seconds = stcc_i16(time >> 16);
    int hours = seconds / 3600;
    int minutes = seconds / 60 % 60;
    seconds %= 60;

    unsigned ms = ((time & 65535u) * 1000u) >> 16;
    uint32_t packed = (ms % 10u << 28) | (ms / 10u % 10u << 24) | (ms / 100u << 20);
    packed |= (uint32_t)(seconds % 10) << 16;
    packed |= (uint32_t)(seconds / 10) << 12;
    packed |= (uint32_t)(minutes % 10) << 8;
    packed |= (uint32_t)(minutes / 10) << 4;
    return packed | (uint32_t)(hours % 10);
}
