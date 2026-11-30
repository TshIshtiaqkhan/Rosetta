#define _XOPEN_SOURCE 700
#include "repository.h"
#include "hash_table.h"
#include "sha256.h"
#include "stage_queue.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <pwd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

#define META_LIMIT (16U * 1024U * 1024U)
#define PATH_LIMIT 4096U

typedef struct {
    char *data;
    size_t length;
    size_t capacity;
} Buffer;

static int read_head(const char *root, char head[65]);

static int buffer_append(Buffer *buffer, const void *data, size_t length)
{
    if (length > SIZE_MAX - buffer->length) return -1;
    size_t needed = buffer->length + length;
    if (needed > buffer->capacity) {
        size_t capacity = buffer->capacity == 0 ? 256 : buffer->capacity;
        while (capacity < needed) {
            if (capacity > SIZE_MAX / 2) return -1;
            capacity *= 2;
        }
        char *next = realloc(buffer->data, capacity);
        if (next == NULL) return -1;
        buffer->data = next;
        buffer->capacity = capacity;
    }
    memcpy(buffer->data + buffer->length, data, length);
    buffer->length += length;
    return 0;
}

static int append_text(Buffer *buffer, const char *text)
{
    return buffer_append(buffer, text, strlen(text));
}

static int append_hex(Buffer *buffer, const char *text)
{
    static const char digits[] = "0123456789abcdef";
    for (const unsigned char *p = (const unsigned char *)text; *p != '\0'; ++p) {
        char pair[2] = {digits[*p >> 4], digits[*p & 15U]};
        if (buffer_append(buffer, pair, sizeof(pair)) != 0) return -1;
    }
    return 0;
}

static int hex_value(char digit)
{
    if (digit >= '0' && digit <= '9') return digit - '0';
    if (digit >= 'a' && digit <= 'f') return digit - 'a' + 10;
    if (digit >= 'A' && digit <= 'F') return digit - 'A' + 10;
    return -1;
}

static int valid_hash(const char *hash)
{
    if (strlen(hash) != 64) return 0;
    for (size_t i = 0; i < 64; ++i)
        if (hex_value(hash[i]) < 0) return 0;
    return 1;
}

static int from_hex(const char *hex, char **text)
{
    size_t length = strlen(hex);
    if ((length & 1U) != 0 || length > META_LIMIT) return -1;
    char *result = malloc(length / 2 + 1);
    if (result == NULL) return -1;
    for (size_t i = 0; i < length; i += 2) {
        int high = hex_value(hex[i]);
        int low = hex_value(hex[i + 1]);
        if (high < 0 || low < 0) {
            free(result);
            return -1;
        }
        result[i / 2] = (char)((high << 4) | low);
    }
    result[length / 2] = '\0';
    *text = result;
    return 0;
}

static int write_all(int fd, const char *data, size_t length)
{
    size_t offset = 0;
    while (offset < length) {
        ssize_t written = write(fd, data + offset, length - offset);
        if (written < 0 && errno == EINTR) continue;
        if (written <= 0) return -1;
        offset += (size_t)written;
    }
    return 0;
}

static int atomic_write(const char *path, const char *data, size_t length)
{
    char temporary[PATH_MAX];
    int count = snprintf(temporary, sizeof(temporary), "%s.tmp.XXXXXX", path);
    if (count < 0 || (size_t)count >= sizeof(temporary)) return -1;
    int fd = mkstemp(temporary);
    if (fd < 0) return -1;
    int result = write_all(fd, data, length);
    if (result == 0 && fsync(fd) != 0) result = -1;
    if (close(fd) != 0) result = -1;
    if (result == 0 && rename(temporary, path) != 0) result = -1;
    if (result != 0) (void)unlink(temporary);
    return result;
}

static int read_file(const char *path, char **data, size_t *length)
{
    int fd = open(path, O_RDONLY);
    if (fd < 0) return -1;
    struct stat status;
    if (fstat(fd, &status) != 0 || status.st_size < 0 ||
        (unsigned long long)status.st_size > META_LIMIT) {
        (void)close(fd);
        return -1;
    }
    size_t size = (size_t)status.st_size;
    char *contents = malloc(size + 1);
    if (contents == NULL) {
        (void)close(fd);
        return -1;
    }
    size_t offset = 0;
    while (offset < size) {
        ssize_t got = read(fd, contents + offset, size - offset);
        if (got < 0 && errno == EINTR) continue;
        if (got <= 0) {
            free(contents);
            (void)close(fd);
            return -1;
        }
        offset += (size_t)got;
    }
    if (close(fd) != 0) {
        free(contents);
        return -1;
    }
    contents[size] = '\0';
    *data = contents;
    *length = size;
    return 0;
}

static int make_directory(const char *path)
{
    if (mkdir(path, 0700) == 0 || errno == EEXIST) {
        struct stat status;
        return stat(path, &status) == 0 && S_ISDIR(status.st_mode) ? 0 : -1;
    }
    return -1;
}

static int join_path(char *result, size_t capacity, const char *left, const char *right)
{
    int count = snprintf(result, capacity, "%s/%s", left, right);
    return count >= 0 && (size_t)count < capacity ? 0 : -1;
}

int roseta_find_root(char *root, size_t capacity)
{
    char current[PATH_MAX];
    if (getcwd(current, sizeof(current)) == NULL) return -1;
    for (;;) {
        char metadata[PATH_MAX];
        struct stat status;
        if (join_path(metadata, sizeof(metadata), current, ".roseta") == 0 &&
            stat(metadata, &status) == 0 && S_ISDIR(status.st_mode)) {
            size_t length = strlen(current);
            if (length + 1 > capacity) return -1;
            memcpy(root, current, length + 1);
            return 0;
        }
        char *slash = strrchr(current, '/');
        if (slash == NULL || slash == current) break;
        *slash = '\0';
    }
    if (strcmp(current, "/") == 0) {
        char metadata[PATH_MAX];
        struct stat status;
        if (join_path(metadata, sizeof(metadata), current, ".roseta") == 0 &&
            stat(metadata, &status) == 0 && S_ISDIR(status.st_mode)) {
            if (capacity < 2) return -1;
            strcpy(root, "/");
            return 0;
        }
    }
    return -1;
}

int roseta_init(const char *path)
{
    char absolute[PATH_MAX];
    if (path == NULL || path[0] == '\0') return -1;
    if (realpath(path, absolute) == NULL) {
        if (errno != ENOENT || mkdir(path, 0700) != 0 || realpath(path, absolute) == NULL) return -1;
    }
    struct stat status;
    if (stat(absolute, &status) != 0 || !S_ISDIR(status.st_mode)) return -1;
    char metadata[PATH_MAX], objects[PATH_MAX], commits[PATH_MAX], refs[PATH_MAX], head[PATH_MAX], index[PATH_MAX];
    if (join_path(metadata, sizeof(metadata), absolute, ".roseta") != 0 || make_directory(metadata) != 0 ||
        join_path(objects, sizeof(objects), metadata, "objects") != 0 || make_directory(objects) != 0 ||
        join_path(commits, sizeof(commits), metadata, "commits") != 0 || make_directory(commits) != 0 ||
        join_path(refs, sizeof(refs), metadata, "refs") != 0 || make_directory(refs) != 0 ||
        join_path(head, sizeof(head), refs, "HEAD") != 0 || join_path(index, sizeof(index), metadata, "index") != 0) return -1;
    if (access(head, F_OK) != 0 && atomic_write(head, "\n", 1) != 0) return -1;
    if (access(index, F_OK) != 0 && atomic_write(index, "", 0) != 0) return -1;
    printf("Initialized Roseta repository in %s\n", metadata);
    return 0;
}

static int safe_relative_path(const char *path)
{
    if (path == NULL || path[0] == '\0' || path[0] == '/' || strlen(path) >= PATH_LIMIT) return 0;
    const char *segment = path;
    for (const char *p = path;; ++p) {
        if (*p == '/' || *p == '\0') {
            size_t length = (size_t)(p - segment);
            if (length == 0 || (length == 1 && segment[0] == '.') ||
                (length == 2 && segment[0] == '.' && segment[1] == '.')) return 0;
            if (segment == path && length == 7 && strncmp(segment, ".roseta", 7) == 0) return 0;
            if (*p == '\0') break;
            segment = p + 1;
        }
    }
    return 1;
}

static int hash_file(const char *path, char hash[65])
{
    FILE *file = fopen(path, "rb");
    if (file == NULL) return -1;
    RosetaSha256 context;
    roseta_sha256_init(&context);
    unsigned char buffer[8192];
    size_t count;
    while ((count = fread(buffer, 1, sizeof(buffer), file)) > 0) roseta_sha256_update(&context, buffer, count);
    int failed = ferror(file);
    if (fclose(file) != 0) failed = 1;
    if (failed) return -1;
    unsigned char digest[32];
    roseta_sha256_final(&context, digest);
    roseta_sha256_hex(digest, hash);
    return 0;
}

static int object_path(const char *root, const char *hash, char *path, size_t capacity)
{
    char relative[96];
    int count = snprintf(relative, sizeof(relative), ".roseta/objects/%s", hash);
    return count >= 0 && (size_t)count < sizeof(relative) ? join_path(path, capacity, root, relative) : -1;
}

int roseta_read_object(const char *root, const char *hash, unsigned char **data, size_t *length)
{
    if (root == NULL || !valid_hash(hash) || data == NULL || length == NULL) return -1;
    char path[PATH_MAX];
    struct stat status;
    if (object_path(root, hash, path, sizeof(path)) != 0 || lstat(path, &status) != 0 ||
        !S_ISREG(status.st_mode) || status.st_size < 0 || (uintmax_t)status.st_size > SIZE_MAX) return -1;
    int fd = open(path, O_RDONLY);
    if (fd < 0) return -1;
    size_t size = (size_t)status.st_size;
    unsigned char *contents = malloc(size == 0 ? 1 : size);
    if (contents == NULL) { (void)close(fd); return -1; }
    RosetaSha256 context;
    roseta_sha256_init(&context);
    size_t offset = 0;
    while (offset < size) {
        ssize_t got = read(fd, contents + offset, size - offset);
        if (got < 0 && errno == EINTR) continue;
        if (got <= 0) { free(contents); (void)close(fd); return -1; }
        roseta_sha256_update(&context, contents + offset, (size_t)got);
        offset += (size_t)got;
    }
    int failed = close(fd) != 0;
    unsigned char digest[32];
    char actual_hash[65];
    roseta_sha256_final(&context, digest);
    roseta_sha256_hex(digest, actual_hash);
    if (failed || strcmp(actual_hash, hash) != 0) { free(contents); return -1; }
    *data = contents;
    *length = size;
    return 0;
}

static int store_object(const char *root, const char *source, char hash[65], const RosetaHashTable *batch_objects)
{
    FILE *input = fopen(source, "rb");
    if (input == NULL) return -1;
    char temporary[PATH_MAX];
    int count = snprintf(temporary, sizeof(temporary), "%s/.roseta/objects/.tmp.XXXXXX", root);
    if (count < 0 || (size_t)count >= sizeof(temporary)) {
        (void)fclose(input);
        return -1;
    }
    int output = mkstemp(temporary);
    if (output < 0) {
        (void)fclose(input);
        return -1;
    }
    RosetaSha256 context;
    roseta_sha256_init(&context);
    unsigned char buffer[8192];
    int result = 0;
    size_t bytes;
    while ((bytes = fread(buffer, 1, sizeof(buffer), input)) > 0) {
        roseta_sha256_update(&context, buffer, bytes);
        if (write_all(output, (const char *)buffer, bytes) != 0) { result = -1; break; }
    }
    if (ferror(input)) result = -1;
    if (fclose(input) != 0) result = -1;
    if (result == 0 && fchmod(output, 0400) != 0) result = -1;
    if (result == 0 && fsync(output) != 0) result = -1;
    if (close(output) != 0) result = -1;
    if (result != 0) { (void)unlink(temporary); return -1; }

    unsigned char digest[32];
    roseta_sha256_final(&context, digest);
    roseta_sha256_hex(digest, hash);
    if (roseta_hash_table_contains(batch_objects, hash)) {
        return unlink(temporary) == 0 ? 0 : -1;
    }
    char destination[PATH_MAX];
    if (object_path(root, hash, destination, sizeof(destination)) != 0) { (void)unlink(temporary); return -1; }
    if (link(temporary, destination) != 0) {
        int saved_errno = errno;
        (void)unlink(temporary);
        if (saved_errno != EEXIST) return -1;
        unsigned char *existing;
        size_t existing_length;
        if (roseta_read_object(root, hash, &existing, &existing_length) != 0) return -1;
        free(existing);
        return 0;
    }
    if (unlink(temporary) != 0) return -1;
    unsigned char *stored;
    size_t stored_length;
    if (roseta_read_object(root, hash, &stored, &stored_length) != 0) return -1;
    free(stored);
    return 0;
}

static size_t entry_index(const RosetaEntries *entries, const char *path)
{
    for (size_t i = 0; i < entries->count; ++i)
        if (strcmp(entries->items[i].path, path) == 0) return i;
    return entries->count;
}

static int entries_set(RosetaEntries *entries, const char *path, const char *hash)
{
    size_t index = entry_index(entries, path);
    if (index < entries->count) {
        memcpy(entries->items[index].hash, hash, 65);
        entries->items[index].deleted = 0;
        return 0;
    }
    if (entries->count >= 100000) return -1;
    RosetaEntry *items = realloc(entries->items, (entries->count + 1) * sizeof(*items));
    if (items == NULL) return -1;
    entries->items = items;
    items[entries->count].path = strdup(path);
    if (items[entries->count].path == NULL) return -1;
    memcpy(items[entries->count].hash, hash, 65);
    items[entries->count].deleted = 0;
    entries->count++;
    return 0;
}

static int entries_mark_deleted(RosetaEntries *entries, const char *path)
{
    size_t index = entry_index(entries, path);
    if (index == entries->count) {
        if (entries->count >= 100000) return -1;
        RosetaEntry *items = realloc(entries->items, (entries->count + 1) * sizeof(*items));
        if (items == NULL) return -1;
        entries->items = items;
        index = entries->count++;
        items[index].path = strdup(path);
        if (items[index].path == NULL) { entries->count--; return -1; }
    }
    entries->items[index].hash[0] = '\0';
    entries->items[index].deleted = 1;
    return 0;
}

static void entries_remove_at(RosetaEntries *entries, size_t index)
{
    free(entries->items[index].path);
    if (index + 1 < entries->count)
        memmove(&entries->items[index], &entries->items[index + 1], (entries->count - index - 1) * sizeof(*entries->items));
    entries->count--;
}

static void entries_remove_path(RosetaEntries *entries, const char *path)
{
    size_t index = entry_index(entries, path);
    if (index < entries->count) entries_remove_at(entries, index);
}

static int entries_apply_queue(RosetaEntries *destination, const RosetaStageQueue *queue)
{
    for (size_t i = 0; i < queue->count; ++i) {
        const RosetaEntry *entry = roseta_stage_queue_at_const(queue, i);
        if (entry->deleted) entries_remove_path(destination, entry->path);
        else if (entries_set(destination, entry->path, entry->hash) != 0) return -1;
    }
    return 0;
}

void roseta_entries_free(RosetaEntries *entries)
{
    for (size_t i = 0; i < entries->count; ++i) free(entries->items[i].path);
    free(entries->items);
    entries->items = NULL;
    entries->count = 0;
}

static int serialize_entries(const RosetaEntries *entries, Buffer *buffer)
{
    for (size_t i = 0; i < entries->count; ++i) {
        if (entries->items[i].deleted) {
            if (append_text(buffer, "delete ") != 0 || append_hex(buffer, entries->items[i].path) != 0 || append_text(buffer, "\n") != 0) return -1;
        } else if (append_text(buffer, "entry ") != 0 || append_hex(buffer, entries->items[i].path) != 0 ||
                   append_text(buffer, " ") != 0 || append_text(buffer, entries->items[i].hash) != 0 ||
                   append_text(buffer, "\n") != 0) return -1;
    }
    return 0;
}

int roseta_load_entries(const char *path, RosetaEntries *entries)
{
    memset(entries, 0, sizeof(*entries));
    char *data;
    size_t length;
    if (read_file(path, &data, &length) != 0) {
        if (errno == ENOENT) return 0;
        return -1;
    }
    char *line = data;
    char *end = data + length;
    while (line < end) {
        char *newline = memchr(line, '\n', (size_t)(end - line));
        if (newline == NULL) { free(data); roseta_entries_free(entries); return -1; }
        *newline = '\0';
        if (*line != '\0') {
            if (strncmp(line, "delete ", 7) == 0) {
                char *decoded = NULL;
                if (from_hex(line + 7, &decoded) != 0 || !safe_relative_path(decoded) || entries_mark_deleted(entries, decoded) != 0) {
                    free(decoded); free(data); roseta_entries_free(entries); return -1;
                }
                free(decoded);
            } else if (strncmp(line, "entry ", 6) == 0) {
                char *separator = strrchr(line + 6, ' ');
                if (separator == NULL || !valid_hash(separator + 1)) { free(data); roseta_entries_free(entries); return -1; }
                *separator = '\0';
                char *decoded = NULL;
                if (from_hex(line + 6, &decoded) != 0 || !safe_relative_path(decoded) ||
                    entries_set(entries, decoded, separator + 1) != 0) {
                    free(decoded); free(data); roseta_entries_free(entries); return -1;
                }
                free(decoded);
            } else { free(data); roseta_entries_free(entries); return -1; }
        }
        line = newline + 1;
    }
    free(data);
    return 0;
}

static int metadata_path(const char *root, const char *relative, char *path, size_t capacity)
{
    return join_path(path, capacity, root, relative);
}

static int write_index(const char *root, const RosetaEntries *entries);

static int load_stage_queue(const char *path, RosetaStageQueue *queue)
{
    roseta_stage_queue_init(queue);
    RosetaEntries entries;
    if (roseta_load_entries(path, &entries) != 0) return -1;
    for (size_t i = 0; i < entries.count; ++i) {
        int result = entries.items[i].deleted
                         ? roseta_stage_queue_delete(queue, entries.items[i].path)
                         : roseta_stage_queue_set(queue, entries.items[i].path, entries.items[i].hash);
        if (result != 0) {
            roseta_entries_free(&entries);
            roseta_stage_queue_free(queue);
            return -1;
        }
    }
    roseta_entries_free(&entries);
    return 0;
}

static int write_stage_queue(const char *root, const RosetaStageQueue *queue)
{
    RosetaEntries entries = {0};
    for (size_t i = 0; i < queue->count; ++i) {
        const RosetaEntry *entry = roseta_stage_queue_at_const(queue, i);
        if (entry->deleted) {
            if (entries_mark_deleted(&entries, entry->path) != 0) { roseta_entries_free(&entries); return -1; }
        } else if (entries_set(&entries, entry->path, entry->hash) != 0) {
            roseta_entries_free(&entries);
            return -1;
        }
    }
    int result = write_index(root, &entries);
    roseta_entries_free(&entries);
    return result;
}

static int write_index(const char *root, const RosetaEntries *entries)
{
    char index_path[PATH_MAX];
    if (metadata_path(root, ".roseta/index", index_path, sizeof(index_path)) != 0) return -1;
    Buffer serialized = {0};
    int result = serialize_entries(entries, &serialized);
    if (result == 0) result = atomic_write(index_path, serialized.data == NULL ? "" : serialized.data, serialized.length);
    free(serialized.data);
    return result;
}

int roseta_has_staged(const char *root)
{
    char index_path[PATH_MAX];
    RosetaStageQueue staged;
    roseta_stage_queue_init(&staged);
    if (metadata_path(root, ".roseta/index", index_path, sizeof(index_path)) != 0 ||
        load_stage_queue(index_path, &staged) != 0) {
        roseta_stage_queue_free(&staged);
        return -1;
    }
    int result = staged.count > 0;
    roseta_stage_queue_free(&staged);
    return result;
}

int roseta_add(const char *root, const char *path)
{
    const char *paths[] = {path};
    return roseta_add_many(root, paths, 1);
}

int roseta_add_many(const char *root, const char *const paths[], size_t count)
{
    RosetaHashTable objects;
    roseta_hash_table_init(&objects);
    char index_path[PATH_MAX];
    if (metadata_path(root, ".roseta/index", index_path, sizeof(index_path)) != 0) return -1;
    RosetaStageQueue queue;
    if (load_stage_queue(index_path, &queue) != 0) return -1;
    for (size_t i = 0; i < count; ++i) {
        const char *path = paths[i];
        if (!safe_relative_path(path)) goto add_error;
        char source[PATH_MAX];
        if (join_path(source, sizeof(source), root, path) != 0) goto add_error;
        struct stat status;
        if (lstat(source, &status) != 0 || !S_ISREG(status.st_mode)) goto add_error;
        char real_root[PATH_MAX], real_source[PATH_MAX];
        if (realpath(root, real_root) == NULL || realpath(source, real_source) == NULL ||
            strncmp(real_source, real_root, strlen(real_root)) != 0 ||
            (real_source[strlen(real_root)] != '/' && real_source[strlen(real_root)] != '\0')) goto add_error;
        char hash[65];
        if (store_object(root, source, hash, &objects) != 0 || roseta_hash_table_insert(&objects, hash) != 0) goto add_error;
        if (roseta_stage_queue_set(&queue, path, hash) != 0) goto add_error;
    }
    if (write_stage_queue(root, &queue) != 0) goto add_error;
    for (size_t i = 0; i < count; ++i) printf("Staged %s\n", paths[i]);
    roseta_stage_queue_free(&queue);
    roseta_hash_table_free(&objects);
    return 0;
add_error:
    roseta_stage_queue_free(&queue);
    roseta_hash_table_free(&objects);
    return -1;
}

static int load_current_commit(const char *root, RosetaCommit *commit)
{
    char head[65];
    if (read_head(root, head) != 0) return -1;
    if (head[0] == '\0') {
        memset(commit, 0, sizeof(*commit));
        return 0;
    }
    return roseta_load_commit(root, head, commit);
}

int roseta_remove(const char *root, const char *path)
{
    if (!safe_relative_path(path)) return -1;
    char index_path[PATH_MAX];
    if (metadata_path(root, ".roseta/index", index_path, sizeof(index_path)) != 0) return -1;
    RosetaStageQueue staged;
    if (load_stage_queue(index_path, &staged) != 0) return -1;
    size_t staged_index = roseta_stage_queue_find(&staged, path);
    RosetaCommit current;
    if (load_current_commit(root, &current) != 0) { roseta_stage_queue_free(&staged); return -1; }
    size_t committed_index = entry_index(&current.entries, path);
    if (staged_index == staged.count && committed_index == current.entries.count) {
        roseta_stage_queue_free(&staged);
        roseta_commit_free(&current);
        return -1;
    }
    if (committed_index < current.entries.count) {
        if (staged_index == staged.count || !roseta_stage_queue_at(&staged, staged_index)->deleted) {
            if (roseta_stage_queue_delete(&staged, path) != 0) {
                roseta_stage_queue_free(&staged);
                roseta_commit_free(&current);
                return -1;
            }
        }
    } else if (staged_index < staged.count) {
        roseta_stage_queue_remove(&staged, staged_index);
    }
    int result = write_stage_queue(root, &staged);
    roseta_stage_queue_free(&staged);
    roseta_commit_free(&current);
    if (result != 0) return -1;
    printf("Staged removal of %s\n", path);
    return 0;
}

int roseta_recover(const char *root)
{
    char marker_path[PATH_MAX], head_path[PATH_MAX], index_path[PATH_MAX];
    if (metadata_path(root, ".roseta/commit.txn", marker_path, sizeof(marker_path)) != 0 ||
        metadata_path(root, ".roseta/refs/HEAD", head_path, sizeof(head_path)) != 0 ||
        metadata_path(root, ".roseta/index", index_path, sizeof(index_path)) != 0) return -1;
    char *marker;
    size_t marker_length;
    if (read_file(marker_path, &marker, &marker_length) != 0) return errno == ENOENT ? 0 : -1;
    char *line_end = memchr(marker, '\n', marker_length);
    if (line_end == NULL) { free(marker); return -1; }
    *line_end = '\0';
    char old_head[65];
    if (strcmp(marker, "-") == 0) old_head[0] = '\0';
    else if (valid_hash(marker)) memcpy(old_head, marker, 65);
    else { free(marker); return -1; }
    char *new_head = line_end + 1;
    line_end = memchr(new_head, '\n', (size_t)(marker + marker_length - new_head));
    if (line_end == NULL) { free(marker); return -1; }
    *line_end = '\0';
    if (!valid_hash(new_head)) { free(marker); return -1; }
    char current_head[65];
    if (read_head(root, current_head) != 0) { free(marker); return -1; }
    char *saved_index = line_end + 1;
    size_t saved_index_length = (size_t)(marker + marker_length - saved_index);
    int result;
    if (strcmp(current_head, new_head) == 0) {
        result = atomic_write(index_path, "", 0);
    } else if (strcmp(current_head, old_head) == 0) {
        result = atomic_write(index_path, saved_index, saved_index_length);
    } else {
        free(marker);
        return -1;
    }
    free(marker);
    if (result != 0 || unlink(marker_path) != 0) return -1;
    return 0;
}

static int read_head(const char *root, char head[65])
{
    char path[PATH_MAX];
    char *data;
    size_t length;
    if (metadata_path(root, ".roseta/refs/HEAD", path, sizeof(path)) != 0) return -1;
    if (read_file(path, &data, &length) != 0) {
        if (errno == ENOENT) { head[0] = '\0'; return 0; }
        return -1;
    }
    while (length > 0 && (data[length - 1] == '\n' || data[length - 1] == '\r')) data[--length] = '\0';
    if (length == 0) head[0] = '\0';
    else if (length != 64) { free(data); return -1; }
    else memcpy(head, data, 65);
    free(data);
    return 0;
}

static int load_commit_file(const char *path, RosetaCommit *commit, char **raw, size_t *raw_length)
{
    char *data;
    size_t length;
    if (read_file(path, &data, &length) != 0) return -1;
    memset(commit, 0, sizeof(*commit));
    unsigned char digest[32];
    char id[65];
    RosetaSha256 hash_context;
    roseta_sha256_init(&hash_context);
    roseta_sha256_update(&hash_context, data, length);
    roseta_sha256_final(&hash_context, digest);
    roseta_sha256_hex(digest, id);
    char *line = data;
    char *end = data + length;
    if (end - line < 8 || strncmp(line, "ROSETA1\n", 8) != 0) { free(data); return -1; }
    line += 8;
    int have_parent = 0, have_time = 0, have_author = 0, have_message = 0;
    while (line < end) {
        char *newline = memchr(line, '\n', (size_t)(end - line));
        if (newline == NULL) { free(data); roseta_commit_free(commit); return -1; }
        *newline = '\0';
        if (strncmp(line, "parent ", 7) == 0 && !have_parent) {
            if (strcmp(line + 7, "-") != 0) {
                if (strlen(line + 7) != 64) { free(data); roseta_commit_free(commit); return -1; }
                memcpy(commit->parent, line + 7, 65);
            }
            have_parent = 1;
        } else if (strncmp(line, "time ", 5) == 0 && !have_time) {
            char *tail;
            errno = 0;
            commit->timestamp = strtoll(line + 5, &tail, 10);
            if (errno != 0 || tail == line + 5 || *tail != '\0') { free(data); roseta_commit_free(commit); return -1; }
            have_time = 1;
        } else if (strncmp(line, "author ", 7) == 0 && !have_author) {
            if (from_hex(line + 7, &commit->author) != 0) { free(data); roseta_commit_free(commit); return -1; }
            have_author = 1;
        } else if (strncmp(line, "message ", 8) == 0 && !have_message) {
            if (from_hex(line + 8, &commit->message) != 0) { free(data); roseta_commit_free(commit); return -1; }
            have_message = 1;
        } else if (strncmp(line, "entry ", 6) == 0) {
            char *separator = strrchr(line + 6, ' ');
            char *decoded = NULL;
            if (separator == NULL || !valid_hash(separator + 1)) { free(data); roseta_commit_free(commit); return -1; }
            *separator = '\0';
            if (from_hex(line + 6, &decoded) != 0 || !safe_relative_path(decoded) ||
                entries_set(&commit->entries, decoded, separator + 1) != 0) {
                free(decoded); free(data); roseta_commit_free(commit); return -1;
            }
            free(decoded);
        } else { free(data); roseta_commit_free(commit); return -1; }
        line = newline + 1;
    }
    if (!have_parent || !have_time || !have_author || !have_message) { free(data); roseta_commit_free(commit); return -1; }
    memcpy(commit->id, id, 65);
    if (raw != NULL) *raw = data; else free(data);
    if (raw_length != NULL) *raw_length = length;
    return 0;
}

int roseta_load_commit(const char *root, const char *id, RosetaCommit *commit)
{
    if (id == NULL || !valid_hash(id)) return -1;
    char relative[96], path[PATH_MAX];
    int count = snprintf(relative, sizeof(relative), ".roseta/commits/%s", id);
    if (count < 0 || (size_t)count >= sizeof(relative) || metadata_path(root, relative, path, sizeof(path)) != 0) return -1;
    if (load_commit_file(path, commit, NULL, NULL) != 0 || strcmp(commit->id, id) != 0) {
        roseta_commit_free(commit);
        return -1;
    }
    return 0;
}

void roseta_commit_free(RosetaCommit *commit)
{
    free(commit->author);
    free(commit->message);
    roseta_entries_free(&commit->entries);
    memset(commit, 0, sizeof(*commit));
}

static const char *current_author(void)
{
    const char *user = getenv("USER");
    if (user != NULL && user[0] != '\0') return user;
    struct passwd *entry = getpwuid(getuid());
    return entry != NULL && entry->pw_name != NULL ? entry->pw_name : "unknown";
}

int roseta_commit(const char *root, const char *message, char id[65])
{
    if (message == NULL || message[0] == '\0') return -1;
    if (roseta_recover(root) != 0) return -1;
    char index_path[PATH_MAX], head_path[PATH_MAX], marker_path[PATH_MAX], parent[65];
    if (metadata_path(root, ".roseta/index", index_path, sizeof(index_path)) != 0 ||
        metadata_path(root, ".roseta/refs/HEAD", head_path, sizeof(head_path)) != 0 ||
        metadata_path(root, ".roseta/commit.txn", marker_path, sizeof(marker_path)) != 0 ||
        read_head(root, parent) != 0) return -1;
    RosetaStageQueue staged;
    if (load_stage_queue(index_path, &staged) != 0) return -1;
    if (staged.count == 0) { roseta_stage_queue_free(&staged); return -1; }
    RosetaEntries combined = {0};
    if (parent[0] != '\0') {
        RosetaCommit previous;
        if (roseta_load_commit(root, parent, &previous) != 0) { roseta_stage_queue_free(&staged); return -1; }
        for (size_t i = 0; i < previous.entries.count; ++i)
            if (entries_set(&combined, previous.entries.items[i].path, previous.entries.items[i].hash) != 0) {
                roseta_commit_free(&previous); roseta_stage_queue_free(&staged); roseta_entries_free(&combined); return -1;
            }
        roseta_commit_free(&previous);
    }
    if (entries_apply_queue(&combined, &staged) != 0) {
        roseta_stage_queue_free(&staged);
        roseta_entries_free(&combined);
        return -1;
    }
    roseta_stage_queue_free(&staged);
    Buffer record = {0};
    char number[64];
    if (append_text(&record, "ROSETA1\nparent ") != 0 ||
        append_text(&record, parent[0] == '\0' ? "-\n" : parent) != 0 ||
        (parent[0] != '\0' && append_text(&record, "\n") != 0)) goto commit_error;
    int written = snprintf(number, sizeof(number), "time %lld\n", (long long)time(NULL));
    if (written < 0 || (size_t)written >= sizeof(number) || append_text(&record, number) != 0 ||
        append_text(&record, "author ") != 0 || append_hex(&record, current_author()) != 0 ||
        append_text(&record, "\nmessage ") != 0 || append_hex(&record, message) != 0 ||
        append_text(&record, "\n") != 0 || serialize_entries(&combined, &record) != 0) goto commit_error;
    unsigned char digest[32];
    RosetaSha256 context;
    roseta_sha256_init(&context);
    roseta_sha256_update(&context, record.data, record.length);
    roseta_sha256_final(&context, digest);
    roseta_sha256_hex(digest, id);
    char commit_file[PATH_MAX];
    char relative[96];
    written = snprintf(relative, sizeof(relative), ".roseta/commits/%s", id);
    if (written < 0 || (size_t)written >= sizeof(relative) || metadata_path(root, relative, commit_file, sizeof(commit_file)) != 0 ||
        atomic_write(commit_file, record.data, record.length) != 0) goto commit_error;
    char *saved_index;
    size_t saved_index_length;
    if (read_file(index_path, &saved_index, &saved_index_length) != 0) goto commit_error;
    Buffer transaction = {0};
    if (append_text(&transaction, parent[0] == '\0' ? "-\n" : parent) != 0 ||
        (parent[0] != '\0' && append_text(&transaction, "\n") != 0) ||
        append_text(&transaction, id) != 0 || append_text(&transaction, "\n") != 0 ||
        buffer_append(&transaction, saved_index, saved_index_length) != 0) {
        free(saved_index);
        free(transaction.data);
        goto commit_error;
    }
    free(saved_index);
    int transaction_result = atomic_write(marker_path, transaction.data, transaction.length);
    free(transaction.data);
    if (transaction_result != 0) goto commit_error;
    char head_value[67];
    written = snprintf(head_value, sizeof(head_value), "%s\n", id);
    if (written < 0 || (size_t)written >= sizeof(head_value) || atomic_write(index_path, "", 0) != 0) {
        (void)roseta_recover(root);
        goto commit_error;
    }
    if (atomic_write(head_path, head_value, (size_t)written) != 0) {
        (void)roseta_recover(root);
        goto commit_error;
    }
    if (unlink(marker_path) != 0) {
        free(record.data);
        roseta_entries_free(&combined);
        printf("Committed as %.12s\n", id);
        return 0;
    }
    free(record.data);
    roseta_entries_free(&combined);
    printf("Committed as %.12s\n", id);
    return 0;
commit_error:
    free(record.data);
    roseta_entries_free(&combined);
    return -1;
}

int roseta_commit_preview(const char *root, const char *message)
{
    if (message == NULL || message[0] == '\0') return -1;
    char index_path[PATH_MAX], head[65];
    RosetaStageQueue staged;
    roseta_stage_queue_init(&staged);
    if (metadata_path(root, ".roseta/index", index_path, sizeof(index_path)) != 0 ||
        load_stage_queue(index_path, &staged) != 0 || read_head(root, head) != 0 || staged.count == 0) {
        roseta_stage_queue_free(&staged);
        return -1;
    }
    RosetaEntries before = {0}, after = {0};
    if (head[0] != '\0') {
        RosetaCommit current;
        if (roseta_load_commit(root, head, &current) != 0) { roseta_stage_queue_free(&staged); return -1; }
        for (size_t i = 0; i < current.entries.count; ++i) {
            if (entries_set(&before, current.entries.items[i].path, current.entries.items[i].hash) != 0) {
                roseta_commit_free(&current); roseta_stage_queue_free(&staged); roseta_entries_free(&before); return -1;
            }
        }
        roseta_commit_free(&current);
    }
    for (size_t i = 0; i < before.count; ++i)
        if (entries_set(&after, before.items[i].path, before.items[i].hash) != 0) {
            roseta_stage_queue_free(&staged); roseta_entries_free(&before); roseta_entries_free(&after); return -1;
        }
    if (entries_apply_queue(&after, &staged) != 0) {
        roseta_stage_queue_free(&staged); roseta_entries_free(&before); roseta_entries_free(&after); return -1;
    }
    size_t added = 0, changed = 0, removed = 0;
    for (size_t i = 0; i < after.count; ++i) {
        size_t old = entry_index(&before, after.items[i].path);
        if (old == before.count) added++;
        else if (strcmp(before.items[old].hash, after.items[i].hash) != 0) changed++;
    }
    for (size_t i = 0; i < before.count; ++i)
        if (entry_index(&after, before.items[i].path) == after.count) removed++;
    printf("Dry run: %zu file(s) added, %zu changed, %zu removed. No changes were saved.\n",
           added, changed, removed);
    roseta_stage_queue_free(&staged);
    roseta_entries_free(&before);
    roseta_entries_free(&after);
    return 0;
}

int roseta_log_limit(const char *root, size_t limit)
{
    char id[65];
    if (read_head(root, id) != 0) return -1;
    if (id[0] == '\0') { puts("No commits yet."); return 0; }
    size_t count = 0;
    while (id[0] != '\0' && (limit == 0 || count < limit)) {
        if (++count > 100000) return -1;
        RosetaCommit commit;
        if (roseta_load_commit(root, id, &commit) != 0) return -1;
        time_t value = (time_t)commit.timestamp;
        struct tm *tm_value = localtime(&value);
        char date[64] = "unknown date";
        if (tm_value != NULL && strftime(date, sizeof(date), "%Y-%m-%d %H:%M:%S", tm_value) == 0) strcpy(date, "unknown date");
        printf("commit %.12s\nDate: %s\nAuthor: %s\n\n    %s\n\n", commit.id, date, commit.author, commit.message);
        memcpy(id, commit.parent, sizeof(id));
        roseta_commit_free(&commit);
    }
    return 0;
}

int roseta_log(const char *root)
{
    return roseta_log_limit(root, 0);
}

static const char *entry_status(const RosetaStageQueue *staged, const RosetaEntries *committed, const char *path, const char *hash)
{
    size_t staged_index = roseta_stage_queue_find(staged, path);
    if (staged_index < staged->count) {
        const RosetaEntry *entry = roseta_stage_queue_at_const(staged, staged_index);
        return !entry->deleted && strcmp(entry->hash, hash) != 0
                   ? "staged (working copy modified)" : "staged";
    }
    size_t committed_index = entry_index(committed, path);
    if (committed_index < committed->count)
        return strcmp(committed->items[committed_index].hash, hash) == 0 ? "committed" : "modified";
    return "untracked";
}

static int compare_names(const void *left, const void *right)
{
    const char *const *a = left;
    const char *const *b = right;
    return strcmp(*a, *b);
}

static int list_names(const char *directory, char ***names, size_t *count)
{
    DIR *stream = opendir(directory);
    if (stream == NULL) return -1;
    struct dirent *entry;
    char **items = NULL;
    size_t used = 0;
    errno = 0;
    while ((entry = readdir(stream)) != NULL) {
        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0 || strcmp(entry->d_name, ".roseta") == 0) continue;
        char **next = realloc(items, (used + 1) * sizeof(*items));
        if (next == NULL) { closedir(stream); for (size_t i=0;i<used;i++) free(items[i]); free(items); return -1; }
        items = next;
        items[used] = strdup(entry->d_name);
        if (items[used] == NULL) { closedir(stream); for (size_t i=0;i<used;i++) free(items[i]); free(items); return -1; }
        used++;
        errno = 0;
    }
    int failed = errno != 0;
    if (closedir(stream) != 0) failed = 1;
    if (failed) { for (size_t i=0;i<used;i++) free(items[i]); free(items); return -1; }
    qsort(items, used, sizeof(*items), compare_names);
    *names = items;
    *count = used;
    return 0;
}

static int path_missing(const char *root, const char *relative_path)
{
    char current[PATH_MAX];
    if (strlen(root) >= sizeof(current)) return -1;
    strcpy(current, root);
    const char *segment = relative_path;
    for (const char *cursor = relative_path;; ++cursor) {
        if (*cursor == '/' || *cursor == '\0') {
            size_t prefix_length = strlen(current);
            size_t segment_length = (size_t)(cursor - segment);
            if (prefix_length + segment_length + 2 > sizeof(current)) return -1;
            current[prefix_length] = '/';
            memcpy(current + prefix_length + 1, segment, segment_length);
            current[prefix_length + segment_length + 1] = '\0';
            struct stat status;
            if (lstat(current, &status) != 0) return errno == ENOENT || errno == ENOTDIR ? 1 : -1;
            if (*cursor == '\0') return S_ISREG(status.st_mode) ? 0 : 2;
            if (!S_ISDIR(status.st_mode)) return 1;
            segment = cursor + 1;
        }
    }
}

typedef struct {
    const RosetaTreeOptions *options;
    int first_json_item;
    size_t items;
} TreeOutput;

static void print_json_string(const char *text)
{
    putchar('"');
    for (const unsigned char *p = (const unsigned char *)text; *p != '\0'; ++p) {
        if (*p == '"' || *p == '\\') { putchar('\\'); putchar(*p); }
        else if (*p < 0x20) printf("\\u%04x", (unsigned int)*p);
        else putchar(*p);
    }
    putchar('"');
}

static void tree_item(TreeOutput *output, const char *path, const char *status, unsigned long long size, unsigned int depth, int directory)
{
    const RosetaTreeOptions *options = output->options;
    if (options->status_only && (strcmp(status, "committed") == 0 || strcmp(status, "directory") == 0)) return;

    /*
     * JSON and the flat status view need the whole path: they print no parent
     * directory, so a bare name would be ambiguous. The indented tree prints
     * the parent above, so it can use the short name at depth > 0.
     */
    const char *slash = strrchr(path, '/');
    const char *label = (options->json || options->status_only || depth == 0)
                            ? path
                            : (slash != NULL ? slash + 1 : path);

    if (options->json) {
        if (!output->first_json_item) putchar(',');
        output->first_json_item = 0;
        printf("{\"path\":");
        print_json_string(path);
        printf(",\"status\":");
        print_json_string(status);
        if (directory) printf(",\"size\":null,\"directory\":true}");
        else printf(",\"size\":%llu,\"directory\":false}", size);
        output->items++;
        return;
    }
    for (unsigned int level = 0; level < depth; ++level) printf("  ");
    if (directory) printf("%s/", label);
    else if (strcmp(status, "staged deletion") == 0) printf("[staged] %s (deleted)", label);
    else if (strcmp(status, "modified deletion") == 0) printf("[modified] %s (deleted)", label);
    else printf("[%s] %s", status, label);
    if (options->show_size && !directory) printf(" (%llu bytes)", size);
    putchar('\n');
    output->items++;
}

static int print_tree(const char *root, const char *relative_dir, const RosetaStageQueue *staged, const RosetaEntries *committed, unsigned int depth, TreeOutput *output)
{
    if (depth > 128) return -1;
    char directory[PATH_MAX];
    if (relative_dir[0] == '\0') memcpy(directory, root, strlen(root) + 1);
    else if (join_path(directory, sizeof(directory), root, relative_dir) != 0) return -1;
    char **names;
    size_t count;
    if (list_names(directory, &names, &count) != 0) return -1;
    for (size_t i = 0; i < count; ++i) {
        char path[PATH_MAX];
        int written = relative_dir[0] == '\0' ? snprintf(path, sizeof(path), "%s", names[i]) : snprintf(path, sizeof(path), "%s/%s", relative_dir, names[i]);
        if (written < 0 || (size_t)written >= sizeof(path)) { for(size_t j=i;j<count;j++) free(names[j]); free(names); return -1; }
        char full[PATH_MAX];
        if (join_path(full, sizeof(full), root, path) != 0) { for(size_t j=i;j<count;j++) free(names[j]); free(names); return -1; }
        struct stat status;
        if (lstat(full, &status) != 0) { for(size_t j=i;j<count;j++) free(names[j]); free(names); return -1; }
        if (output->options->max_depth_set && depth > output->options->depth) { free(names[i]); continue; }
        if (S_ISDIR(status.st_mode)) {
            tree_item(output, path, "directory", 0, depth, 1);
            if ((!output->options->max_depth_set || depth < output->options->depth) &&
                print_tree(root, path, staged, committed, depth + 1, output) != 0) {
                for (size_t j = i + 1; j < count; ++j) free(names[j]);
                free(names);
                return -1;
            }
        } else if (S_ISREG(status.st_mode)) {
            size_t staged_index = roseta_stage_queue_find(staged, path);
            const char *status_label;
            char hash[65];
            if (staged_index < staged->count && roseta_stage_queue_at_const(staged, staged_index)->deleted) {
                status_label = "staged deletion";
            } else {
                if (hash_file(full, hash) != 0) { for(size_t j=i;j<count;j++) free(names[j]); free(names); return -1; }
                status_label = entry_status(staged, committed, path, hash);
            }
            tree_item(output, path, status_label, (unsigned long long)status.st_size, depth, 0);
        } else {
            tree_item(output, path, "untracked", (unsigned long long)status.st_size, depth, 0);
        }
        free(names[i]);
    }
    free(names);
    if (relative_dir[0] == '\0') {
        for (size_t i = 0; i < staged->count; ++i) {
            const RosetaEntry *entry = roseta_stage_queue_at_const(staged, i);
            if (entry->deleted) {
                int missing = path_missing(root, entry->path);
                if (missing < 0) return -1;
                if (missing > 0 && (!output->options->max_depth_set || depth <= output->options->depth))
                    tree_item(output, entry->path, "staged deletion", 0, depth, 0);
                continue;
            }
            int missing = path_missing(root, entry->path);
            if (missing < 0) return -1;
            if (missing > 0 && (!output->options->max_depth_set || depth <= output->options->depth))
                tree_item(output, entry->path, "modified deletion", 0, depth, 0);
        }
        for (size_t i = 0; i < committed->count; ++i) {
            if (roseta_stage_queue_find(staged, committed->items[i].path) < staged->count) continue;
            int missing = path_missing(root, committed->items[i].path);
            if (missing < 0) return -1;
            if (missing > 0 && (!output->options->max_depth_set || depth <= output->options->depth))
                tree_item(output, committed->items[i].path, "modified deletion", 0, depth, 0);
        }
    }
    return 0;
}

int roseta_tree_with_options(const char *root, const RosetaTreeOptions *options)
{
    char index_path[PATH_MAX], head[65];
    RosetaStageQueue staged;
    roseta_stage_queue_init(&staged);
    RosetaEntries committed = {0};
    if (metadata_path(root, ".roseta/index", index_path, sizeof(index_path)) != 0 ||
        load_stage_queue(index_path, &staged) != 0 || read_head(root, head) != 0) { roseta_stage_queue_free(&staged); return -1; }
    if (head[0] != '\0') {
        RosetaCommit last;
        if (roseta_load_commit(root, head, &last) != 0) { roseta_stage_queue_free(&staged); return -1; }
        committed = last.entries;
        last.entries.items = NULL;
        last.entries.count = 0;
        roseta_commit_free(&last);
    }
    TreeOutput output = {options, 1, 0};
    if (options->json) putchar('[');
    int result = print_tree(root, "", &staged, &committed, 0, &output);
    if (options->json) puts("]");
    if (result == 0 && options->status_only && !options->json && output.items == 0) {
        /* A depth limit can hide a real change, so never claim there is none. */
        if (options->max_depth_set) printf("No changes within depth %u.\n", options->depth);
        else puts("No changes since your last save.");
    }
    roseta_stage_queue_free(&staged);
    roseta_entries_free(&committed);
    return result;
}

int roseta_tree(const char *root)
{
    const RosetaTreeOptions options = {0};
    return roseta_tree_with_options(root, &options);
}

static int status_matches(const char *filter, const char *label)
{
    if (strcmp(filter, label) == 0) return 1;
    if (strcmp(filter, "staged") == 0 && strcmp(label, "staged (working copy modified)") == 0) return 1;
    if (strcmp(filter, "modified") == 0 && strcmp(label, "modified deletion") == 0) return 1;
    return 0;
}

static int find_files(const char *root, const char *relative_dir, const RosetaStageQueue *staged,
                      const RosetaEntries *committed, const RosetaFindOptions *options, size_t *matches)
{
    char directory[PATH_MAX];
    if (relative_dir[0] == '\0') memcpy(directory, root, strlen(root) + 1);
    else if (join_path(directory, sizeof(directory), root, relative_dir) != 0) return -1;
    char **names;
    size_t count;
    if (list_names(directory, &names, &count) != 0) return -1;
    for (size_t i = 0; i < count; ++i) {
        char path[PATH_MAX], full[PATH_MAX];
        int written = relative_dir[0] == '\0' ? snprintf(path, sizeof(path), "%s", names[i]) : snprintf(path, sizeof(path), "%s/%s", relative_dir, names[i]);
        free(names[i]);
        if (written < 0 || (size_t)written >= sizeof(path) || join_path(full, sizeof(full), root, path) != 0) {
            for (size_t j = i + 1; j < count; ++j) free(names[j]);
            free(names);
            return -1;
        }
        struct stat status;
        if (lstat(full, &status) != 0) { for (size_t j = i + 1; j < count; ++j) free(names[j]); free(names); return -1; }
        if (S_ISDIR(status.st_mode)) {
            if (find_files(root, path, staged, committed, options, matches) != 0) {
                for (size_t j = i + 1; j < count; ++j) free(names[j]);
                free(names);
                return -1;
            }
            continue;
        }
        if (!S_ISREG(status.st_mode)) continue;
        unsigned long long size = (unsigned long long)status.st_size;
        if (options->has_larger_than && size <= options->larger_than) continue;
        if (options->has_smaller_than && size >= options->smaller_than) continue;
        if (options->has_modified_after && status.st_mtime < options->modified_after) continue;
        char hash[65];
        if (hash_file(full, hash) != 0) { for (size_t j = i + 1; j < count; ++j) free(names[j]); free(names); return -1; }
        const char *status_label = entry_status(staged, committed, path, hash);
        if (options->status != NULL && !status_matches(options->status, status_label)) continue;
        printf("[%s] %s (%llu bytes)\n", status_label, path, size);
        (*matches)++;
    }
    free(names);
    return 0;
}

int roseta_find(const char *root, const RosetaFindOptions *options)
{
    if (root == NULL || options == NULL) return -1;
    if ((options->has_larger_than && options->has_smaller_than && options->larger_than >= options->smaller_than) ||
        (options->status != NULL && strcmp(options->status, "staged") != 0 && strcmp(options->status, "committed") != 0 &&
         strcmp(options->status, "modified") != 0 && strcmp(options->status, "untracked") != 0)) return -1;
    char index_path[PATH_MAX], head[65];
    RosetaStageQueue staged;
    roseta_stage_queue_init(&staged);
    RosetaEntries committed = {0};
    if (metadata_path(root, ".roseta/index", index_path, sizeof(index_path)) != 0 ||
        load_stage_queue(index_path, &staged) != 0 || read_head(root, head) != 0) { roseta_stage_queue_free(&staged); return -1; }
    if (head[0] != '\0') {
        RosetaCommit last;
        if (roseta_load_commit(root, head, &last) != 0) { roseta_stage_queue_free(&staged); return -1; }
        committed = last.entries;
        last.entries.items = NULL;
        last.entries.count = 0;
        roseta_commit_free(&last);
    }
    size_t matches = 0;
    int result = find_files(root, "", &staged, &committed, options, &matches);
    if (result == 0 && matches == 0) puts("No files matched those filters.");
    roseta_stage_queue_free(&staged);
    roseta_entries_free(&committed);
    return result;
}
