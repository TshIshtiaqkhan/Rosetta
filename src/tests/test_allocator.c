#include "../core/allocator.h"

#include <assert.h>
#include <stdint.h>
#include <string.h>

int main(void)
{
    roseta_allocator_reset();
    RosetaAllocatorStats stats;
    roseta_allocator_stats(&stats);
    assert(stats.arena_bytes == 1024U * 1024U);
    assert(stats.free_blocks == 1);
    assert(stats.allocated_blocks == 0);
    assert(stats.largest_free == stats.free_bytes);
    assert(stats.errors == 0);

    unsigned char *first = roseta_alloc(100);
    unsigned char *second = roseta_alloc(200);
    assert(first != NULL && second != NULL);
    memset(first, 0xAA, 100);
    memset(second, 0xBB, 200);
    roseta_allocator_stats(&stats);
    assert(stats.allocated_blocks == 2);
    assert(stats.in_use_bytes >= 300);

    /* Freeing neighbours joins them back into one free block. */
    roseta_free(first);
    roseta_free(second);
    roseta_allocator_stats(&stats);
    assert(stats.allocated_blocks == 0);
    assert(stats.free_blocks == 1);
    assert(stats.largest_free == stats.free_bytes);

    /* A double free is counted, not silently accepted. */
    unsigned char *third = roseta_alloc(64);
    assert(third != NULL);
    roseta_free(third);
    roseta_free(third);
    roseta_allocator_stats(&stats);
    assert(stats.errors == 1);

    /* calloc clears memory. */
    unsigned char *zeroed = roseta_calloc(32, 4);
    assert(zeroed != NULL);
    for (size_t i = 0; i < 128; ++i) assert(zeroed[i] == 0);

    /* realloc preserves the old bytes when it has to move. */
    for (size_t i = 0; i < 32; ++i) zeroed[i] = (unsigned char)i;
    unsigned char *larger = roseta_realloc(zeroed, 4096);
    assert(larger != NULL);
    for (size_t i = 0; i < 32; ++i) assert(larger[i] == (unsigned char)i);
    roseta_free(larger);

    /* The arena is finite and reports failure instead of corrupting memory. */
    void *blocks[8];
    size_t taken = 0;
    for (; taken < 8; ++taken) {
        blocks[taken] = roseta_alloc(200U * 1024U);
        if (blocks[taken] == NULL) break;
    }
    assert(taken < 8);
    for (size_t i = 0; i < taken; ++i) roseta_free(blocks[i]);

    roseta_allocator_reset();
    roseta_allocator_stats(&stats);
    assert(stats.errors == 0 && stats.allocated_blocks == 0);

    return 0;
}
