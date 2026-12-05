#ifndef ROSETA_WATCH_H
#define ROSETA_WATCH_H

#include "repository.h"

/*
 * A cheap fingerprint of the working tree (paths, sizes and modification
 * times, excluding .roseta). Used by `tree --watch` and auto-save.
 */
int roseta_worktree_fingerprint(const char *root, unsigned long long *fingerprint);

/* Redraws the tree whenever the working tree changes until Ctrl-C. */
int roseta_tree_watch(const char *root, const RosetaTreeOptions *options, unsigned int interval_ms);

#endif
