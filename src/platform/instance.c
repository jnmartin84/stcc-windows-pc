#include "instance.h"
#include <stdio.h>
#include <string.h>
#include <errno.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
static HANDLE instance;
#else
#include <fcntl.h>
#include <unistd.h>
static int instance = -1;
#endif
static char failure[256];

const char *stcc_platform_instance_error(void) {
    return failure;
}

int stcc_platform_instance_acquire(void) {
#ifdef _WIN32
    HANDLE acquired;
    if (instance) {
        snprintf(failure, sizeof failure, "STCC instance is already owned");
        return 0;
    }
    acquired = CreateMutexA(NULL, FALSE, "STCC");
    if (!acquired) {
        snprintf(failure,
                 sizeof failure,
                 "STCC instance mutex: Windows error %lu",
                 (unsigned long)GetLastError());
        return 0;
    }
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        CloseHandle(acquired);
        snprintf(failure, sizeof failure, "Another STCC instance is running");
        return 0;
    }
    instance = acquired;
#else
    char path[96];
    struct flock lock;
    int descriptor;
    if (instance >= 0) {
        snprintf(failure, sizeof failure, "STCC instance is already owned");
        return 0;
    }
    /* Retain the inode after close: unlinking a live lock permits two owners.
     * The OS releases this advisory lock even after an abnormal process exit. */
    snprintf(path, sizeof path, "/tmp/stcc-instance-%lu.lock", (unsigned long)getuid());
    descriptor = open(path, O_RDWR | O_CREAT, 0600);
    if (descriptor < 0) {
        snprintf(failure, sizeof failure, "STCC instance file: %s", strerror(errno));
        return 0;
    }
    memset(&lock, 0, sizeof lock);
    lock.l_type = F_WRLCK;
    lock.l_whence = SEEK_SET;
    if (fcntl(descriptor, F_SETLK, &lock) < 0) {
        int code = errno;
        close(descriptor);
        if (code == EACCES || code == EAGAIN)
            snprintf(failure, sizeof failure, "Another STCC instance is running");
        else
            snprintf(failure, sizeof failure, "STCC instance lock: %s", strerror(code));
        return 0;
    }
    (void)fcntl(descriptor, F_SETFD, FD_CLOEXEC);
    instance = descriptor;
#endif
    return 1;
}

void stcc_platform_instance_release(void) {
#ifdef _WIN32
    if (instance) {
        CloseHandle(instance);
        instance = NULL;
    }
#else
    if (instance >= 0) {
        close(instance);
        instance = -1;
    }
#endif
}
