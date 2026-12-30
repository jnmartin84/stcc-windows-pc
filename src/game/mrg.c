#include "mrg.h"
#include "asset_path.h"
#include "file_bytes.h"
#include <errno.h>
#include <stdlib.h>
#include <string.h>

static char diagnostic[384];

const char *stcc_archive_error(void) {
    return diagnostic[0] ? diagnostic : NULL;
}

static bool fail(const char *message, const char *path, int number) {
    snprintf(diagnostic,
             sizeof diagnostic,
             "%s%s%s%s%s",
             message,
             path ? ": " : "",
             path ? path : "",
             number ? ": " : "",
             number ? strerror(number) : "");
    return false;
}

void stcc_archive_close(StccArchive *archive) {
    if (archive->file)
        fclose(archive->file);
    free(archive->offsets);
    free(archive->buffer);
    *archive = (StccArchive){0};
}

/* MRG starts with a big-endian count and absolute offsets. Decode the
 * directory once while keeping the much larger payload on the disc. */
static bool read_directory(StccArchive *archive, const char *path) {
    FILE *file = archive->file;
    long length;
    if (fseek(file, 0, SEEK_END) || (length = ftell(file)) < 0 || fseek(file, 0, SEEK_SET))
        return fail("Cannot measure MRG archive", path, errno);
    if (length < 4 || (uint64_t)length > UINT32_MAX || (uint64_t)length > SIZE_MAX)
        return fail("Invalid MRG size", path, 0);
    archive->bytes = (uint32_t)length;

    uint8_t header[4];
    if (fread(header, 1, sizeof header, file) != sizeof header)
        return fail("Cannot read MRG count", path, errno);
    uint32_t count = stcc_read_be32(header);
    if (count > (archive->bytes - 4) / 4)
        return fail("MRG directory exceeds its file", path, 0);
    if (!count)
        return true;

    archive->count = count;
    archive->offsets = malloc(count * sizeof *archive->offsets);
    if (!archive->offsets)
        return fail("Cannot allocate MRG directory", path, 0);
    if (fread(archive->offsets, sizeof *archive->offsets, count, file) != count)
        return fail("Cannot read MRG directory", path, errno);
    for (uint32_t i = 0; i < count; ++i)
        archive->offsets[i] = stcc_read_be32((uint8_t *)&archive->offsets[i]);
    return true;
}

bool stcc_archive_open(StccArchive *archive, FILE *file, const char *name) {
    diagnostic[0] = 0;
    *archive = (StccArchive){.file = file};
    if (!file)
        return fail("Cannot open MRG archive", name, errno);

    if (read_directory(archive, name))
        return true;
    stcc_archive_close(archive);
    return false;
}

bool stcc_archive_open_data(StccArchive *archive, const char *relative) {
    char *path = stcc_asset_path(STCC_DATA_DIR, relative);
    if (!path) {
        *archive = (StccArchive){0};
        return fail("Missing MRG path", relative, 0);
    }

    bool opened = stcc_archive_open(archive, fopen(path, "rb"), path);
    free(path);
    return opened;
}

bool stcc_archive_read(StccArchive *archive, uint32_t index, StccArchiveEntry *entry) {
    if (index >= archive->count)
        return fail("Required MRG entry is outside its table", NULL, 0);
    uint32_t offset = archive->offsets[index];
    if (offset < 8u + (uint64_t)archive->count * 4u || offset > archive->bytes)
        return fail("Invalid MRG entry offset", NULL, 0);

    /* The size word immediately precedes the data. */
    FILE *file = archive->file;
    uint8_t size[4];
    if (fseek(file, (long)offset - 4L, SEEK_SET) || fread(size, 1, 4, file) != 4)
        return fail("Cannot read MRG entry size", NULL, errno);

    uint32_t bytes = stcc_read_be32(size);
    if (bytes > archive->bytes - offset)
        return fail("MRG entry exceeds its file", NULL, 0);
    size_t needed = bytes ? bytes : 1;
    if (needed > archive->capacity) {
        uint8_t *buffer = realloc(archive->buffer, needed);
        if (!buffer)
            return fail("Cannot allocate MRG entry", NULL, 0);
        archive->buffer = buffer;
        archive->capacity = needed;
    }

    if (fread(archive->buffer, 1, bytes, file) != bytes)
        return fail("Cannot read MRG entry", NULL, errno);
    *entry = (StccArchiveEntry){archive->buffer, bytes};
    return true;
}
