#define _POSIX_C_SOURCE 200809L

#include "gc.h"
#include "hash_table.h"
#include "lock.h"
#include "repository.h"

#include <dirent.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

typedef struct {
    char (*items)[65];
    size_t count;
    size_t capacity;
    size_t head;
} IdQueue;

static int path_join(const char *root, const char *relative, char *path, size_t capacity)
{
    int written = snprintf(path, capacity, "%s/%s", root, relative);
    return written >= 0 && (size_t)written < capacity ? 0 : -1;
}

static int valid_hash(const char *text)
{
    if (strlen(text) != 64) return 0;
    for (size_t i = 0; i < 64; ++i)
        if (!((text[i] >= '0' && text[i] <= '9') || (text[i] >= 'a' && text[i] <= 'f'))) return 0;
    return 1;
}

static int queue_push(IdQueue *queue, const char *id)
{
    if (!valid_hash(id)) return 0;
    if (queue->count == queue->capacity) {
        size_t capacity = queue->capacity == 0 ? 32 : queue->capacity * 2;
        char (*grown)[65] = realloc(queue->items, capacity * sizeof(*grown));
        if (grown == NULL) return -1;
        queue->items = grown;
        queue->capacity = capacity;
    }
    memcpy(queue->items[queue->count++], id, 65);
    return 0;
}

static int queue_pop(IdQueue *queue, char id[65])
{
    if (queue->head >= queue->count) return 0;
    memcpy(id, queue->items[queue->head++], 65);
    return 1;
}

/* Returns 0 on success. The buffer always has room for a trailing NUL. */
static int read_text_file(const char *path, char **data, size_t *length)
{
    FILE *file = fopen(path, "rb");
    if (file == NULL) return -1;
    size_t size = 0, capacity = 256;
    char *buffer = malloc(capacity);
    if (buffer == NULL) { (void)fclose(file); return -1; }
    for (;;) {
        if (size == capacity) {
            capacity *= 2;
            char *grown = realloc(buffer, capacity);
            if (grown == NULL) { free(buffer); (void)fclose(file); return -1; }
            buffer = grown;
        }
        size_t got = fread(buffer + size, 1, capacity - size, file);
        size += got;
        if (got == 0) break;
    }
    if (ferror(file) || fclose(file) != 0) { free(buffer); return -1; }
    if (size == capacity) {
        char *grown = realloc(buffer, capacity + 1);
        if (grown == NULL) { free(buffer); return -1; }
        buffer = grown;
    }
    buffer[size] = '\0';
    *data = buffer;
    *length = size;
    return 0;
}

static int mark_head_file(const char *path, IdQueue *queue)
{
    char *data;
    size_t length;
    if (read_text_file(path, &data, &length) != 0) return errno == ENOENT ? 0 : -1;
    while (length > 0 && (data[length - 1] == '\n' || data[length - 1] == '\r' ||
                          data[length - 1] == ' ' || data[length - 1] == '\t'))
        data[--length] = '\0';
    int result = length == 0 ? 0 : queue_push(queue, data);
    free(data);
    return result;
}

static int mark_hash(RosettaHashTable *objects, const char *hash)
{
    if (!valid_hash(hash)) return 0;
    if (rosetta_hash_table_contains(objects, hash)) return 0;
    return rosetta_hash_table_insert(objects, hash);
}

static int mark_index_data(const char *data, size_t length, RosettaHashTable *objects)
{
    size_t start = 0;
    while (start < length) {
        size_t end = start;
        while (end < length && data[end] != '\n') end++;
        if (end > start + 6 && strncmp(data + start, "entry ", 6) == 0) {
            size_t hash_start = end;
            while (hash_start > start + 7 && data[hash_start - 1] != ' ') hash_start--;
            if (end - hash_start == 64) {
                char hash[65];
                memcpy(hash, data + hash_start, 64);
                hash[64] = '\0';
                if (mark_hash(objects, hash) != 0) return -1;
            }
        }
        start = end + 1;
    }
    return 0;
}

static int mark_index_file(const char *path, RosettaHashTable *objects)
{
    char *data;
    size_t length;
    if (read_text_file(path, &data, &length) != 0) return errno == ENOENT ? 0 : -1;
    int result = mark_index_data(data, length, objects);
    free(data);
    return result;
}

static int sweep_directory(const char *root, const char *relative, RosettaHashTable *keep, size_t *removed)
{
    char directory[PATH_MAX];
    if (path_join(root, relative, directory, sizeof(directory)) != 0) return -1;
    DIR *dir = opendir(directory);
    if (dir == NULL) return errno == ENOENT ? 0 : -1;
    struct dirent *entry;
    int result = 0;
    while ((entry = readdir(dir)) != NULL) {
        if (entry->d_name[0] == '.' || !valid_hash(entry->d_name)) continue;
        if (rosetta_hash_table_contains(keep, entry->d_name)) continue;
        char path[PATH_MAX];
        int written = snprintf(path, sizeof(path), "%s/%s/%s", root, relative, entry->d_name);
        if (written < 0 || (size_t)written >= sizeof(path) || unlink(path) != 0) { result = -1; break; }
        (*removed)++;
    }
    (void)closedir(dir);
    return result;
}

int rosetta_gc(const char *root)
{
    if (root == NULL) return -1;
    RosettaLock lock;
    if (rosetta_lock_acquire(root, &lock) != 0) return -1;

    RosettaHashTable objects;
    rosetta_hash_table_init(&objects);
    RosettaHashTable commits;
    rosetta_hash_table_init(&commits);
    IdQueue queue = {0};
    int result = 0;

    char path[PATH_MAX];
    /* Roots: branch heads (including the current one), HEAD and undo snapshots. */
    if (path_join(root, ".rosetta/refs", path, sizeof(path)) == 0) {
        DIR *refs = opendir(path);
        if (refs != NULL) {
            struct dirent *entry;
            while ((entry = readdir(refs)) != NULL) {
                if (entry->d_name[0] == '.') continue;
                char branch[PATH_MAX];
                int written = snprintf(branch, sizeof(branch), "%s/.rosetta/refs/%s", root, entry->d_name);
                if (written < 0 || (size_t)written >= sizeof(branch)) continue;
                struct stat status;
                if (stat(branch, &status) != 0 || !S_ISREG(status.st_mode)) continue;
                if (mark_head_file(branch, &queue) != 0) { result = -1; break; }
            }
            (void)closedir(refs);
        }
    }
    if (result == 0 && path_join(root, ".rosetta/undo", path, sizeof(path)) == 0) {
        DIR *undo = opendir(path);
        if (undo != NULL) {
            struct dirent *entry;
            while ((entry = readdir(undo)) != NULL) {
                size_t length = strlen(entry->d_name);
                if (length < 6 || strcmp(entry->d_name + length - 5, ".head") != 0) continue;
                char head[PATH_MAX];
                int written = snprintf(head, sizeof(head), "%s/.rosetta/undo/%s", root, entry->d_name);
                if (written < 0 || (size_t)written >= sizeof(head)) continue;
                if (mark_head_file(head, &queue) != 0) { result = -1; break; }
            }
            (void)closedir(undo);
        }
    }
    /* The journal names the old and new heads; both must survive until recovery.
     * Old repositories may still carry the legacy commit.txn name. */
    if (result == 0) {
        char *journal = NULL;
        size_t length = 0;
        int found = 0, read_failed = 0;
        if (path_join(root, ".rosetta/journal.log", path, sizeof(path)) == 0) {
            if (read_text_file(path, &journal, &length) == 0) found = 1;
            else if (errno != ENOENT) read_failed = 1;
        }
        if (!found && !read_failed &&
            path_join(root, ".rosetta/commit.txn", path, sizeof(path)) == 0) {
            if (read_text_file(path, &journal, &length) == 0) found = 1;
            else if (errno != ENOENT) read_failed = 1;
        }
        if (read_failed) {
            free(journal);
            result = -1;
        } else if (found) {
            char *first = strchr(journal, '\n');
            if (first != NULL) {
                *first = '\0';
                if (strcmp(journal, "-") != 0 && queue_push(&queue, journal) != 0) result = -1;
                char *second = strchr(first + 1, '\n');
                if (second != NULL) {
                    *second = '\0';
                    if (queue_push(&queue, first + 1) != 0) result = -1;
                    if (result == 0 &&
                        mark_index_data(second + 1, length - (size_t)(second + 1 - journal), &objects) != 0)
                        result = -1;
                }
            }
            free(journal);
        }
    }

    /* Walk commit ancestry, marking referenced objects. */
    char id[65];
    while (result == 0 && queue_pop(&queue, id)) {
        if (rosetta_hash_table_contains(&commits, id)) continue;
        if (rosetta_hash_table_insert(&commits, id) != 0) { result = -1; break; }
        RosettaCommit commit;
        if (rosetta_load_commit(root, id, &commit) != 0) continue;
        for (size_t i = 0; i < commit.entries.count; ++i) {
            if (commit.entries.items[i].deleted) continue;
            if (mark_hash(&objects, commit.entries.items[i].hash) != 0) { result = -1; break; }
        }
        if (commit.parent[0] != '\0' && queue_push(&queue, commit.parent) != 0) result = -1;
        if (commit.merge_parent[0] != '\0' && queue_push(&queue, commit.merge_parent) != 0) result = -1;
        rosetta_commit_free(&commit);
    }

    /* The staging area and undo snapshots reference objects that are not yet saved. */
    if (result == 0 && path_join(root, ".rosetta/index", path, sizeof(path)) == 0)
        if (mark_index_file(path, &objects) != 0) result = -1;
    if (result == 0 && path_join(root, ".rosetta/undo", path, sizeof(path)) == 0) {
        DIR *undo = opendir(path);
        if (undo != NULL) {
            struct dirent *entry;
            while ((entry = readdir(undo)) != NULL) {
                size_t length = strlen(entry->d_name);
                if (length < 7 || strcmp(entry->d_name + length - 6, ".index") != 0) continue;
                char index_path[PATH_MAX];
                int written = snprintf(index_path, sizeof(index_path), "%s/.rosetta/undo/%s", root, entry->d_name);
                if (written < 0 || (size_t)written >= sizeof(index_path)) continue;
                if (mark_index_file(index_path, &objects) != 0) { result = -1; break; }
            }
            (void)closedir(undo);
        }
    }

    size_t removed_objects = 0, removed_commits = 0;
    if (result == 0)
        result = sweep_directory(root, ".rosetta/objects", &objects, &removed_objects);
    if (result == 0)
        result = sweep_directory(root, ".rosetta/commits", &commits, &removed_commits);

    rosetta_hash_table_free(&objects);
    rosetta_hash_table_free(&commits);
    free(queue.items);
    rosetta_lock_release(&lock);
    if (result != 0) return -1;
    if (removed_objects == 0 && removed_commits == 0) {
        puts("Nothing to clean up. Every saved file is still in use.");
    } else {
        printf("Removed %zu unused object%s and %zu old snapshot%s.\n", removed_objects,
               removed_objects == 1 ? "" : "s", removed_commits, removed_commits == 1 ? "" : "s");
        puts("Files still used by a snapshot or the staging area were kept.");
    }
    return 0;
}
