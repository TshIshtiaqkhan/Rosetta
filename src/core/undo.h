#ifndef ROSETTA_UNDO_H
#define ROSETTA_UNDO_H

#include <stddef.h>

/*
 * Undo stack. Each mutating command pushes a snapshot of the index and HEAD
 * before it changes them. Undo pops the most recent snapshot and restores it.
 */
int rosetta_undo_push(const char *root, const char *label, const char *index_data, size_t index_length,
                     const char *head);
int rosetta_undo_pop(const char *root, char *label, size_t capacity);
int rosetta_undo_preview(const char *root, char *label, size_t capacity);
size_t rosetta_undo_count(const char *root);

#endif
