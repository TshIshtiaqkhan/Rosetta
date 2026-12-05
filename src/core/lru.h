#ifndef ROSETA_LRU_H
#define ROSETA_LRU_H

#include <stddef.h>

/*
 * Small least-recently-used cache for raw commit records. Backed by the
 * in-house hash table for lookup and a usage counter for recency.
 */
typedef struct RosetaLru RosetaLru;

RosetaLru *roseta_lru_new(size_t capacity);
void roseta_lru_free_cache(RosetaLru *cache);
int roseta_lru_get(RosetaLru *cache, const char *key, char **data, size_t *length);
int roseta_lru_put(RosetaLru *cache, const char *key, const char *data, size_t length);
void roseta_lru_release(void *data);
void roseta_lru_stats(const RosetaLru *cache, size_t *hits, size_t *misses, size_t *entries);

#endif
