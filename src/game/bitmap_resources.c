#include "bitmap_resources.h"
#include "file_bytes.h"
#include "image_pixels.h"
#include "palette.h"
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>

typedef struct BitmapLayout {
    uint32_t width, height, bits, offset, colors;
    size_t row_bytes, pitch, output_bytes;
} BitmapLayout;

static const char *read_layout(FILE *file, unsigned pixel_bytes, BitmapLayout *layout) {
    uint8_t header[54];
    long length;
    if (fseek(file, 0, SEEK_END) || (length = ftell(file)) < 54 || (uint64_t)length > UINT32_MAX ||
        fseek(file, 0, SEEK_SET) || fread(header, 1, sizeof header, file) != sizeof header)
        return "Cannot read bitmap header";

    if (header[0] != 'B' || header[1] != 'M' || stcc_read_le32(header + 14) != 40 ||
        stcc_read_le16(header + 26) != 1 || stcc_read_le32(header + 30) != 0)
        return "Expected uncompressed BMP with a 40-byte info header";

    uint32_t offset = stcc_read_le32(header + 10);
    uint32_t width = stcc_read_le32(header + 18), height = stcc_read_le32(header + 22);
    uint32_t bits = stcc_read_le16(header + 28);
    if (!width || !height || width > INT32_MAX || height > INT32_MAX || offset > (uint32_t)length)
        return "Invalid bitmap dimensions or pixel offset";

    /* Keep the game's row conventions. Four-bit art aligns to words,
     * eight-bit art to four bytes and true-color art has no padding. */
    uint64_t row, pitch;
    unsigned colors;
    switch (bits) {
    case 4:
        colors = 16;
        row = (width + 1u) / 2u;
        pitch = (row + 1u) & ~UINT64_C(1);
        break;
    case 8:
        colors = 256;
        row = width;
        pitch = (width + 3u) & ~UINT32_C(3);
        break;
    case 24:
        if (pixel_bytes != 2)
            return "Indexed display requires a paletted bitmap";
        colors = 0;
        row = pitch = (uint64_t)width * 3u;
        break;
    default:
        return "Unsupported game bitmap depth";
    }

    if (offset < sizeof header + colors * 4u || pitch > SIZE_MAX ||
        (height - 1u) * pitch + row > (uint32_t)length - offset)
        return "Bitmap palette or pixels exceed the file";

    /* Four-bit rows always expand both nibbles of the last byte. */
    uint64_t pixels = (uint64_t)width * height + (bits == 4 && (width & 1u));
    uint64_t output = pixels * pixel_bytes;
    if (output > SIZE_MAX || output > UINT32_MAX)
        return "Bitmap is too large";

    *layout = (BitmapLayout){
        width, height, bits, offset, colors, (size_t)row, (size_t)pitch, (size_t)output};
    return NULL;
}

static void decode_row(uint8_t *out,
                       const uint8_t *row,
                       const BitmapLayout *layout,
                       StccPixelFormat format,
                       const uint16_t palette[256],
                       bool bottom) {
    if (layout->bits == 8) {
        stcc_expand_pixels(out, row, layout->width, palette, format);
    } else if (layout->bits == 24) {
        for (size_t x = 0; x < layout->width; ++x)
            stcc_write_le16(out + x * 2, stcc_pack_bgr(row + x * 3));
    } else {
        for (size_t x = 0; x < layout->width; x += 2) {
            uint8_t pair = row[x / 2];
            uint16_t first = palette[pair >> 4], second = palette[pair & 15];
            if (format == STCC_PIXELS_INDEXED) {
                out[x] = (uint8_t)first;
                /* Indexed images used to expand top-down. A following row
                 * replaced the padding nibble of an odd-width row. */
                if (x + 1 < layout->width || bottom)
                    out[x + 1] = (uint8_t)second;
            } else {
                stcc_write_le16(out + x * 2, first);
                stcc_write_le16(out + x * 2 + 2, second);
            }
        }
    }
}

static const char *decode_bitmap(FILE *file, StccPixelFormat format, StccBitmap *image) {
    BitmapLayout layout;
    const char *error = read_layout(file, format, &layout);
    if (error)
        return error;

    uint16_t palette[256];
    if (layout.colors) {
        uint8_t bgr[256 * 4];
        if (fread(bgr, 4, layout.colors, file) != layout.colors)
            return "Cannot read bitmap palette";

        if (format == STCC_PIXELS_INDEXED)
            stcc_reset_dynamic_palette();
        stcc_decode_colors(bgr, palette, layout.colors, format, STCC_PALETTE_SKY);
    }
    if (fseek(file, (long)layout.offset, SEEK_SET))
        return "Cannot seek to bitmap pixels";

    uint8_t *pixels = malloc(layout.output_bytes);
    uint8_t *row = malloc(layout.pitch);
    if (!pixels || !row) {
        free(row);
        free(pixels);
        return "Cannot allocate bitmap pixels";
    }

    /* Positive-height BMPs store the bottom row first. */
    for (size_t y = layout.height; y > 0; --y) {
        size_t bytes = y == 1 ? layout.row_bytes : layout.pitch;
        if (fread(row, 1, bytes, file) != bytes) {
            free(row);
            free(pixels);
            return "Cannot read bitmap row";
        }
        uint8_t *out = pixels + (y - 1) * layout.width * format;
        decode_row(out, row, &layout, format, palette, y == layout.height);
    }
    free(row);
    *image = (StccBitmap){pixels, layout.output_bytes, layout.width, layout.height};
    return NULL;
}

const char *stcc_load_bitmap(const char *path, StccPixelFormat format, StccBitmap *image) {
    if (format != STCC_PIXELS_INDEXED && format != STCC_PIXELS_RGB565)
        return "Invalid bitmap display depth";
    FILE *file = fopen(path, "rb");
    if (!file)
        return "Cannot open game bitmap";

    StccBitmap decoded;
    const char *error = decode_bitmap(file, format, &decoded);
    if (fclose(file) && !error) {
        free(decoded.pixels);
        return "Cannot close game bitmap";
    }
    if (error)
        return error;

    if (format == STCC_PIXELS_INDEXED)
        stcc_request_palette(STCC_PALETTE_SKY);
    *image = decoded;
    return NULL;
}
