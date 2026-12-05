#include "../core/hash_table.h"

#include <assert.h>
#include <stdio.h>

int main(void)
{
    RosetaHashTable table;
    roseta_hash_table_init(&table);
    char keys[200][32];
    for (size_t i = 0; i < 200; ++i) {
        snprintf(keys[i], sizeof(keys[i]), "content-hash-%zu", i);
        assert(!roseta_hash_table_contains(&table, keys[i]));
        assert(roseta_hash_table_insert(&table, keys[i]) == 0);
        assert(roseta_hash_table_contains(&table, keys[i]));
        assert(roseta_hash_table_insert(&table, keys[i]) == 0);
    }
    assert(table.count == 200);
    assert(table.capacity >= 200);
    assert(!roseta_hash_table_contains(&table, "not-present"));
    for (size_t i = 0; i < 200; ++i) assert(roseta_hash_table_contains(&table, keys[i]));
    roseta_hash_table_free(&table);
    assert(table.count == 0 && table.capacity == 0);
    return 0;
}
