#include "save_record.h"

#include "file_bytes.h"
#include "fixed_point.h"
#include <string.h>

uint8_t stcc_byte_sum(const uint8_t *data, size_t size) {
    uint8_t sum = 0;
    for (size_t i = 0; i < size; ++i)
        sum += data[i];
    return sum;
}

void stcc_save_header(uint8_t header[STCC_SAVE_HEADER],
                      StccSaveKind kind,
                      uint32_t skip,
                      const uint8_t *payload,
                      uint32_t size) {
    memset(header, 0, STCC_SAVE_HEADER);
    stcc_write_le32(header, skip);
    stcc_write_le32(header + 4, size);
    header[8] = (uint8_t)kind;
    header[9] = stcc_byte_sum(payload, size);
}

bool stcc_validate_save(FILE *file, StccSaveKind kind) {
    uint8_t header[STCC_SAVE_HEADER];
    if (fread(header, 1, sizeof header, file) != sizeof header || header[8] != kind)
        return false;

    /* Only the checksum uses the declared displacement. Readers start
     * immediately after the header, even when the displacement differs
     * from the usual metadata size. */
    int32_t displacement = stcc_i32(stcc_read_le32(header));
    uint32_t size = stcc_read_le32(header + 4);
    if (size > INT32_MAX && kind != STCC_SAVE_GHOST)
        return false;

    /* Replay admission rejects a negative or impossible seek. Ghost and
     * AI records keep the original relative seek and read behavior. */
    if (kind == STCC_SAVE_REPLAY && displacement < 0)
        return false;
    if (fseek(file, (long)displacement, SEEK_CUR) && kind == STCC_SAVE_REPLAY)
        return false;

    uint8_t block[2048], sum = 0;
    for (uint32_t left = size; left;) {
        size_t chunk = left < sizeof block ? left : sizeof block;
        if (fread(block, 1, chunk, file) != chunk)
            return false;
        if (size <= INT32_MAX)
            sum += stcc_byte_sum(block, chunk);
        left -= (uint32_t)chunk;
    }

    if (sum != header[9])
        return false;
    return !fseek(file, sizeof header, SEEK_SET) || kind == STCC_SAVE_GHOST;
}
