#ifndef ROSETTA_LOCK_H
#define ROSETTA_LOCK_H

/*
 * Repository lock. One process at a time may mutate .rosetta/.
 * The lock is advisory (flock) and lives in .rosetta/lock.
 */
typedef struct {
    int fd;
} RosettaLock;

int rosetta_lock_acquire(const char *root, RosettaLock *lock);
void rosetta_lock_release(RosettaLock *lock);

#endif
