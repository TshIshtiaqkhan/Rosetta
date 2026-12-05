#ifndef ROSETA_PAGER_H
#define ROSETA_PAGER_H

#include <sys/types.h>

typedef struct {
    int active;
    int saved_stdout;
    pid_t child;
    void (*old_sigpipe)(int);
} RosetaPager;

/*
 * Sends command output through the user's pager when stdout is a terminal.
 * Non-terminal output and ROSETA_NO_PAGER=1 pass through untouched.
 * begin() returns 0 when paging started, 1 when output should go straight
 * to stdout, and -1 on error (also treated as no paging).
 */
int roseta_pager_begin(RosetaPager *pager);
int roseta_pager_end(RosetaPager *pager);

#endif
