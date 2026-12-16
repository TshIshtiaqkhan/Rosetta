#define _DEFAULT_SOURCE
#define _POSIX_C_SOURCE 200809L

#include "lock.h"

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <time.h>
#include <unistd.h>

#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

static long lock_timeout_ms(void)
{
    const char *value = getenv("ROSETTA_LOCK_TIMEOUT_MS");
    if (value == NULL || value[0] == '\0') return 2000;
    char *end;
    errno = 0;
    long parsed = strtol(value, &end, 10);
    if (errno != 0 || *end != '\0' || parsed < 0) return 2000;
    return parsed;
}

static void sleep_milliseconds(long milliseconds)
{
    struct timespec delay;
    delay.tv_sec = milliseconds / 1000;
    delay.tv_nsec = (milliseconds % 1000) * 1000000L;
    while (nanosleep(&delay, &delay) != 0 && errno == EINTR) { }
}

int rosetta_lock_acquire(const char *root, RosettaLock *lock)
{
    if (root == NULL || lock == NULL) return -1;
    lock->fd = -1;
    char path[PATH_MAX];
    int written = snprintf(path, sizeof(path), "%s/.rosetta/lock", root);
    if (written < 0 || (size_t)written >= sizeof(path)) return -1;
    int fd = open(path, O_RDWR | O_CREAT | O_CLOEXEC, 0600);
    if (fd < 0) return -1;
    long remaining = lock_timeout_ms();
    while (flock(fd, LOCK_EX | LOCK_NB) != 0) {
        if (errno != EWOULDBLOCK && errno != EINTR) {
            (void)close(fd);
            return -1;
        }
        if (remaining <= 0) {
            (void)close(fd);
            errno = EBUSY;
            return -1;
        }
        long step = remaining < 20 ? remaining : 20;
        sleep_milliseconds(step);
        remaining -= step;
    }
    lock->fd = fd;
    return 0;
}

void rosetta_lock_release(RosettaLock *lock)
{
    if (lock == NULL || lock->fd < 0) return;
    (void)flock(lock->fd, LOCK_UN);
    (void)close(lock->fd);
    lock->fd = -1;
}
