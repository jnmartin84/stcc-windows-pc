#include "game/configuration.h"
#include "game/configuration_file.h"

#include <dc/maple.h>
#include <dc/vmu_pkg.h>
#include <dc/vmufs.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SAVE_NAME "STCC_SAVE"
#define PROFILE_ID "STCC PROFILE 1"

enum {
    BLOCK = 512,
    HEADER = sizeof(vmu_hdr_t) + BLOCK, /* one 32x32 icon */
    CHUNK = 32,
    ENTRY = 2 + CHUNK,
    MAX_PAYLOAD = STCC_PROFILE_BYTES / CHUNK * ENTRY
};

_Static_assert(STCC_PROFILE_BYTES % CHUNK == 0 && STCC_PROFILE_BYTES <= UINT16_MAX,
               "VMU profile offsets must fit in two bytes");

static int port, unit;
static uint8_t *defaults;
static void *saved_file;
static int saved_bytes;
static vmu_pkg_t saved;

/* Most of the PC profile is the factory leaderboard and unused slots.
 * Store only changed chunks as sorted (little-endian offset, bytes) pairs. */
static int pack_profile(uint8_t *data, const uint8_t *profile) {
    int used = 0;
    for (unsigned offset = 0; offset < STCC_PROFILE_BYTES; offset += CHUNK) {
        if (!memcmp(profile + offset, defaults + offset, CHUNK))
            continue;

        stcc_write_le16(data + used, offset);
        memcpy(data + used + 2, profile + offset, CHUNK);
        used += ENTRY;
    }
    return used;
}

static bool parse_profile(void *file, int bytes, vmu_pkg_t *pkg) {
    const vmu_hdr_t *hdr = file;
    if (bytes < HEADER || hdr->icon_cnt != 1 || hdr->eyecatch_type != VMUPKG_EC_NONE ||
        hdr->data_len > MAX_PAYLOAD || hdr->data_len > (unsigned)(bytes - HEADER) ||
        hdr->data_len % ENTRY || vmu_pkg_parse(file, bytes, pkg) ||
        strcmp(pkg->app_id, PROFILE_ID))
        return false;

    unsigned next = 0;
    for (int i = 0; i < pkg->data_len; i += ENTRY) {
        unsigned offset = stcc_read_le16(pkg->data + i);
        if (offset < next || offset % CHUNK || offset > STCC_PROFILE_BYTES - CHUNK)
            return false;
        next = offset + CHUNK;
    }
    return true;
}

const char *stcc_load_profile(void) {
    stcc_default_profile();
    maple_device_t *card = maple_enum_type(0, MAPLE_FUNC_MEMCARD);
    if (!card) {
        puts("STCC VMU: no card, session only");
        return NULL;
    }

    port = card->port;
    unit = card->unit;
    int result = vmufs_read(card, SAVE_NAME, &saved_file, &saved_bytes);
    /* KOS returns -2 for an absent file. An I/O error or an unknown file
     * must not let the defaults overwrite the player's save. */
    if (result != -2 && (result || !parse_profile(saved_file, saved_bytes, &saved))) {
        printf("STCC VMU %c%d: cannot read " SAVE_NAME ", saving disabled\n", 'A' + port, unit);
        free(saved_file);
        saved_file = NULL;
        return NULL;
    }

    defaults = malloc(STCC_PROFILE_BYTES);
    if (!defaults) {
        puts("STCC VMU: cannot allocate profile, session only");
        return NULL;
    }
    stcc_transfer_profile(defaults, false);
    if (!saved_file) {
        printf("STCC VMU %c%d: new profile\n", 'A' + port, unit);
        return NULL;
    }

    uint8_t *profile = malloc(STCC_PROFILE_BYTES);
    if (!profile) {
        free(defaults);
        defaults = NULL;
        puts("STCC VMU: cannot load profile, session only");
        return NULL;
    }
    memcpy(profile, defaults, STCC_PROFILE_BYTES);
    for (int i = 0; i < saved.data_len; i += ENTRY) {
        unsigned offset = stcc_read_le16(saved.data + i);
        memcpy(profile + offset, saved.data + i + 2, CHUNK);
    }
    stcc_transfer_profile(profile, true);
    free(profile);
    printf("STCC VMU %c%d: loaded " SAVE_NAME " (%d blocks)\n", 'A' + port, unit,
           saved_bytes / BLOCK);
    return NULL;
}

static uint8_t *package_profile(const uint8_t *data, int length, int *bytes) {
    uint8_t flag[BLOCK];
    for (unsigned y = 0; y < 32; ++y) {
        for (unsigned x = 0; x < 16; ++x) {
            uint8_t check = ((x / 2 + y / 4) & 1) ? 0x11 : 0x00;
            flag[y * 16 + x] = y < 4 || y >= 28 ? 0x22 : check;
        }
    }

    vmu_pkg_t pkg = {.desc_short = "STCC Profile",
                     .desc_long = "Touring Car Records and Settings",
                     .app_id = PROFILE_ID,
                     .icon_cnt = 1,
                     .icon_pal = {0xf112, 0xffff, 0xfe21},
                     .icon_data = flag,
                     .eyecatch_type = VMUPKG_EC_NONE,
                     .data = data,
                     .data_len = length};
    uint8_t *file = NULL;
    int size;
    if (vmu_pkg_build(&pkg, &file, &size))
        return NULL;

    /* vmufs_write rounds the transfer up, but does not pad the source. */
    *bytes = (size + BLOCK - 1) & ~(BLOCK - 1);
    uint8_t *padded = realloc(file, *bytes);
    if (!padded) {
        free(file);
        return NULL;
    }
    memset(padded + size, 0, *bytes - size);
    return padded;
}

/* Recheck the original slot before overwriting. A new profile always
 * uses create-only mode, even if a card was exchanged after startup. */
static bool same_profile(maple_device_t *card) {
    if (!card || !(card->info.functions & MAPLE_FUNC_MEMCARD))
        return false;
    if (!saved_file)
        return true;

    void *file;
    int bytes;
    if (vmufs_read(card, SAVE_NAME, &file, &bytes))
        return false;
    bool match = bytes == saved_bytes && !memcmp(file, saved_file, bytes);
    free(file);
    return match;
}

static bool write_profile(uint8_t *file, int bytes) {
    maple_device_t *card = maple_enum_dev(port, unit);
    if (!same_profile(card)) {
        puts("STCC VMU: card removed or profile changed, save skipped");
        return false;
    }

    int available = vmufs_free_blocks(card);
    if (available < 0)
        return false;
    if (available + saved_bytes / BLOCK < bytes / BLOCK) {
        printf("STCC VMU: need %d blocks, free=%d, reusable=%d\n",
               bytes / BLOCK, available, saved_bytes / BLOCK);
        return false;
    }

    printf("STCC VMU %c%d: saving " SAVE_NAME ", do not remove the card\n", 'A' + port, unit);
    if (vmufs_write(card, SAVE_NAME, file, bytes, saved_file ? VMUFS_OVERWRITE : 0))
        return false;

    void *check;
    int read_bytes;
    vmu_pkg_t pkg;
    if (vmufs_read(card, SAVE_NAME, &check, &read_bytes))
        return false;
    if (read_bytes != bytes || memcmp(check, file, bytes) || !parse_profile(check, bytes, &pkg)) {
        free(check);
        return false;
    }

    free(saved_file);
    saved_file = check;
    saved_bytes = bytes;
    saved = pkg;
    printf("STCC VMU %c%d: saved and verified " SAVE_NAME " (%d blocks)\n",
           'A' + port, unit, bytes / BLOCK);
    return true;
}

bool stcc_save_profile(void) {
    if (!defaults)
        return false;

    uint8_t *profile = malloc(STCC_PROFILE_BYTES);
    uint8_t *data = malloc(MAX_PAYLOAD);
    if (!profile || !data) {
        free(profile);
        free(data);
        puts("STCC VMU: cannot prepare save");
        return false;
    }
    stcc_transfer_profile(profile, false);
    int length = pack_profile(data, profile);
    free(profile);
    if (saved_file && length == saved.data_len && !memcmp(data, saved.data, length)) {
        free(data);
        return true;
    }

    int bytes;
    uint8_t *file = package_profile(data, length, &bytes);
    free(data);
    bool ok = file && write_profile(file, bytes);
    free(file);
    if (!ok)
        puts("STCC VMU: profile save failed");
    return ok;
}
