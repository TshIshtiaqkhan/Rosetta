#ifndef ROSETTA_WATCH_H
#define ROSETTA_WATCH_H

#include "repository.h"

/*
 * A cheap fingerprint of the working tree (paths, sizes and modification
 * times, excluding .rosetta). Used by `tree --watch` and auto-save.
 */
int rosetta_worktree_fingerprint(const char *root, unsigned long long *fingerprint);

/* Redraws the tree whenever the working tree changes until Ctrl-C. */
int rosetta_tree_watch(const char *root, const RosettaTreeOptions *options, unsigned int interval_ms);

#endif
