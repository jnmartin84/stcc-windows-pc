#include "file_path.h"
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <errno.h>
#include <fcntl.h>
#ifdef _WIN32
#include <direct.h>
#include <io.h>
#else
#include <unistd.h>
#include <dirent.h>
#endif

static unsigned char lower(unsigned char ch) {
    return ch >= 'A' && ch <= 'Z' ? ch + 'a' - 'A' : ch;
}

bool stcc_ascii_equal(const char *left, const char *right) {
    while (*left && *right)
        if (lower(*left++) != lower(*right++))
            return false;
    return *left == *right;
}

#ifndef _WIN32
static void match_case(char *path, size_t root) {
    struct stat info;
    if (!stat(path, &info))
        return;

    /* Check each component only on a miss. ASCII case folding preserves
     * length, so the spelling can be corrected in the same allocation. */
    for (char *slash = path + root; *slash;) {
        char *component = slash + 1;
        char *end = component + strcspn(component, "/");
        char saved = *end;
        *slash = *end = '\0';
        DIR *directory = opendir(*path ? path : "/");
        if (directory) {
            struct dirent *entry;
            while ((entry = readdir(directory))) {
                if (stcc_ascii_equal(component, entry->d_name)) {
                    memcpy(component, entry->d_name, end - component);
                    break;
                }
            }
            closedir(directory);
        }
        *slash = '/';
        *end = saved;
        slash = end;
    }
}
#endif

char *stcc_resolve_path(const char *root, const char *relative) {
    if (!root || !relative)
        return NULL;

    size_t prefix = strlen(root), length = strlen(relative);
    if (length > SIZE_MAX - 2 || prefix > SIZE_MAX - length - 2)
        return NULL;
    char *path = malloc(prefix + length + 2);
    if (!path)
        return NULL;
    memcpy(path, root, prefix);

    char *out = path + prefix;
    while (*relative) {
        relative += strspn(relative, "/\\");
        size_t bytes = strcspn(relative, "/\\");
        if (!bytes)
            break;
        if (bytes == 2 && !memcmp(relative, "..", bytes)) {
            free(path);
            return NULL;
        }
        if (bytes != 1 || *relative != '.') {
            *out++ = '/';
            memcpy(out, relative, bytes);
            out += bytes;
        }
        relative += bytes;
    }
    *out = '\0';
#ifndef _WIN32
    match_case(path, prefix);
#endif
    return path;
}

bool stcc_ensure_directory(const char *path) {
    if (!path)
        return false;

#ifdef _WIN32
    int result = _mkdir(path);
#else
    int result = mkdir(path, 0700);
#endif
    return !result || errno == EEXIST;
}

bool stcc_valid_filename(const char *name) {
    return !strpbrk(name, "/\\:") && strcmp(name, ".") && strcmp(name, "..");
}

const char *stcc_file_name(const char *path) {
    const char *name = path;
    for (; *path; ++path)
        if (*path == '/' || *path == '\\')
            name = path + 1;
    return name;
}

/* Create a profile or numbered save without truncating an earlier file. */
FILE *stcc_create_file(const char *path) {
#ifdef STCC_DREAMCAST
    /* KallistiOS /ram ignores O_EXCL. There is a single game writer. */
    struct stat info;
    if (stat(path, &info) == 0) {
        errno = EEXIST;
        return NULL;
    }
    if (errno != ENOENT)
        return NULL;
#endif

#ifdef _WIN32
    int fd = _open(path, _O_WRONLY | _O_CREAT | _O_EXCL | _O_BINARY, _S_IREAD | _S_IWRITE);
#else
    int fd = open(path, O_WRONLY | O_CREAT | O_EXCL, 0600);
#endif
    if (fd < 0)
        return NULL;
#ifdef _WIN32
    FILE *stream = _fdopen(fd, "wb");
#else
    FILE *stream = fdopen(fd, "wb");
#endif
    if (stream)
        return stream;

    int error = errno;
#ifdef _WIN32
    _close(fd);
#else
    close(fd);
#endif
    remove(path);
    errno = error;
    return NULL;
}

bool stcc_read_all(FILE *file, StccFileData *out) {
    long length;
    if (fseek(file, 0, SEEK_END) || (length = ftell(file)) < 0 || fseek(file, 0, SEEK_SET))
        return false;
    if ((uint64_t)length > SIZE_MAX || (uint64_t)length > UINT32_MAX)
        return false;

    size_t bytes = (size_t)length;
    uint8_t *data = malloc(bytes ? bytes : 1);
    if (!data)
        return false;
    if (fread(data, 1, bytes, file) != bytes || ferror(file)) {
        free(data);
        return false;
    }

    *out = (StccFileData){data, bytes};
    return true;
}
