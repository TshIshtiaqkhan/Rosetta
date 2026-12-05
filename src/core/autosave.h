#ifndef ROSETA_AUTOSAVE_H
#define ROSETA_AUTOSAVE_H

#include <stddef.h>

/*
 * Auto-save runs as a detached process. Each interval it looks for working
 * tree changes, stages them, and submits a normal FIFO background job so the
 * snapshot appears in `roseta jobs`.
 */
int roseta_autosave_on(const char *root, unsigned long interval_seconds);
int roseta_autosave_off(const char *root);
int roseta_autosave_status(const char *root);

#endif
