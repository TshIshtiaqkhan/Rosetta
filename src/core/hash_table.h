#ifndef ROSETTA_HASH_TABLE_H
#define ROSETTA_HASH_TABLE_H

#include <stddef.h>

typedef struct {
    char *key;
    int value;
    int used;
} RosettaHashSlot;

typedef struct {
    RosettaHashSlot *slots;
    size_t capacity;
    size_t count;
} RosettaHashTable;

void rosetta_hash_table_init(RosettaHashTable *table);
void rosetta_hash_table_free(RosettaHashTable *table);
int rosetta_hash_table_contains(const RosettaHashTable *table, const char *key);
int rosetta_hash_table_insert(RosettaHashTable *table, const char *key);
int rosetta_hash_table_insert_value(RosettaHashTable *table, const char *key, int value);
int rosetta_hash_table_get(const RosettaHashTable *table, const char *key, int *value);

#endif
