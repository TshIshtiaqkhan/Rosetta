#include "../core/allocator.h"
#include "../core/lru.h"

#include <assert.h>
#include <string.h>

static int fetch(RosettaLru *cache, const char *key, const char *expected)
{
    char *data = NULL;
    size_t length = 0;
    int result = rosetta_lru_get(cache, key, &data, &length);
    if (result == 0) {
        assert(length == strlen(expected));
        assert(memcmp(data, expected, length) == 0);
        rosetta_lru_release(data);
    }
    return result;
}

int main(void)
{
    rosetta_allocator_reset();
    RosettaLru *cache = rosetta_lru_new(2);
    assert(cache != NULL);

    assert(fetch(cache, "a", "") == 1);
    assert(rosetta_lru_put(cache, "a", "alpha", 5) == 0);
    assert(rosetta_lru_put(cache, "b", "bravo", 5) == 0);

    /* Reading "a" makes "b" the least recently used entry. */
    assert(fetch(cache, "a", "alpha") == 0);
    assert(rosetta_lru_put(cache, "c", "charlie", 7) == 0);
    assert(fetch(cache, "b", "") == 1);
    assert(fetch(cache, "a", "alpha") == 0);
    assert(fetch(cache, "c", "charlie") == 0);

    size_t hits = 0, misses = 0, entries = 0;
    rosetta_lru_stats(cache, &hits, &misses, &entries);
    assert(hits == 3);
    assert(misses == 2);
    assert(entries == 2);

    /* Replacing an existing key keeps the entry count stable. */
    assert(rosetta_lru_put(cache, "a", "ALPHA", 5) == 0);
    rosetta_lru_stats(cache, &hits, &misses, &entries);
    assert(entries == 2);
    assert(fetch(cache, "a", "ALPHA") == 0);

    rosetta_lru_free_cache(cache);
    return 0;
}
