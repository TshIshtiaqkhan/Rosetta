#ifndef ROSETTA_PAGER_H
#define ROSETTA_PAGER_H

#include <sys/types.h>

typedef struct {
    int active;
    int saved_stdout;
    pid_t child;
    void (*old_sigpipe)(int);
} RosettaPager;

/*
 * Sends command output through the user's pager when stdout is a terminal.
 * Non-terminal output and ROSETTA_NO_PAGER=1 pass through untouched.
 * begin() returns 0 when paging started, 1 when output should go straight
 * to stdout, and -1 on error (also treated as no paging).
 */
int rosetta_pager_begin(RosettaPager *pager);
int rosetta_pager_end(RosettaPager *pager);

#endif
