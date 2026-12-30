#include "sound_bank.h"
#include "asset_path.h"
#include "file_bytes.h"
#include "game_error.h"

#include <stdlib.h>
#include <string.h>

enum {
    SOUND_SLOTS = 150
};

static StccVoice *slots[SOUND_SLOTS];

StccVoice *stcc_sound_slot(unsigned index) {
    if (index >= SOUND_SLOTS)
        stcc_fatal("Sound slot is outside the sound bank");
    return slots[index];
}

void stcc_stop_all_sounds(void) {
    for (unsigned i = 0; i < SOUND_SLOTS; ++i)
        if (slots[i])
            stcc_voice_stop(slots[i]);
}

void stcc_release_sounds(void) {
    for (unsigned i = 0; i < SOUND_SLOTS; ++i) {
        if (slots[i])
            stcc_voice_free(slots[i]);
        slots[i] = NULL;
    }
}

static bool read_format(const uint8_t data[16], StccPcmFormat *format) {
    uint16_t channels = stcc_read_le16(data + 2);
    uint32_t rate = stcc_read_le32(data + 4);
    uint16_t bits = stcc_read_le16(data + 14);

    bool supported = (channels == 1 && rate == 22050 && (bits == 8 || bits == 16)) ||
                     (channels == 1 && rate == 44100 && bits == 16) ||
                     (channels == 2 && rate == 22050 && bits == 16);
    unsigned frame_bytes = channels * (bits / 8u);
    if (!supported || stcc_read_le16(data) != 1 || stcc_read_le16(data + 12) != frame_bytes ||
        stcc_read_le32(data + 8) != rate * frame_bytes)
        return false;

    *format = (StccPcmFormat){rate, channels, bits};
    return true;
}

/* Keep the first format and data chunks in either order. RIFF lengths
 * exclude the pad byte after an odd-length chunk. */
static StccVoice *load_wave(FILE *file) {
    uint8_t header[12];
    long size;
    if (fseek(file, 0, SEEK_END) || (size = ftell(file)) < 12 || fseek(file, 0, SEEK_SET) ||
        fread(header, 1, sizeof header, file) != sizeof header || memcmp(header, "RIFF", 4) ||
        memcmp(header + 8, "WAVE", 4))
        return NULL;

    uint32_t length = stcc_read_le32(header + 4);
    if (length < 4 || (uint64_t)length + 8u > (uint64_t)size || length > UINT32_MAX - 8u)
        return NULL;

    uint32_t end = length + 8u;
    uint32_t offset = 0, bytes = 0;
    StccPcmFormat format = {0};
    for (uint32_t at = 12; at < end;) {
        uint8_t chunk[8];
        if (end - at < sizeof chunk || fseek(file, (long)at, SEEK_SET) ||
            fread(chunk, 1, sizeof chunk, file) != sizeof chunk)
            return NULL;

        at += sizeof chunk;
        uint32_t chunk_size = stcc_read_le32(chunk + 4);
        if (chunk_size > end - at)
            return NULL;

        if (!format.rate && !memcmp(chunk, "fmt ", 4)) {
            uint8_t data[16];
            if (chunk_size < sizeof data || fread(data, 1, sizeof data, file) != sizeof data ||
                !read_format(data, &format))
                return NULL;
        } else if (!offset && !memcmp(chunk, "data", 4)) {
            offset = at;
            bytes = chunk_size;
        }

        if (format.rate && offset) {
            uint32_t frame_bytes = format.channels * (format.bits / 8u);
            if (bytes < 4 || bytes % frame_bytes || fseek(file, (long)offset, SEEK_SET))
                return NULL;
            return stcc_voice_load(file, format, bytes / frame_bytes);
        }

        if ((uint64_t)chunk_size + (chunk_size & 1u) > end - at)
            return NULL;
        at += chunk_size + (chunk_size & 1u);
    }
    return NULL;
}

void stcc_load_sound(unsigned index, const char *filename) {
    /* A zero slot asks for the first free channel. */
    if (!index) {
        while (index < SOUND_SLOTS && slots[index])
            ++index;
        if (index == SOUND_SLOTS)
            return;
    } else if (stcc_sound_slot(index)) {
        return;
    }

    if (!filename || !*filename)
        return;

    char *path = stcc_asset_path(STCC_WAVE_DIR, filename);
    if (!path)
        stcc_fatal("Sound asset path is unavailable");

    FILE *file = fopen(path, "rb");
    free(path);
    if (file) {
        slots[index] = load_wave(file);
        fclose(file);
    }
}
