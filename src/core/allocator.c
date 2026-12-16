#define _POSIX_C_SOURCE 200809L

#include "allocator.h"

#include <stdint.h>
#include <string.h>

#define ARENA_BYTES (1024U * 1024U)
#define ALIGNMENT 16U
#define MAGIC 0x524F5345U

typedef struct Block {
    size_t size;
    int free;
    unsigned magic;
    struct Block *previous;
    struct Block *next;
} Block;

static _Alignas(ALIGNMENT) unsigned char arena[ARENA_BYTES];
static Block *first_block;
static size_t error_count;

static size_t align_size(size_t size)
{
    return (size + ALIGNMENT - 1) & ~(size_t)(ALIGNMENT - 1);
}

static void initialize(void)
{
    if (first_block != NULL) return;
    first_block = (Block *)arena;
    first_block->size = ARENA_BYTES - sizeof(Block);
    first_block->free = 1;
    first_block->magic = MAGIC;
    first_block->previous = NULL;
    first_block->next = NULL;
}

void rosetta_allocator_reset(void)
{
    first_block = NULL;
    error_count = 0;
    initialize();
}

void *rosetta_alloc(size_t size)
{
    initialize();
    if (size == 0) size = 1;
    size_t needed = align_size(size);
    for (Block *block = first_block; block != NULL; block = block->next) {
        if (!block->free || block->size < needed) continue;
        if (block->size >= needed + sizeof(Block) + ALIGNMENT) {
            Block *rest = (Block *)((unsigned char *)(block + 1) + needed);
            rest->size = block->size - needed - sizeof(Block);
            rest->free = 1;
            rest->magic = MAGIC;
            rest->previous = block;
            rest->next = block->next;
            if (rest->next != NULL) rest->next->previous = rest;
            block->next = rest;
            block->size = needed;
        }
        block->free = 0;
        return (void *)(block + 1);
    }
    return NULL;
}

void rosetta_free(void *pointer)
{
    if (pointer == NULL) return;
    Block *block = (Block *)pointer - 1;
    if (block->magic != MAGIC || block->free) {
        error_count++;
        return;
    }
    block->free = 1;
    if (block->next != NULL && block->next->free) {
        Block *next = block->next;
        block->size += sizeof(Block) + next->size;
        block->next = next->next;
        if (block->next != NULL) block->next->previous = block;
    }
    if (block->previous != NULL && block->previous->free) {
        Block *previous = block->previous;
        previous->size += sizeof(Block) + block->size;
        previous->next = block->next;
        if (previous->next != NULL) previous->next->previous = previous;
    }
}

void *rosetta_calloc(size_t count, size_t size)
{
    if (size != 0 && count > SIZE_MAX / size) return NULL;
    size_t total = count * size;
    void *memory = rosetta_alloc(total);
    if (memory != NULL) memset(memory, 0, total);
    return memory;
}

void *rosetta_realloc(void *pointer, size_t size)
{
    if (pointer == NULL) return rosetta_alloc(size);
    if (size == 0) { rosetta_free(pointer); return NULL; }
    Block *block = (Block *)pointer - 1;
    if (block->magic != MAGIC || block->free) { error_count++; return NULL; }
    size_t needed = align_size(size);
    if (block->size >= needed) return pointer;
    void *grown = rosetta_alloc(size);
    if (grown == NULL) return NULL;
    memcpy(grown, pointer, block->size);
    rosetta_free(pointer);
    return grown;
}

void rosetta_allocator_stats(RosettaAllocatorStats *stats)
{
    initialize();
    memset(stats, 0, sizeof(*stats));
    stats->arena_bytes = ARENA_BYTES;
    for (Block *block = first_block; block != NULL; block = block->next) {
        if (block->free) {
            stats->free_blocks++;
            stats->free_bytes += block->size;
            if (block->size > stats->largest_free) stats->largest_free = block->size;
        } else {
            stats->allocated_blocks++;
            stats->in_use_bytes += block->size;
        }
    }
    stats->errors = error_count;
}
