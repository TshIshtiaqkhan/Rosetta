#ifndef ROSETTA_AUTOSAVE_H
#define ROSETTA_AUTOSAVE_H

#include <stddef.h>

/*
 * Auto-save runs as a detached process. Each interval it looks for working
 * tree changes, stages them, and submits a normal FIFO background job so the
 * snapshot appears in `rosetta jobs`.
 */
int rosetta_autosave_on(const char *root, unsigned long interval_seconds);
int rosetta_autosave_off(const char *root);
int rosetta_autosave_status(const char *root);
int rosetta_autosave_info(const char *root, int *running, unsigned long *interval_seconds);

#endif
