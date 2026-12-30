#ifndef STCC_FILE_PATH_H
#define STCC_FILE_PATH_H

#include <stdbool.h>
#include <stdio.h>
#include <stdint.h>

/* Paths returned here are owned by the caller. Existing files keep their
 * on-disk case. Missing files retain the requested spelling for creation. */
char *stcc_resolve_path(const char *root, const char *relative);
bool stcc_ascii_equal(const char *left, const char *right);

bool stcc_ensure_directory(const char *path);
bool stcc_valid_filename(const char *name);
const char *stcc_file_name(const char *path);
FILE *stcc_create_file(const char *path);

typedef struct StccFileData {
    uint8_t *data;
    size_t bytes;
} StccFileData;

/* On success the caller owns the bytes. The stream remains caller-owned. */
bool stcc_read_all(FILE *file, StccFileData *out);

#endif
