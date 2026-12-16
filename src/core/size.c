#define _POSIX_C_SOURCE 200809L

#include "size.h"
#include "hash_table.h"
#include "repository.h"

#include <dirent.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

typedef struct {
    char id[65];
    unsigned long long bytes;
} SnapshotSize;

static int path_join(const char *root, const char *relative, char *path, size_t capacity)
{
    int written = snprintf(path, capacity, "%s/%s", root, relative);
    return written >= 0 && (size_t)written < capacity ? 0 : -1;
}

static int valid_id(const char *name)
{
    if (strlen(name) != 64) return 0;
    for (size_t i = 0; i < 64; ++i)
        if (!((name[i] >= '0' && name[i] <= '9') || (name[i] >= 'a' && name[i] <= 'f'))) return 0;
    return 1;
}

static int compare_sizes(const void *left, const void *right)
{
    const SnapshotSize *a = left;
    const SnapshotSize *b = right;
    if (a->bytes != b->bytes) return a->bytes > b->bytes ? -1 : 1;
    return strcmp(a->id, b->id);
}

static int compare_ids(const void *left, const void *right)
{
    return strcmp(((const SnapshotSize *)left)->id, ((const SnapshotSize *)right)->id);
}

static unsigned long long object_size(const char *root, const char *hash)
{
    char path[PATH_MAX];
    char relative[96];
    struct stat status;
    int written = snprintf(relative, sizeof(relative), ".rosetta/objects/%s", hash);
    if (written < 0 || (size_t)written >= sizeof(relative) || path_join(root, relative, path, sizeof(path)) != 0) return 0;
    if (stat(path, &status) != 0 || status.st_size < 0) return 0;
    return (unsigned long long)status.st_size;
}

int rosetta_size(const char *root, int sort)
{
    char directory[PATH_MAX];
    if (path_join(root, ".rosetta/commits", directory, sizeof(directory)) != 0) return -1;
    DIR *dir = opendir(directory);
    if (dir == NULL) return errno == ENOENT ? 0 : -1;
    RosettaHashTable seen;
    rosetta_hash_table_init(&seen);
    size_t capacity = 16, count = 0;
    SnapshotSize *snapshots = malloc(capacity * sizeof(*snapshots));
    if (snapshots == NULL) { rosetta_hash_table_free(&seen); (void)closedir(dir); return -1; }
    unsigned long long total = 0;

    struct dirent *entry;
    while ((entry = readdir(dir)) != NULL) {
        if (!valid_id(entry->d_name)) continue;
        RosettaCommit commit;
        if (rosetta_load_commit(root, entry->d_name, &commit) != 0) continue;
        unsigned long long bytes = 0;
        for (size_t i = 0; i < commit.entries.count; ++i) {
            const char *hash = commit.entries.items[i].hash;
            if (rosetta_hash_table_contains(&seen, hash)) continue;
            if (rosetta_hash_table_insert(&seen, hash) != 0) continue;
            unsigned long long size = object_size(root, hash);
            bytes += size;
            total += size;
        }
        char path[PATH_MAX];
        char relative[96];
        struct stat status;
        int written = snprintf(relative, sizeof(relative), ".rosetta/commits/%s", entry->d_name);
        if (written >= 0 && (size_t)written < sizeof(relative) &&
            path_join(root, relative, path, sizeof(path)) == 0 && stat(path, &status) == 0 && status.st_size > 0)
            bytes += (unsigned long long)status.st_size;

        if (count == capacity) {
            capacity *= 2;
            SnapshotSize *grown = realloc(snapshots, capacity * sizeof(*snapshots));
            if (grown == NULL) { rosetta_commit_free(&commit); break; }
            snapshots = grown;
        }
        memcpy(snapshots[count].id, entry->d_name, 65);
        snapshots[count].bytes = bytes;
        count++;
        rosetta_commit_free(&commit);
    }
    (void)closedir(dir);
    rosetta_hash_table_free(&seen);

    if (count == 0) {
        free(snapshots);
        puts("No snapshots yet, so the project is using almost no space.");
        return 0;
    }
    qsort(snapshots, count, sizeof(*snapshots), sort ? compare_sizes : compare_ids);
    if (sort) puts("Largest snapshots first:");
    for (size_t i = 0; i < count; ++i)
        printf("commit %.12s  %llu bytes\n", snapshots[i].id, snapshots[i].bytes);
    printf("Total unique data: %llu bytes across %zu snapshots.\n", total, count);
    free(snapshots);
    return 0;
}
