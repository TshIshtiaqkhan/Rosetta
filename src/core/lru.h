#ifndef ROSETTA_LRU_H
#define ROSETTA_LRU_H

#include <stddef.h>

/*
 * Small least-recently-used cache for raw commit records. Backed by the
 * in-house hash table for lookup and a usage counter for recency.
 */
typedef struct RosettaLru RosettaLru;

RosettaLru *rosetta_lru_new(size_t capacity);
void rosetta_lru_free_cache(RosettaLru *cache);
int rosetta_lru_get(RosettaLru *cache, const char *key, char **data, size_t *length);
int rosetta_lru_put(RosettaLru *cache, const char *key, const char *data, size_t length);
void rosetta_lru_release(void *data);
void rosetta_lru_stats(const RosettaLru *cache, size_t *hits, size_t *misses, size_t *entries);

#endif
