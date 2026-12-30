#ifndef STCC_GAME_ARCHIVE_H
#define STCC_GAME_ARCHIVE_H

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

typedef struct StccArchive {
    FILE *file;
    uint32_t bytes, count;
    uint32_t *offsets;
    uint8_t *buffer;
    size_t capacity;
} StccArchive;

typedef struct StccArchiveEntry {
    const uint8_t *data;
    size_t bytes;
} StccArchiveEntry;

/* Takes ownership of file, including a directory read failure. */
bool stcc_archive_open(StccArchive *archive, FILE *file, const char *name);
bool stcc_archive_open_data(StccArchive *archive, const char *relative);
void stcc_archive_close(StccArchive *archive);
const char *stcc_archive_error(void);

/* An entry borrows the archive's buffer until the next read or close. */
bool stcc_archive_read(StccArchive *archive, uint32_t index, StccArchiveEntry *entry);

#endif
