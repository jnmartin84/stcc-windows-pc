#ifndef STCC_GAME_CONFIGURATION_FILE_H
#define STCC_GAME_CONFIGURATION_FILE_H

#include "file_bytes.h"
#include <stddef.h>
#include <string.h>
#include <stdbool.h>

enum {
    STCC_RECORD_BYTES = 0x3734,
    STCC_CONTROL_BYTES = 0xb24,
    STCC_SETTINGS_BYTES = 0x68,
    STCC_PROFILE_BYTES = STCC_RECORD_BYTES + STCC_CONTROL_BYTES + STCC_SETTINGS_BYTES
};

void stcc_default_profile(void);
#ifdef STCC_DREAMCAST
void stcc_transfer_profile(uint8_t *data, bool loading);
#endif

/* STCC.DAT owns little-endian records. A short read applies exactly its
 * prefix, including any low bytes of a split integer. Keep this behavior
 * at the file boundary so the game can work with native fields. */
typedef struct StccProfile {
    uint8_t *data;
    size_t length;
    size_t offset;
    bool loading;
} StccProfile;

static inline void profile_bytes(StccProfile *file, void *field, size_t size) {
    size_t start = file->offset;
    file->offset += size;
    if (start >= file->length)
        return;

    size_t available = file->length - start;
    if (size > available)
        size = available;
    if (file->loading)
        memcpy(field, file->data + start, size);
    else
        memcpy(file->data + start, field, size);
}

static inline void profile_u16(StccProfile *file, uint16_t *field) {
    uint8_t bytes[2];
    stcc_write_le16(bytes, *field);
    profile_bytes(file, bytes, sizeof bytes);
    if (file->loading)
        *field = stcc_read_le16(bytes);
}

static inline void profile_u32(StccProfile *file, uint32_t *field) {
    uint8_t bytes[4];
    stcc_write_le32(bytes, *field);
    profile_bytes(file, bytes, sizeof bytes);
    if (file->loading)
        *field = stcc_read_le32(bytes);
}

void stcc_profile_records(StccProfile *file);
void stcc_profile_options(StccProfile *file);
void stcc_profile_settings(StccProfile *file);
void stcc_profile_controls(StccProfile *file);

#endif
