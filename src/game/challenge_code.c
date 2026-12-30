#include "challenge_code.h"
#include "asset_path.h"
#include "file_path.h"
#include "game_error.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Serialized leaderboard codes use seven name bytes and omit the course.
 * Keep the published alphabet and byte order independent of host layout. */
static const uint8_t alphabet[] = "123456789ABCDEFGHJKLMNPQRSTUVWYZ";
static const uint8_t mask[10] = {'S', ' ', 'N', 'R', 'U', 'T', 'A', 'S', 'A', 'G'};
static const uint8_t weights[10] = {'N', 'T', 'E', 'R', 'P', 'R', 'I', 'S', 'E', 'S'};

static uint8_t *pack_bits(uint8_t value, unsigned bits, uint8_t *out, unsigned *phase) {
    if (*phase > 8u - bits) {
        *out |= (uint8_t)(value >> (8u - *phase));
        ++out;
    }
    *out |= (uint8_t)((uint32_t)value << *phase);
    if (!*phase)
        ++out;
    *phase = (*phase - bits + 8u) % 8u;
    return out;
}

static void adjust(unsigned first, unsigned second, unsigned *phase) {
    int value = (int)*phase + (int)first - (int)second;
    *phase = (unsigned)(value < 0 ? value + 8 : value % 8);
}

void stcc_encode_challenge(const StccRankRecord *record, unsigned mode, uint8_t output[17]) {
    uint8_t packed[10] = {0}, reordered[10], order[10], sort[10], checksum = 0, *cursor;
    uint32_t shifted;
    unsigned phase = 7, i, j, best, value, bit;
    output[16] = 0;

    for (i = 0; i < 4; ++i)
        checksum = (uint8_t)(checksum + (uint8_t)(record->time >> (i * 8)));
    shifted = record->time << 4;
    for (i = 0; i < 4; ++i)
        packed[i] = (uint8_t)(shifted >> (24 - i * 8));
    cursor = packed + 3;
    for (i = 0; i < 7; ++i) {
        value = record->name[i] == '.' ? 31 : (record->name[i] - 'A') & 31u;
        cursor = pack_bits((uint8_t)value, 5, cursor, &phase);
        checksum = (uint8_t)(checksum + value);
    }
    adjust(5, 6, &phase);
    value = record->flags & 63u;
    cursor = pack_bits((uint8_t)value, 6, cursor, &phase);
    checksum = (uint8_t)(checksum + value);
    adjust(6, 1, &phase);
    value = record->transmission & 1u;
    cursor = pack_bits((uint8_t)value, 1, cursor, &phase);
    checksum = (uint8_t)(checksum + value);
    adjust(1, 3, &phase);
    value = (record->vehicle & 3u) | 4u;
    cursor = pack_bits((uint8_t)value, 3, cursor, &phase);
    checksum = (uint8_t)(checksum + value);
    adjust(3, 2, &phase);
    value = mode & 3u;
    cursor = pack_bits((uint8_t)value, 2, cursor, &phase);
    adjust(2, 5, &phase);
    checksum = (uint8_t)(checksum + value);
    (void)pack_bits(checksum & 31u, 5, cursor, &phase);
    memcpy(sort, weights, 10);
    for (i = 0; i < 10; ++i) {
        best = 0;
        for (j = 0; j < 10; ++j)
            if (sort[j] < sort[best])
                best = j;
        order[i] = (uint8_t)best;
        sort[best] = 255;
        packed[i] = (uint8_t)((uint8_t)~packed[i] + (uint8_t)(mask[i] + 32));
    }
    for (i = 0; i < 10; ++i)
        reordered[i] = packed[order[i]];

    /* Read the ten output bytes most significant bit first. */
    for (i = 0; i < 16; ++i) {
        value = 0;
        for (j = 0; j < 5; ++j) {
            bit = i * 5 + j;
            value = (value << 1) | ((reordered[bit / 8] >> (7 - bit % 8)) & 1u);
        }
        output[i] = alphabet[value];
    }
}

void stcc_save_challenge(unsigned category, const uint8_t text[17], bool date_override) {
    static const char *const files[4] = {"PASSWORD.HTM", NULL, NULL, "PASS_APR.HTM"};
    static const char prefix[] =
        "<HTML>\r\n<HEAD><TITLE>Transmit a password</TITLE></HEAD>\r\n<BODY>\r\n"
        "<ADDRESS><A HREF=\"mailto:stc-pc@sega.co.jp\">stc-pc@sega.co.jp</A></ADDRESS>\r\n<p>";
    static const char suffix[] = "</p>\r\n</BODY></HTML>\r\n";
    const char *root = stcc_paths.saves;
    if (category >= 4 || !files[category] || (category == 3 && date_override))
        return;

    char *directory = stcc_resolve_path(root, "PASSWORD");
    if (!directory)
        stcc_fatal("Cannot locate the challenge password directory");

    /* On a creation error other than an existing directory, the PC release
     * uses the writable root. Keep the HTML and CRLFs byte-for-byte. */
    const char *destination = stcc_ensure_directory(directory) ? directory : root;
    char *filename = stcc_resolve_path(destination, files[category]);
    free(directory);
    if (!filename)
        stcc_fatal("Cannot allocate the challenge password path");

    FILE *file = fopen(filename, "wb");
    free(filename);
    if (!file)
        stcc_fatal("Cannot open the challenge password page");

    bool written = fwrite(prefix, 1, sizeof prefix - 1, file) == sizeof prefix - 1 &&
                   fwrite(text, 1, 16, file) == 16 &&
                   fwrite(suffix, 1, sizeof suffix - 1, file) == sizeof suffix - 1;
    if (fclose(file) || !written)
        stcc_fatal("Cannot write the challenge password page");
}
