#ifndef ROSETA_UNDO_H
#define ROSETA_UNDO_H

#include <stddef.h>

/*
 * Undo stack. Each mutating command pushes a snapshot of the index and HEAD
 * before it changes them. Undo pops the most recent snapshot and restores it.
 */
int roseta_undo_push(const char *root, const char *label, const char *index_data, size_t index_length,
                     const char *head);
int roseta_undo_pop(const char *root, char *label, size_t capacity);
int roseta_undo_preview(const char *root, char *label, size_t capacity);
size_t roseta_undo_count(const char *root);

#endif
