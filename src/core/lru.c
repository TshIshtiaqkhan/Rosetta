#define _POSIX_C_SOURCE 200809L

#include "lru.h"
#include "allocator.h"

#include <stdio.h>
#include <string.h>

typedef struct {
    char key[65];
    char *data;
    size_t length;
    unsigned long long used;
    int valid;
} LruEntry;

struct RosettaLru {
    LruEntry *entries;
    size_t capacity;
    size_t count;
    unsigned long long clock;
    size_t hits;
    size_t misses;
};

RosettaLru *rosetta_lru_new(size_t capacity)
{
    if (capacity == 0) capacity = 1;
    RosettaLru *cache = rosetta_calloc(1, sizeof(*cache));
    if (cache == NULL) return NULL;
    cache->entries = rosetta_calloc(capacity, sizeof(*cache->entries));
    if (cache->entries == NULL) {
        rosetta_free(cache);
        return NULL;
    }
    cache->capacity = capacity;
    return cache;
}

void rosetta_lru_free_cache(RosettaLru *cache)
{
    if (cache == NULL) return;
    for (size_t i = 0; i < cache->capacity; ++i) rosetta_free(cache->entries[i].data);
    rosetta_free(cache->entries);
    rosetta_free(cache);
}

static LruEntry *find_entry(RosettaLru *cache, const char *key)
{
    for (size_t i = 0; i < cache->capacity; ++i)
        if (cache->entries[i].valid && strcmp(cache->entries[i].key, key) == 0)
            return &cache->entries[i];
    return NULL;
}

int rosetta_lru_get(RosettaLru *cache, const char *key, char **data, size_t *length)
{
    if (cache == NULL || key == NULL || data == NULL || length == NULL) return -1;
    LruEntry *entry = find_entry(cache, key);
    if (entry == NULL) {
        cache->misses++;
        return 1;
    }
    char *copy = rosetta_alloc(entry->length == 0 ? 1 : entry->length);
    if (copy == NULL) return -1;
    if (entry->length > 0) memcpy(copy, entry->data, entry->length);
    entry->used = ++cache->clock;
    cache->hits++;
    *data = copy;
    *length = entry->length;
    return 0;
}

int rosetta_lru_put(RosettaLru *cache, const char *key, const char *data, size_t length)
{
    if (cache == NULL || key == NULL || (data == NULL && length != 0)) return -1;
    LruEntry *entry = find_entry(cache, key);
    if (entry == NULL) {
        if (cache->count < cache->capacity) {
            for (size_t i = 0; i < cache->capacity; ++i)
                if (!cache->entries[i].valid) { entry = &cache->entries[i]; break; }
            if (entry == NULL) return -1;
        } else {
            entry = &cache->entries[0];
            for (size_t i = 1; i < cache->capacity; ++i)
                if (cache->entries[i].used < entry->used) entry = &cache->entries[i];
            rosetta_free(entry->data);
            entry->data = NULL;
            entry->length = 0;
            entry->valid = 0;
            cache->count--;
        }
    }
    char *copy = rosetta_alloc(length == 0 ? 1 : length);
    if (copy == NULL) return -1;
    if (length > 0) memcpy(copy, data, length);
    if (entry->valid) rosetta_free(entry->data);
    snprintf(entry->key, sizeof(entry->key), "%s", key);
    entry->data = copy;
    entry->length = length;
    entry->used = ++cache->clock;
    if (!entry->valid) {
        entry->valid = 1;
        cache->count++;
    }
    return 0;
}

void rosetta_lru_release(void *data)
{
    rosetta_free(data);
}

void rosetta_lru_stats(const RosettaLru *cache, size_t *hits, size_t *misses, size_t *entries)
{
    if (cache == NULL) {
        if (hits != NULL) *hits = 0;
        if (misses != NULL) *misses = 0;
        if (entries != NULL) *entries = 0;
        return;
    }
    if (hits != NULL) *hits = cache->hits;
    if (misses != NULL) *misses = cache->misses;
    if (entries != NULL) *entries = cache->count;
}
