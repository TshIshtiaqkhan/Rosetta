#ifndef ROSETTA_ALLOCATOR_H
#define ROSETTA_ALLOCATOR_H

#include <stddef.h>

/*
 * First-fit free-list allocator over a static arena. Used for Rosetta's
 * internal buffers (the commit cache), not for the repository's file data.
 */
void *rosetta_alloc(size_t size);
void rosetta_free(void *pointer);
void *rosetta_calloc(size_t count, size_t size);
void *rosetta_realloc(void *pointer, size_t size);

typedef struct {
    size_t arena_bytes;
    size_t in_use_bytes;
    size_t allocated_blocks;
    size_t free_blocks;
    size_t free_bytes;
    size_t largest_free;
    size_t errors;
} RosettaAllocatorStats;

void rosetta_allocator_stats(RosettaAllocatorStats *stats);
void rosetta_allocator_reset(void);

#endif
