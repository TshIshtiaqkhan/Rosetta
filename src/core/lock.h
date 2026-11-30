#ifndef ROSETA_LOCK_H
#define ROSETA_LOCK_H

/*
 * Repository lock. One process at a time may mutate .roseta/.
 * The lock is advisory (flock) and lives in .roseta/lock.
 */
typedef struct {
    int fd;
} RosetaLock;

int roseta_lock_acquire(const char *root, RosetaLock *lock);
void roseta_lock_release(RosetaLock *lock);

#endif
