#ifndef ROSETA_ALLOCATOR_H
#define ROSETA_ALLOCATOR_H

#include <stddef.h>

/*
 * First-fit free-list allocator over a static arena. Used for Roseta's
 * internal buffers (the commit cache), not for the repository's file data.
 */
void *roseta_alloc(size_t size);
void roseta_free(void *pointer);
void *roseta_calloc(size_t count, size_t size);
void *roseta_realloc(void *pointer, size_t size);

typedef struct {
    size_t arena_bytes;
    size_t in_use_bytes;
    size_t allocated_blocks;
    size_t free_blocks;
    size_t free_bytes;
    size_t largest_free;
    size_t errors;
} RosetaAllocatorStats;

void roseta_allocator_stats(RosetaAllocatorStats *stats);
void roseta_allocator_reset(void);

#endif
