#ifndef ROSETA_HASH_TABLE_H
#define ROSETA_HASH_TABLE_H

#include <stddef.h>

typedef struct {
    char *key;
    int used;
} RosetaHashSlot;

typedef struct {
    RosetaHashSlot *slots;
    size_t capacity;
    size_t count;
} RosetaHashTable;

void roseta_hash_table_init(RosetaHashTable *table);
void roseta_hash_table_free(RosetaHashTable *table);
int roseta_hash_table_contains(const RosetaHashTable *table, const char *key);
int roseta_hash_table_insert(RosetaHashTable *table, const char *key);

#endif
