#define _POSIX_C_SOURCE 200809L
#include "hash_table.h"
#include "sha256.h"

#include <stdlib.h>
#include <string.h>

static size_t key_hash(const char *key, size_t capacity)
{
    RosettaSha256 context;
    unsigned char digest[32];
    rosetta_sha256_init(&context);
    rosetta_sha256_update(&context, key, strlen(key));
    rosetta_sha256_final(&context, digest);
    size_t value = 0;
    for (size_t i = 0; i < sizeof(value); ++i) value = (value << 8) | digest[i];
    return value % capacity;
}

void rosetta_hash_table_init(RosettaHashTable *table)
{
    memset(table, 0, sizeof(*table));
}

static int place(RosettaHashSlot *slots, size_t capacity, char *key, int value)
{
    size_t index = key_hash(key, capacity);
    while (slots[index].used) index = (index + 1) % capacity;
    slots[index].key = key;
    slots[index].value = value;
    slots[index].used = 1;
    return 0;
}

static int resize(RosettaHashTable *table)
{
    size_t capacity = table->capacity == 0 ? 16 : table->capacity * 2;
    RosettaHashSlot *slots = calloc(capacity, sizeof(*slots));
    if (slots == NULL) return -1;
    for (size_t i = 0; i < table->capacity; ++i)
        if (table->slots[i].used) place(slots, capacity, table->slots[i].key, table->slots[i].value);
    free(table->slots);
    table->slots = slots;
    table->capacity = capacity;
    return 0;
}

int rosetta_hash_table_contains(const RosettaHashTable *table, const char *key)
{
    if (table->capacity == 0) return 0;
    size_t index = key_hash(key, table->capacity);
    while (table->slots[index].used) {
        if (strcmp(table->slots[index].key, key) == 0) return 1;
        index = (index + 1) % table->capacity;
    }
    return 0;
}

int rosetta_hash_table_insert_value(RosettaHashTable *table, const char *key, int value)
{
    int existing;
    if (rosetta_hash_table_get(table, key, &existing)) return 0;
    if (table->capacity == 0 || (table->count + 1) * 10 >= table->capacity * 7)
        if (resize(table) != 0) return -1;
    char *copy = strdup(key);
    if (copy == NULL) return -1;
    place(table->slots, table->capacity, copy, value);
    table->count++;
    return 0;
}

int rosetta_hash_table_insert(RosettaHashTable *table, const char *key)
{
    return rosetta_hash_table_insert_value(table, key, 0);
}

int rosetta_hash_table_get(const RosettaHashTable *table, const char *key, int *value)
{
    if (table->capacity == 0) return 0;
    size_t index = key_hash(key, table->capacity);
    while (table->slots[index].used) {
        if (strcmp(table->slots[index].key, key) == 0) {
            if (value != NULL) *value = table->slots[index].value;
            return 1;
        }
        index = (index + 1) % table->capacity;
    }
    return 0;
}

void rosetta_hash_table_free(RosettaHashTable *table)
{
    for (size_t i = 0; i < table->capacity; ++i)
        if (table->slots[i].used) free(table->slots[i].key);
    free(table->slots);
    rosetta_hash_table_init(table);
}
