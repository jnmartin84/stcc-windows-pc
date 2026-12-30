#include "platform_sdl.h"
#include "game/platform.h"
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#ifdef _WIN32
#include <direct.h>
#include <io.h>
#ifndef S_ISDIR
#define S_ISDIR(mode) (((mode) & _S_IFMT) == _S_IFDIR)
#define S_ISREG(mode) (((mode) & _S_IFMT) == _S_IFREG)
#endif
#else
#include <dirent.h>
#include <unistd.h>
#endif
typedef struct FileChoice {
    char *name;
    int directory;
} FileChoice;

static char *file_join(const char *directory, const char *name) {
    size_t a = strlen(directory), b = strlen(name);
    char *out;
#ifdef _WIN32
    if (b >= 3 && name[1] == ':') {
        out = malloc(b + 1);
        if (out)
            memcpy(out, name, b + 1);
        return out;
    }
#endif
    if (a > SIZE_MAX - b - 2)
        return NULL;
    out = malloc(a + b + 2);
    if (out)
        snprintf(out, a + b + 2, "%s/%s", directory, name);
    return out;
}

static unsigned file_fold(unsigned c) {
    return c >= 'a' && c <= 'z' ? c - 'a' + 'A' : c;
}

static int file_compare_names(const char *a, const char *b) {
    while (*a && *b) {
        int delta = (int)file_fold((unsigned char)*a++) - (int)file_fold((unsigned char)*b++);
        if (delta)
            return delta;
    }
    return (unsigned char)*a - (unsigned char)*b;
}

static int file_compare(const void *a, const void *b) {
    const FileChoice *x = a, *y = b;
    if (x->directory != y->directory)
        return y->directory - x->directory;
    return file_compare_names(x->name, y->name);
}

static int file_collect(FileChoice **items,
                        size_t *count,
                        const char *directory,
                        const char *name,
                        const char *extension) {
    struct stat info;
    char *full;
    size_t n = strlen(name), ext = strlen(extension);
    FileChoice *more;
    if (!strcmp(name, ".") || !strcmp(name, ".."))
        return 1;
    full = file_join(directory, name);
    if (!full)
        return 0;
    if (stat(full, &info)) {
        free(full);
        return 1;
    }
    free(full);
    if (!S_ISDIR(info.st_mode) &&
        (!S_ISREG(info.st_mode) || n < ext || file_compare_names(name + n - ext, extension)))
        return 1;
    if (*count >= SIZE_MAX / sizeof **items - 1)
        return 0;
    more = realloc(*items, (*count + 1) * sizeof **items);
    if (!more)
        return 0;
    *items = more;
    more[*count].name = malloc(n + 1);
    if (!more[*count].name)
        return 0;
    memcpy(more[*count].name, name, n + 1);
    more[*count].directory = S_ISDIR(info.st_mode);
    ++*count;
    return 1;
}

static int
file_list(const char *directory, const char *extension, FileChoice **items, size_t *count) {
    int okay = 1;
#ifdef _WIN32
    struct _finddata_t item;
    intptr_t search;
    char *pattern = file_join(directory, "*");
    if (!pattern)
        return 0;
    if (!*directory) {
        free(pattern);
        char drive[] = "A:/";
        unsigned letter;
        for (letter = 0; letter < 26; ++letter) {
            drive[0] = (char)('A' + letter);
            if (!file_collect(items, count, "", drive, extension))
                return 0;
        }
        return 1;
    }
    search = _findfirst(pattern, &item);
    free(pattern);
    if (search == -1)
        return 0;
    do {
        if (!file_collect(items, count, directory, item.name, extension)) {
            okay = 0;
            break;
        }
    } while (_findnext(search, &item) == 0);
    _findclose(search);
#else
    DIR *search = opendir(directory);
    struct dirent *item;
    if (!search)
        return 0;
    while ((item = readdir(search)) != NULL)
        if (!file_collect(items, count, directory, item->d_name, extension)) {
            okay = 0;
            break;
        }
    closedir(search);
#endif
    if (*count > 1)
        qsort(*items, *count, sizeof **items, file_compare);
    return okay;
}

static void file_list_free(FileChoice *items, size_t count) {
    size_t i;
    for (i = 0; i < count; ++i)
        free(items[i].name);
    free(items);
}

static void file_parent(char *directory) {
    size_t n = strlen(directory), root = 1;
#ifdef _WIN32
    if (n >= 3 && directory[1] == ':')
        root = 3;
    else if (n >= 2 && (directory[0] == '/' || directory[0] == '\\') &&
             directory[1] == directory[0]) {
        size_t i = 2;
        unsigned parts = 0;
        while (i < n && parts < 2) {
            while (i < n && directory[i] != '/' && directory[i] != '\\')
                ++i;
            ++parts;
            if (i < n)
                ++i;
        }
        root = i;
    }
    if (n <= root) {
        directory[0] = 0;
        return;
    }
#endif
    while (n > root && (directory[n - 1] == '/' || directory[n - 1] == '\\'))
        directory[--n] = 0;
    while (n > root && directory[n - 1] != '/' && directory[n - 1] != '\\')
        directory[--n] = 0;
    if (n > root)
        directory[n - 1] = 0;
}

char *stcc_platform_absolute_path(const char *path) {
#ifdef _WIN32
    return path ? _fullpath(NULL, path, 0) : NULL;
#else
    char *joined, *cwd, *out;
    size_t i = 0, length = 1;
    if (!path)
        return NULL;
    if (path[0] == '/') {
        joined = malloc(strlen(path) + 1);
        if (joined)
            strcpy(joined, path);
    } else {
        cwd = getcwd(NULL, 0);
        if (!cwd)
            return NULL;
        joined = file_join(cwd, path);
        free(cwd);
    }
    if (!joined)
        return NULL;
    out = malloc(strlen(joined) + 2);
    if (!out) {
        free(joined);
        return NULL;
    }
    out[0] = '/';
    while (joined[i] == '/')
        ++i;
    while (joined[i]) {
        size_t start = i, n;
        while (joined[i] && joined[i] != '/')
            ++i;
        n = i - start;
        if (n == 2 && joined[start] == '.' && joined[start + 1] == '.') {
            if (length > 1) {
                while (length > 1 && out[length - 1] != '/')
                    --length;
                if (length > 1)
                    --length;
            }
        } else if (n && !(n == 1 && joined[start] == '.')) {
            if (length > 1)
                out[length++] = '/';
            memcpy(out + length, joined + start, n);
            length += n;
        }
        while (joined[i] == '/')
            ++i;
    }
    out[length] = 0;
    free(joined);
    return out;
#endif
}

/* Numbered buttons leave room for long paths in the message area. */
int stcc_platform_choose_file(const char *title,
                              const char *initial,
                              const char *extension,
                              char **selected) {
    enum {
        PAGE = 8
    };

    static const char *const numbers[PAGE] = {"1", "2", "3", "4", "5", "6", "7", "8"};

    char *directory;
    size_t page = 0;
    int result = 0;
    if (!selected)
        return -1;
    *selected = NULL;
    stcc_sdl.failure[0] = 0;
    if (!stcc_sdl.window) {
        snprintf(
            stcc_sdl.failure, sizeof stcc_sdl.failure, "File selection requires an SDL window");
        return -1;
    }
    directory = stcc_platform_absolute_path(initial);
    if (!directory) {
        snprintf(
            stcc_sdl.failure, sizeof stcc_sdl.failure, "File selection has no initial directory");
        return -1;
    }
    {
        struct stat info;
        if (stat(directory, &info) || !S_ISDIR(info.st_mode))
            file_parent(directory);
    }
    for (;;) {
        FileChoice *items = NULL;
        size_t count = 0, i, n, text_bytes, used;
        char *message;
        const char *buttons[PAGE + 4];
        int previous = -1, next = -1;
        int button_count = 0;
        int listed = file_list(directory, extension, &items, &count);
        if (page >= count)
            page = 0;
        n = count - page;
        if (n > PAGE)
            n = PAGE;
        text_bytes = strlen(directory) + 256;
        for (i = 0; i < n; ++i)
            text_bytes += strlen(items[page + i].name) + 32;
        message = malloc(text_bytes);
        if (!message) {
            file_list_free(items, count);
            result = -1;
            break;
        }
        used = (size_t)snprintf(message,
                                text_bytes,
                                "%s\n\n%s",
                                *directory ? directory : "Computer",
                                listed ? "" : "Unable to read this directory.\n");
        for (i = 0; i < n; ++i) {
            used += (size_t)snprintf(message + used,
                                     text_bytes - used,
                                     "%u. %s%s\n",
                                     (unsigned)i + 1,
                                     items[page + i].directory ? "[Folder] " : "",
                                     items[page + i].name);
            buttons[button_count++] = numbers[i];
        }
        if (!count)
            snprintf(message + used, text_bytes - used, "No matching files.\n");

        if (page) {
            previous = button_count;
            buttons[button_count++] = "Previous";
        }
        if (page + n < count) {
            next = button_count;
            buttons[button_count++] = "Next";
        }
        int up = button_count;
        buttons[button_count++] = "Up";
        int cancel = button_count;
        buttons[button_count++] = "Cancel";

        int chosen = stcc_platform_choice(title, message, buttons, button_count, 0, cancel);
        free(message);
        if (chosen < 0)
            result = -1;
        else if (chosen < (int)n) {
            char *path = file_join(directory, items[page + (size_t)chosen].name);
            if (!path) {
                result = -1;
                chosen = -1;
            } else if (items[page + (size_t)chosen].directory) {
                free(directory);
                directory = path;
                page = 0;
            } else {
                *selected = path;
                result = 1;
            }
        } else if (chosen == up) {
            file_parent(directory);
            page = 0;
        } else if (chosen == previous)
            page = page >= PAGE ? page - PAGE : 0;
        else if (chosen == next)
            page += PAGE;
        file_list_free(items, count);
        if (result || chosen < 0 || chosen == cancel)
            break;
    }
    free(directory);
    if (result < 0 && !stcc_sdl.failure[0])
        snprintf(stcc_sdl.failure, sizeof stcc_sdl.failure, "File selector allocation failed");
    return result;
}

int stcc_platform_open_document(const char *path) {
    static const char hex[] = "0123456789ABCDEF";
    char *absolute, *uri, *out;
    const unsigned char *in;
    size_t length;
    int result;
    if (!stcc_sdl.window || (SDL_GetWindowFlags(stcc_sdl.window) & SDL_WINDOW_HIDDEN)) {
        snprintf(stcc_sdl.failure,
                 sizeof stcc_sdl.failure,
                 "Document opening requires a visible SDL window");
        return 0;
    }
    absolute = stcc_platform_absolute_path(path);
    if (!absolute)
        return 0;
    length = strlen(absolute);
    if (length > (SIZE_MAX - 10) / 3) {
        free(absolute);
        return 0;
    }
    uri = malloc(length * 3 + 10);
    if (!uri) {
        free(absolute);
        return 0;
    }
    memcpy(uri, "file://", 7);
    out = uri + 7;
    if (absolute[0] != '/')
        *out++ = '/';
    for (in = (const unsigned char *)absolute; *in; ++in) {
        unsigned char c = *in == '\\' ? '/' : *in;
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
            strchr("/-_.~:", c))
            *out++ = (char)c;
        else {
            *out++ = '%';
            *out++ = hex[c >> 4];
            *out++ = hex[c & 15];
        }
    }
    *out = 0;
    result = SDL_OpenURL(uri);
    free(uri);
    free(absolute);
    return result == 0 ? 1 : stcc_sdl_fail("Open game documentation");
}
