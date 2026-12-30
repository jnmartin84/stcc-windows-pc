#ifndef STCC_GAME_FILE_BYTES_H
#define STCC_GAME_FILE_BYTES_H

#include <stdint.h>

/* Unaligned fields occur in both game assets and save data. Callers check
 * the enclosing record length before reading or writing individual fields. */
static inline uint16_t stcc_read_le16(const uint8_t *p) {
    return (uint16_t)(p[0] | (uint16_t)p[1] << 8);
}

static inline int16_t stcc_read_le_s16(const uint8_t *p) {
    uint16_t bits = stcc_read_le16(p);
    return (int16_t)(bits <= INT16_MAX ? (int32_t)bits : (int32_t)bits - 65536);
}

static inline uint32_t stcc_read_le32(const uint8_t *p) {
    return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static inline uint16_t stcc_read_be16(const uint8_t *p) {
    return (uint16_t)((uint16_t)p[0] << 8 | p[1]);
}

static inline uint32_t stcc_read_be32(const uint8_t *p) {
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

static inline void stcc_write_le16(uint8_t *p, uint16_t value) {
    p[0] = (uint8_t)value;
    p[1] = (uint8_t)(value >> 8);
}

static inline void stcc_write_le32(uint8_t *p, uint32_t value) {
    stcc_write_le16(p, (uint16_t)value);
    stcc_write_le16(p + 2, (uint16_t)(value >> 16));
}

#endif
