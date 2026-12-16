#include "../core/allocator.h"

#include <assert.h>
#include <stdint.h>
#include <string.h>

int main(void)
{
    rosetta_allocator_reset();
    RosettaAllocatorStats stats;
    rosetta_allocator_stats(&stats);
    assert(stats.arena_bytes == 1024U * 1024U);
    assert(stats.free_blocks == 1);
    assert(stats.allocated_blocks == 0);
    assert(stats.largest_free == stats.free_bytes);
    assert(stats.errors == 0);

    unsigned char *first = rosetta_alloc(100);
    unsigned char *second = rosetta_alloc(200);
    assert(first != NULL && second != NULL);
    memset(first, 0xAA, 100);
    memset(second, 0xBB, 200);
    rosetta_allocator_stats(&stats);
    assert(stats.allocated_blocks == 2);
    assert(stats.in_use_bytes >= 300);

    /* Freeing neighbours joins them back into one free block. */
    rosetta_free(first);
    rosetta_free(second);
    rosetta_allocator_stats(&stats);
    assert(stats.allocated_blocks == 0);
    assert(stats.free_blocks == 1);
    assert(stats.largest_free == stats.free_bytes);

    /* A double free is counted, not silently accepted. */
    unsigned char *third = rosetta_alloc(64);
    assert(third != NULL);
    rosetta_free(third);
    rosetta_free(third);
    rosetta_allocator_stats(&stats);
    assert(stats.errors == 1);

    /* calloc clears memory. */
    unsigned char *zeroed = rosetta_calloc(32, 4);
    assert(zeroed != NULL);
    for (size_t i = 0; i < 128; ++i) assert(zeroed[i] == 0);

    /* realloc preserves the old bytes when it has to move. */
    for (size_t i = 0; i < 32; ++i) zeroed[i] = (unsigned char)i;
    unsigned char *larger = rosetta_realloc(zeroed, 4096);
    assert(larger != NULL);
    for (size_t i = 0; i < 32; ++i) assert(larger[i] == (unsigned char)i);
    rosetta_free(larger);

    /* The arena is finite and reports failure instead of corrupting memory. */
    void *blocks[8];
    size_t taken = 0;
    for (; taken < 8; ++taken) {
        blocks[taken] = rosetta_alloc(200U * 1024U);
        if (blocks[taken] == NULL) break;
    }
    assert(taken < 8);
    for (size_t i = 0; i < taken; ++i) rosetta_free(blocks[i]);

    rosetta_allocator_reset();
    rosetta_allocator_stats(&stats);
    assert(stats.errors == 0 && stats.allocated_blocks == 0);

    return 0;
}
