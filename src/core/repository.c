#define _XOPEN_SOURCE 700
#include "repository.h"
#include "allocator.h"
#include "config.h"
#include "compress.h"
#include "hash_table.h"
#include "lock.h"
#include "lru.h"
#include "sha256.h"
#include "stage_queue.h"
#include "theme.h"
#include "undo.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <pwd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

#define META_LIMIT (16U * 1024U * 1024U)
#define PATH_LIMIT 4096U
#define MMAP_THRESHOLD (64U * 1024U)

typedef struct {
    char *data;
    size_t length;
    size_t capacity;
} Buffer;

static int read_head(const char *root, char head[65]);
static int advance_current_branch(const char *root, const char *id);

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

int rosetta_find_root(char *root, size_t capacity)
{
    char current[PATH_MAX];
    if (getcwd(current, sizeof(current)) == NULL) return -1;
    for (;;) {
        char metadata[PATH_MAX];
        struct stat status;
        if (join_path(metadata, sizeof(metadata), current, ".rosetta") == 0 &&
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
        if (join_path(metadata, sizeof(metadata), current, ".rosetta") == 0 &&
            stat(metadata, &status) == 0 && S_ISDIR(status.st_mode)) {
            if (capacity < 2) return -1;
            strcpy(root, "/");
            return 0;
        }
    }
    return -1;
}

int rosetta_init(const char *path)
{
    char absolute[PATH_MAX];
    if (path == NULL || path[0] == '\0') return -1;
    if (realpath(path, absolute) == NULL) {
        if (errno != ENOENT || mkdir(path, 0700) != 0 || realpath(path, absolute) == NULL) return -1;
    }
    struct stat status;
    if (stat(absolute, &status) != 0 || !S_ISDIR(status.st_mode)) return -1;
    char metadata[PATH_MAX], objects[PATH_MAX], commits[PATH_MAX], refs[PATH_MAX], head[PATH_MAX], index[PATH_MAX];
    if (join_path(metadata, sizeof(metadata), absolute, ".rosetta") != 0 || make_directory(metadata) != 0 ||
        join_path(objects, sizeof(objects), metadata, "objects") != 0 || make_directory(objects) != 0 ||
        join_path(commits, sizeof(commits), metadata, "commits") != 0 || make_directory(commits) != 0 ||
        join_path(refs, sizeof(refs), metadata, "refs") != 0 || make_directory(refs) != 0 ||
        join_path(head, sizeof(head), refs, "HEAD") != 0 || join_path(index, sizeof(index), metadata, "index") != 0) return -1;
    if (access(head, F_OK) != 0 && atomic_write(head, "\n", 1) != 0) return -1;
    if (access(index, F_OK) != 0 && atomic_write(index, "", 0) != 0) return -1;
    char config_file[PATH_MAX];
    if (join_path(config_file, sizeof(config_file), metadata, "config") != 0) return -1;
    if (access(config_file, F_OK) != 0) {
        char author[128];
        rosetta_config_author(absolute, author, sizeof(author));
        if (rosetta_config_set(absolute, "author", author) != 0 ||
            rosetta_config_set_owner(absolute, getuid()) != 0) return -1;
    }
    printf("Initialized Rosetta repository in %s\n", metadata);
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
            if (segment == path && length == 8 && strncmp(segment, ".rosetta", 8) == 0) return 0;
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
    RosettaSha256 context;
    rosetta_sha256_init(&context);
    unsigned char buffer[8192];
    size_t count;
    while ((count = fread(buffer, 1, sizeof(buffer), file)) > 0) rosetta_sha256_update(&context, buffer, count);
    int failed = ferror(file);
    if (fclose(file) != 0) failed = 1;
    if (failed) return -1;
    unsigned char digest[32];
    rosetta_sha256_final(&context, digest);
    rosetta_sha256_hex(digest, hash);
    return 0;
}

static int object_path(const char *root, const char *hash, char *path, size_t capacity)
{
    char relative[96];
    int count = snprintf(relative, sizeof(relative), ".rosetta/objects/%s", hash);
    return count >= 0 && (size_t)count < sizeof(relative) ? join_path(path, capacity, root, relative) : -1;
}

int rosetta_read_object(const char *root, const char *hash, unsigned char **data, size_t *length)
{
    if (root == NULL || !valid_hash(hash) || data == NULL || length == NULL) return -1;
    char path[PATH_MAX];
    if (object_path(root, hash, path, sizeof(path)) != 0) return -1;
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return -1;
    struct stat status;
    if (fstat(fd, &status) != 0 || !S_ISREG(status.st_mode) || status.st_size < 0 ||
        (uintmax_t)status.st_size > SIZE_MAX) {
        (void)close(fd);
        return -1;
    }
    size_t file_size = (size_t)status.st_size;
    unsigned char *raw = NULL;
    int mapped = 0;
    if (file_size >= MMAP_THRESHOLD) {
        void *view = mmap(NULL, file_size, PROT_READ, MAP_PRIVATE, fd, 0);
        if (view != MAP_FAILED) {
            raw = view;
            mapped = 1;
        }
    }
    if (raw == NULL) {
        raw = malloc(file_size == 0 ? 1 : file_size);
        if (raw == NULL) { (void)close(fd); return -1; }
        size_t offset = 0;
        while (offset < file_size) {
            ssize_t got = read(fd, raw + offset, file_size - offset);
            if (got < 0 && errno == EINTR) continue;
            if (got <= 0) {
                free(raw);
                (void)close(fd);
                return -1;
            }
            offset += (size_t)got;
        }
    }
    if (close(fd) != 0) {
        if (mapped) (void)munmap(raw, file_size); else free(raw);
        return -1;
    }
    unsigned char *contents = NULL;
    size_t content_length = 0;
    int result = rosetta_unpack(raw, file_size, &contents, &content_length);
    if (mapped) (void)munmap(raw, file_size); else free(raw);
    if (result != 0) return -1;
    unsigned char digest[32];
    char actual_hash[65];
    RosettaSha256 context;
    rosetta_sha256_init(&context);
    rosetta_sha256_update(&context, contents, content_length);
    rosetta_sha256_final(&context, digest);
    rosetta_sha256_hex(digest, actual_hash);
    if (strcmp(actual_hash, hash) != 0) { free(contents); return -1; }
    *data = contents;
    *length = content_length;
    return 0;
}

static int store_object(const char *root, const char *source, char hash[65], const RosettaHashTable *batch_objects)
{
    char *file_data;
    size_t file_length;
    if (read_file(source, &file_data, &file_length) != 0) return -1;
    unsigned char digest[32];
    RosettaSha256 context;
    rosetta_sha256_init(&context);
    rosetta_sha256_update(&context, file_data, file_length);
    rosetta_sha256_final(&context, digest);
    rosetta_sha256_hex(digest, hash);

    if (rosetta_hash_table_contains(batch_objects, hash)) {
        free(file_data);
        return 0;
    }
    unsigned char *packed = NULL;
    size_t packed_length = 0;
    if (rosetta_pack((const unsigned char *)file_data, file_length, &packed, &packed_length) != 0) {
        free(file_data);
        return -1;
    }
    free(file_data);

    char temporary[PATH_MAX];
    int count = snprintf(temporary, sizeof(temporary), "%s/.rosetta/objects/.tmp.XXXXXX", root);
    if (count < 0 || (size_t)count >= sizeof(temporary)) { free(packed); return -1; }
    int output = mkstemp(temporary);
    if (output < 0) { free(packed); return -1; }
    int result = write_all(output, (const char *)packed, packed_length);
    free(packed);
    if (result == 0 && fchmod(output, 0400) != 0) result = -1;
    if (result == 0 && fsync(output) != 0) result = -1;
    if (close(output) != 0) result = -1;
    if (result != 0) { (void)unlink(temporary); return -1; }

    char destination[PATH_MAX];
    if (object_path(root, hash, destination, sizeof(destination)) != 0) { (void)unlink(temporary); return -1; }
    if (link(temporary, destination) != 0) {
        int saved_errno = errno;
        (void)unlink(temporary);
        if (saved_errno != EEXIST) return -1;
        unsigned char *existing;
        size_t existing_length;
        if (rosetta_read_object(root, hash, &existing, &existing_length) != 0) return -1;
        free(existing);
        return 0;
    }
    if (unlink(temporary) != 0) return -1;
    return 0;
}

static size_t entry_index(const RosettaEntries *entries, const char *path)
{
    for (size_t i = 0; i < entries->count; ++i)
        if (strcmp(entries->items[i].path, path) == 0) return i;
    return entries->count;
}

static int entries_set(RosettaEntries *entries, const char *path, const char *hash)
{
    size_t index = entry_index(entries, path);
    if (index < entries->count) {
        memcpy(entries->items[index].hash, hash, 65);
        entries->items[index].deleted = 0;
        return 0;
    }
    if (entries->count >= 100000) return -1;
    RosettaEntry *items = realloc(entries->items, (entries->count + 1) * sizeof(*items));
    if (items == NULL) return -1;
    entries->items = items;
    items[entries->count].path = strdup(path);
    if (items[entries->count].path == NULL) return -1;
    memcpy(items[entries->count].hash, hash, 65);
    items[entries->count].deleted = 0;
    entries->count++;
    return 0;
}

static int entries_mark_deleted(RosettaEntries *entries, const char *path)
{
    size_t index = entry_index(entries, path);
    if (index == entries->count) {
        if (entries->count >= 100000) return -1;
        RosettaEntry *items = realloc(entries->items, (entries->count + 1) * sizeof(*items));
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

static void entries_remove_at(RosettaEntries *entries, size_t index)
{
    free(entries->items[index].path);
    if (index + 1 < entries->count)
        memmove(&entries->items[index], &entries->items[index + 1], (entries->count - index - 1) * sizeof(*entries->items));
    entries->count--;
}

static void entries_remove_path(RosettaEntries *entries, const char *path)
{
    size_t index = entry_index(entries, path);
    if (index < entries->count) entries_remove_at(entries, index);
}

static int entries_apply_queue(RosettaEntries *destination, const RosettaStageQueue *queue)
{
    for (size_t i = 0; i < queue->count; ++i) {
        const RosettaEntry *entry = rosetta_stage_queue_at_const(queue, i);
        if (entry->deleted) entries_remove_path(destination, entry->path);
        else if (entries_set(destination, entry->path, entry->hash) != 0) return -1;
    }
    return 0;
}

void rosetta_entries_free(RosettaEntries *entries)
{
    for (size_t i = 0; i < entries->count; ++i) free(entries->items[i].path);
    free(entries->items);
    entries->items = NULL;
    entries->count = 0;
}

static int serialize_entries(const RosettaEntries *entries, Buffer *buffer)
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

int rosetta_load_entries(const char *path, RosettaEntries *entries)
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
        if (newline == NULL) { free(data); rosetta_entries_free(entries); return -1; }
        *newline = '\0';
        if (*line != '\0') {
            if (strncmp(line, "delete ", 7) == 0) {
                char *decoded = NULL;
                if (from_hex(line + 7, &decoded) != 0 || !safe_relative_path(decoded) || entries_mark_deleted(entries, decoded) != 0) {
                    free(decoded); free(data); rosetta_entries_free(entries); return -1;
                }
                free(decoded);
            } else if (strncmp(line, "entry ", 6) == 0) {
                char *separator = strrchr(line + 6, ' ');
                if (separator == NULL || !valid_hash(separator + 1)) { free(data); rosetta_entries_free(entries); return -1; }
                *separator = '\0';
                char *decoded = NULL;
                if (from_hex(line + 6, &decoded) != 0 || !safe_relative_path(decoded) ||
                    entries_set(entries, decoded, separator + 1) != 0) {
                    free(decoded); free(data); rosetta_entries_free(entries); return -1;
                }
                free(decoded);
            } else { free(data); rosetta_entries_free(entries); return -1; }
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

static int write_index(const char *root, const RosettaEntries *entries);

static int load_stage_queue(const char *path, RosettaStageQueue *queue)
{
    rosetta_stage_queue_init(queue);
    RosettaEntries entries;
    if (rosetta_load_entries(path, &entries) != 0) return -1;
    for (size_t i = 0; i < entries.count; ++i) {
        int result = entries.items[i].deleted
                         ? rosetta_stage_queue_delete(queue, entries.items[i].path)
                         : rosetta_stage_queue_set(queue, entries.items[i].path, entries.items[i].hash);
        if (result != 0) {
            rosetta_entries_free(&entries);
            rosetta_stage_queue_free(queue);
            return -1;
        }
    }
    rosetta_entries_free(&entries);
    return 0;
}

static int write_stage_queue(const char *root, const RosettaStageQueue *queue)
{
    RosettaEntries entries = {0};
    for (size_t i = 0; i < queue->count; ++i) {
        const RosettaEntry *entry = rosetta_stage_queue_at_const(queue, i);
        if (entry->deleted) {
            if (entries_mark_deleted(&entries, entry->path) != 0) { rosetta_entries_free(&entries); return -1; }
        } else if (entries_set(&entries, entry->path, entry->hash) != 0) {
            rosetta_entries_free(&entries);
            return -1;
        }
    }
    int result = write_index(root, &entries);
    rosetta_entries_free(&entries);
    return result;
}

static int write_index(const char *root, const RosettaEntries *entries)
{
    char index_path[PATH_MAX];
    if (metadata_path(root, ".rosetta/index", index_path, sizeof(index_path)) != 0) return -1;
    Buffer serialized = {0};
    int result = serialize_entries(entries, &serialized);
    if (result == 0) result = atomic_write(index_path, serialized.data == NULL ? "" : serialized.data, serialized.length);
    free(serialized.data);
    return result;
}

int rosetta_has_staged(const char *root)
{
    char index_path[PATH_MAX];
    RosettaStageQueue staged;
    rosetta_stage_queue_init(&staged);
    if (metadata_path(root, ".rosetta/index", index_path, sizeof(index_path)) != 0 ||
        load_stage_queue(index_path, &staged) != 0) {
        rosetta_stage_queue_free(&staged);
        return -1;
    }
    int result = staged.count > 0;
    rosetta_stage_queue_free(&staged);
    return result;
}

int rosetta_add(const char *root, const char *path)
{
    const char *paths[] = {path};
    return rosetta_add_many(root, paths, 1);
}

int rosetta_add_many(const char *root, const char *const paths[], size_t count)
{
    RosettaHashTable objects;
    rosetta_hash_table_init(&objects);
    char index_path[PATH_MAX];
    if (metadata_path(root, ".rosetta/index", index_path, sizeof(index_path)) != 0) return -1;
    RosettaLock lock;
    if (rosetta_lock_acquire(root, &lock) != 0) { rosetta_hash_table_free(&objects); return -1; }
    char *saved_index = NULL;
    size_t saved_length = 0;
    if (read_file(index_path, &saved_index, &saved_length) != 0) {
        rosetta_lock_release(&lock);
        rosetta_hash_table_free(&objects);
        return -1;
    }
    RosettaStageQueue queue;
    if (load_stage_queue(index_path, &queue) != 0) {
        free(saved_index);
        rosetta_lock_release(&lock);
        rosetta_hash_table_free(&objects);
        return -1;
    }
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
        if (store_object(root, source, hash, &objects) != 0 || rosetta_hash_table_insert(&objects, hash) != 0) goto add_error;
        if (rosetta_stage_queue_set(&queue, path, hash) != 0) goto add_error;
    }
    if (write_stage_queue(root, &queue) != 0) goto add_error;
    {
        char label[256];
        size_t used = 0;
        int written = snprintf(label, sizeof(label), "add");
        if (written > 0) used = (size_t)written;
        for (size_t i = 0; i < count && used + 2 < sizeof(label); ++i) {
            written = snprintf(label + used, sizeof(label) - used, " %s", paths[i]);
            if (written < 0) break;
            used += (size_t)written;
        }
        char head[65];
        if (read_head(root, head) == 0)
            (void)rosetta_undo_push(root, label, saved_index, saved_length, head);
    }
    free(saved_index);
    rosetta_stage_queue_free(&queue);
    rosetta_hash_table_free(&objects);
    rosetta_lock_release(&lock);
    for (size_t i = 0; i < count; ++i) printf("Staged %s\n", paths[i]);
    return 0;
add_error:
    free(saved_index);
    rosetta_stage_queue_free(&queue);
    rosetta_hash_table_free(&objects);
    rosetta_lock_release(&lock);
    return -1;
}

static int load_current_commit(const char *root, RosettaCommit *commit)
{
    char head[65];
    if (read_head(root, head) != 0) return -1;
    if (head[0] == '\0') {
        memset(commit, 0, sizeof(*commit));
        return 0;
    }
    return rosetta_load_commit(root, head, commit);
}

int rosetta_remove(const char *root, const char *path)
{
    if (!safe_relative_path(path)) return -1;
    char index_path[PATH_MAX];
    if (metadata_path(root, ".rosetta/index", index_path, sizeof(index_path)) != 0) return -1;
    RosettaLock lock;
    if (rosetta_lock_acquire(root, &lock) != 0) return -1;
    char *saved_index;
    size_t saved_length;
    if (read_file(index_path, &saved_index, &saved_length) != 0) {
        rosetta_lock_release(&lock);
        return -1;
    }
    RosettaStageQueue staged;
    if (load_stage_queue(index_path, &staged) != 0) {
        free(saved_index);
        rosetta_lock_release(&lock);
        return -1;
    }
    size_t staged_index = rosetta_stage_queue_find(&staged, path);
    RosettaCommit current;
    if (load_current_commit(root, &current) != 0) {
        free(saved_index);
        rosetta_stage_queue_free(&staged);
        rosetta_lock_release(&lock);
        return -1;
    }
    size_t committed_index = entry_index(&current.entries, path);
    if (staged_index == staged.count && committed_index == current.entries.count) {
        free(saved_index);
        rosetta_stage_queue_free(&staged);
        rosetta_commit_free(&current);
        rosetta_lock_release(&lock);
        return -1;
    }
    if (committed_index < current.entries.count) {
        if (staged_index == staged.count || !rosetta_stage_queue_at(&staged, staged_index)->deleted) {
            if (rosetta_stage_queue_delete(&staged, path) != 0) {
                free(saved_index);
                rosetta_stage_queue_free(&staged);
                rosetta_commit_free(&current);
                rosetta_lock_release(&lock);
                return -1;
            }
        }
    } else if (staged_index < staged.count) {
        rosetta_stage_queue_remove(&staged, staged_index);
    }
    int result = write_stage_queue(root, &staged);
    rosetta_stage_queue_free(&staged);
    rosetta_commit_free(&current);
    if (result == 0) {
        char label[300];
        snprintf(label, sizeof(label), "remove %s", path);
        char head[65];
        if (read_head(root, head) == 0)
            (void)rosetta_undo_push(root, label, saved_index, saved_length, head);
    }
    free(saved_index);
    rosetta_lock_release(&lock);
    if (result != 0) return -1;
    printf("Staged removal of %s\n", path);
    return 0;
}

static int journal_path(const char *root, char *path, size_t capacity)
{
    return metadata_path(root, ".rosetta/journal.log", path, capacity);
}

/* Read the crash-recovery journal. Prefers .rosetta/journal.log and migrates
 * the legacy .rosetta/commit.txn name when that is all an old repository has.
 * errno is ENOENT when no journal exists. */
static int read_journal(const char *root, char **data, size_t *length)
{
    char path[PATH_MAX], legacy[PATH_MAX];
    if (journal_path(root, path, sizeof(path)) != 0 ||
        metadata_path(root, ".rosetta/commit.txn", legacy, sizeof(legacy)) != 0) return -1;
    if (read_file(path, data, length) == 0) return 0;
    if (errno != ENOENT) return -1;
    if (read_file(legacy, data, length) != 0) return -1;
    if (atomic_write(path, *data, *length) != 0 || unlink(legacy) != 0) return -1;
    return 0;
}

int rosetta_recover(const char *root)
{
    char marker_path[PATH_MAX], head_path[PATH_MAX], index_path[PATH_MAX];
    if (journal_path(root, marker_path, sizeof(marker_path)) != 0 ||
        metadata_path(root, ".rosetta/refs/HEAD", head_path, sizeof(head_path)) != 0 ||
        metadata_path(root, ".rosetta/index", index_path, sizeof(index_path)) != 0) return -1;
    char *marker;
    size_t marker_length;
    if (read_journal(root, &marker, &marker_length) != 0) return errno == ENOENT ? 0 : -1;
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
    if (metadata_path(root, ".rosetta/refs/HEAD", path, sizeof(path)) != 0) return -1;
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

#define COMMIT_CACHE_CAPACITY 8

static RosettaLru *commit_cache(void)
{
    static RosettaLru *cache;
    static int failed;
    if (cache == NULL && !failed) {
        cache = rosetta_lru_new(COMMIT_CACHE_CAPACITY);
        if (cache == NULL) failed = 1;
    }
    return cache;
}

/* Parses an in-memory commit record. The buffer is modified in place. */
static int parse_commit(char *data, size_t length, RosettaCommit *commit)
{
    memset(commit, 0, sizeof(*commit));
    unsigned char digest[32];
    char id[65];
    RosettaSha256 hash_context;
    rosetta_sha256_init(&hash_context);
    rosetta_sha256_update(&hash_context, data, length);
    rosetta_sha256_final(&hash_context, digest);
    rosetta_sha256_hex(digest, id);
    char *line = data;
    char *end = data + length;
    if (end - line < 9 || strncmp(line, "ROSETTA1\n", 9) != 0) return -1;
    line += 9;
    int have_parent = 0, have_time = 0, have_author = 0, have_message = 0;
    while (line < end) {
        char *newline = memchr(line, '\n', (size_t)(end - line));
        if (newline == NULL) { rosetta_commit_free(commit); return -1; }
        *newline = '\0';
        if (strncmp(line, "parent ", 7) == 0 && !have_parent) {
            if (strcmp(line + 7, "-") != 0) {
                if (strlen(line + 7) != 64) { rosetta_commit_free(commit); return -1; }
                memcpy(commit->parent, line + 7, 65);
            }
            have_parent = 1;
        } else if (strncmp(line, "merge ", 6) == 0 && commit->merge_parent[0] == '\0') {
            if (strlen(line + 6) != 64) { rosetta_commit_free(commit); return -1; }
            memcpy(commit->merge_parent, line + 6, 65);
        } else if (strncmp(line, "time ", 5) == 0 && !have_time) {
            char *tail;
            errno = 0;
            commit->timestamp = strtoll(line + 5, &tail, 10);
            if (errno != 0 || tail == line + 5 || *tail != '\0') { rosetta_commit_free(commit); return -1; }
            have_time = 1;
        } else if (strncmp(line, "author ", 7) == 0 && !have_author) {
            if (from_hex(line + 7, &commit->author) != 0) { rosetta_commit_free(commit); return -1; }
            have_author = 1;
        } else if (strncmp(line, "message ", 8) == 0 && !have_message) {
            if (from_hex(line + 8, &commit->message) != 0) { rosetta_commit_free(commit); return -1; }
            have_message = 1;
        } else if (strncmp(line, "entry ", 6) == 0) {
            char *separator = strrchr(line + 6, ' ');
            char *decoded = NULL;
            if (separator == NULL || !valid_hash(separator + 1)) { rosetta_commit_free(commit); return -1; }
            *separator = '\0';
            if (from_hex(line + 6, &decoded) != 0 || !safe_relative_path(decoded) ||
                entries_set(&commit->entries, decoded, separator + 1) != 0) {
                free(decoded); rosetta_commit_free(commit); return -1;
            }
            free(decoded);
        } else { rosetta_commit_free(commit); return -1; }
        line = newline + 1;
    }
    if (!have_parent || !have_time || !have_author || !have_message) { rosetta_commit_free(commit); return -1; }
    memcpy(commit->id, id, 65);
    return 0;
}

int rosetta_load_commit(const char *root, const char *id, RosettaCommit *commit)
{
    if (id == NULL || !valid_hash(id)) return -1;
    RosettaLru *cache = commit_cache();
    char *data = NULL;
    size_t length = 0;
    int cached = cache == NULL ? 1 : rosetta_lru_get(cache, id, &data, &length);
    if (cached == 0) {
        int result = parse_commit(data, length, commit);
        rosetta_lru_release(data);
        if (result != 0 || strcmp(commit->id, id) != 0) { rosetta_commit_free(commit); return -1; }
        return 0;
    }
    if (cached < 0) return -1;
    char relative[96], path[PATH_MAX];
    int count = snprintf(relative, sizeof(relative), ".rosetta/commits/%s", id);
    if (count < 0 || (size_t)count >= sizeof(relative) ||
        metadata_path(root, relative, path, sizeof(path)) != 0 ||
        read_file(path, &data, &length) != 0) return -1;
    if (cache != NULL) (void)rosetta_lru_put(cache, id, data, length);
    int result = parse_commit(data, length, commit);
    free(data);
    if (result != 0 || strcmp(commit->id, id) != 0) { rosetta_commit_free(commit); return -1; }
    return 0;
}

void rosetta_commit_free(RosettaCommit *commit)
{
    free(commit->author);
    free(commit->message);
    rosetta_entries_free(&commit->entries);
    memset(commit, 0, sizeof(*commit));
}

static const char *current_author(const char *root, char *buffer, size_t capacity)
{
    if (rosetta_config_author(root, buffer, capacity) != 0) snprintf(buffer, capacity, "%s", "unknown");
    return buffer;
}

static int authorized_commit(const char *root)
{
    uid_t owner;
    if (rosetta_config_owner(root, &owner) != 0) return 0;
    uid_t current = getuid();
    if (current == 0 || current == owner) return 0;
    errno = EPERM;
    return -1;
}

static int build_commit_record(const char *root, const char *parent, const char *merge_parent,
                               const char *message, const RosettaEntries *entries, Buffer *record)
{
    char author[128];
    current_author(root, author, sizeof(author));
    char number[64];
    if (append_text(record, "ROSETTA1\nparent ") != 0 ||
        append_text(record, parent[0] == '\0' ? "-\n" : parent) != 0 ||
        (parent[0] != '\0' && append_text(record, "\n") != 0)) return -1;
    if (merge_parent != NULL && merge_parent[0] != '\0') {
        if (append_text(record, "merge ") != 0 || append_text(record, merge_parent) != 0 ||
            append_text(record, "\n") != 0) return -1;
    }
    int written = snprintf(number, sizeof(number), "time %lld\n", (long long)time(NULL));
    if (written < 0 || (size_t)written >= sizeof(number) || append_text(record, number) != 0 ||
        append_text(record, "author ") != 0 || append_hex(record, author) != 0 ||
        append_text(record, "\nmessage ") != 0 || append_hex(record, message) != 0 ||
        append_text(record, "\n") != 0 || serialize_entries(entries, record) != 0) return -1;
    return 0;
}

/* Writes a commit file with the record's SHA-256 as its name. */
static int publish_commit(const char *root, Buffer *record, char id[65])
{
    unsigned char digest[32];
    RosettaSha256 context;
    rosetta_sha256_init(&context);
    rosetta_sha256_update(&context, record->data, record->length);
    rosetta_sha256_final(&context, digest);
    rosetta_sha256_hex(digest, id);
    char commit_file[PATH_MAX];
    char relative[96];
    int written = snprintf(relative, sizeof(relative), ".rosetta/commits/%s", id);
    if (written < 0 || (size_t)written >= sizeof(relative) ||
        metadata_path(root, relative, commit_file, sizeof(commit_file)) != 0 ||
        atomic_write(commit_file, record->data, record->length) != 0) return -1;
    if (chmod(commit_file, 0400) != 0) return -1;
    RosettaLru *cache = commit_cache();
    if (cache != NULL) (void)rosetta_lru_put(cache, id, record->data, record->length);
    return 0;
}

static int commit_locked(const char *root, const char *message, char id[65])
{
    if (rosetta_recover(root) != 0) return -1;
    if (authorized_commit(root) != 0) return -1;
    char index_path[PATH_MAX], head_path[PATH_MAX], marker_path[PATH_MAX], parent[65];
    if (metadata_path(root, ".rosetta/index", index_path, sizeof(index_path)) != 0 ||
        metadata_path(root, ".rosetta/refs/HEAD", head_path, sizeof(head_path)) != 0 ||
        metadata_path(root, ".rosetta/journal.log", marker_path, sizeof(marker_path)) != 0 ||
        read_head(root, parent) != 0) return -1;
    RosettaStageQueue staged;
    if (load_stage_queue(index_path, &staged) != 0) return -1;
    if (staged.count == 0) { rosetta_stage_queue_free(&staged); return -1; }
    RosettaEntries combined = {0};
    char *undo_index = NULL;
    size_t undo_length = 0;
    if (parent[0] != '\0') {
        RosettaCommit previous;
        if (rosetta_load_commit(root, parent, &previous) != 0) { rosetta_stage_queue_free(&staged); return -1; }
        for (size_t i = 0; i < previous.entries.count; ++i)
            if (entries_set(&combined, previous.entries.items[i].path, previous.entries.items[i].hash) != 0) {
                rosetta_commit_free(&previous); rosetta_stage_queue_free(&staged); rosetta_entries_free(&combined); return -1;
            }
        rosetta_commit_free(&previous);
    }
    if (entries_apply_queue(&combined, &staged) != 0) {
        rosetta_stage_queue_free(&staged);
        rosetta_entries_free(&combined);
        return -1;
    }
    rosetta_stage_queue_free(&staged);
    Buffer record = {0};
    if (build_commit_record(root, parent, NULL, message, &combined, &record) != 0) goto commit_error;
    if (publish_commit(root, &record, id) != 0) goto commit_error;
    char *saved_index;
    size_t saved_index_length;
    if (read_file(index_path, &saved_index, &saved_index_length) != 0) goto commit_error;
    undo_index = malloc(saved_index_length == 0 ? 1 : saved_index_length);
    if (undo_index == NULL) { free(saved_index); goto commit_error; }
    memcpy(undo_index, saved_index, saved_index_length);
    undo_length = saved_index_length;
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
    int written = snprintf(head_value, sizeof(head_value), "%s\n", id);
    if (written < 0 || (size_t)written >= sizeof(head_value) || atomic_write(index_path, "", 0) != 0) {
        (void)rosetta_recover(root);
        goto commit_error;
    }
    if (atomic_write(head_path, head_value, (size_t)written) != 0) {
        (void)rosetta_recover(root);
        goto commit_error;
    }
    /* A leftover marker is harmless: recover() finishes or rolls back on the
     * next run. The commit itself is already published at this point. */
    (void)unlink(marker_path);
    (void)advance_current_branch(root, id);
    {
        char label[300];
        snprintf(label, sizeof(label), "commit \"%.240s\"", message);
        (void)rosetta_undo_push(root, label, undo_index, undo_length, parent);
    }
    free(undo_index);
    free(record.data);
    rosetta_entries_free(&combined);
    printf("Committed as %.12s\n", id);
    return 0;
commit_error:
    free(undo_index);
    free(record.data);
    rosetta_entries_free(&combined);
    return -1;
}

int rosetta_commit(const char *root, const char *message, char id[65])
{
    if (message == NULL || message[0] == '\0') return -1;
    RosettaLock lock;
    if (rosetta_lock_acquire(root, &lock) != 0) return -1;
    int result = commit_locked(root, message, id);
    rosetta_lock_release(&lock);
    return result;
}

int rosetta_undo_last(char *label, size_t capacity, int dry_run)
{
    char root[PATH_MAX];
    if (rosetta_find_root(root, sizeof(root)) != 0) return -1;
    RosettaLock lock;
    if (rosetta_lock_acquire(root, &lock) != 0) return -1;
    int result = dry_run ? rosetta_undo_preview(root, label, capacity)
                         : rosetta_undo_pop(root, label, capacity);
    rosetta_lock_release(&lock);
    return result;
}

int rosetta_memory_report(const char *root)
{
    char head[65], id[65];
    if (read_head(root, head) != 0) return -1;
    memcpy(id, head, 65);
    size_t visited = 0;
    while (id[0] != '\0' && visited < COMMIT_CACHE_CAPACITY) {
        RosettaCommit commit;
        if (rosetta_load_commit(root, id, &commit) != 0) break;
        memcpy(id, commit.parent, 65);
        rosetta_commit_free(&commit);
        visited++;
    }
    RosettaAllocatorStats stats;
    rosetta_allocator_stats(&stats);
    size_t hits = 0, misses = 0, entries = 0;
    rosetta_lru_stats(commit_cache(), &hits, &misses, &entries);
    double fragmentation = 0.0;
    if (stats.free_bytes > 0)
        fragmentation = 100.0 * (1.0 - (double)stats.largest_free / (double)stats.free_bytes);
    puts("Memory report for this run:");
    printf("  Arena size:        %zu bytes\n", stats.arena_bytes);
    printf("  In use:            %zu bytes in %zu allocated block%s\n", stats.in_use_bytes,
           stats.allocated_blocks, stats.allocated_blocks == 1 ? "" : "s");
    printf("  Free:              %zu bytes in %zu free block%s\n", stats.free_bytes,
           stats.free_blocks, stats.free_blocks == 1 ? "" : "s");
    printf("  Largest free block: %zu bytes\n", stats.largest_free);
    printf("  Fragmentation:     %.1f%%\n", fragmentation);
    printf("  Commit cache:      %zu entr%s, %zu hit%s, %zu miss%s\n", entries,
           entries == 1 ? "y" : "ies", hits, hits == 1 ? "" : "s", misses, misses == 1 ? "" : "es");
    printf("  Allocator errors:  %zu\n", stats.errors);
    return 0;
}

int rosetta_login(const char *root, const char *name)
{
    if (root == NULL || name == NULL || name[0] == '\0' || strlen(name) > 120) return -1;
    RosettaLock lock;
    if (rosetta_lock_acquire(root, &lock) != 0) return -1;
    int result = rosetta_config_set(root, "author", name);
    rosetta_lock_release(&lock);
    if (result != 0) return -1;
    printf("You are now saving snapshots as %s.\n", name);
    return 0;
}

int rosetta_whoami(const char *root)
{
    char name[128];
    if (rosetta_config_author(root, name, sizeof(name)) != 0) return -1;
    puts(name);
    return 0;
}

static int valid_branch_name(const char *name)
{
    if (name == NULL) return 0;
    size_t length = strlen(name);
    if (length == 0 || length >= 64 || name[0] == '.') return 0;
    for (size_t i = 0; i < length; ++i) {
        char c = name[i];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
              c == '-' || c == '_' || c == '.')) return 0;
    }
    return 1;
}

static int heads_directory(const char *root, char *path, size_t capacity)
{
    if (metadata_path(root, ".rosetta/refs/heads", path, capacity) != 0) return -1;
    if (mkdir(path, 0700) != 0 && errno != EEXIST) return -1;
    return 0;
}

static int branch_path(const char *root, const char *name, char *path, size_t capacity)
{
    char relative[128];
    int written = snprintf(relative, sizeof(relative), ".rosetta/refs/heads/%s", name);
    if (written < 0 || (size_t)written >= sizeof(relative)) return -1;
    return metadata_path(root, relative, path, capacity);
}

static int read_ref_file(const char *path, char id[65])
{
    char *data;
    size_t length;
    id[0] = '\0';
    if (read_file(path, &data, &length) != 0) return errno == ENOENT ? 1 : -1;
    while (length > 0 && (data[length - 1] == '\n' || data[length - 1] == '\r')) data[--length] = '\0';
    int result = 0;
    if (length == 0) result = 1;
    else if (length != 64 || !valid_hash(data)) result = -1;
    else memcpy(id, data, 65);
    free(data);
    return result;
}

static int write_ref_file(const char *path, const char *id)
{
    char line[67];
    int written = snprintf(line, sizeof(line), "%s\n", id);
    if (written < 0 || (size_t)written >= sizeof(line)) return -1;
    return atomic_write(path, line, (size_t)written);
}

static int current_branch(const char *root, char *name, size_t capacity)
{
    char path[PATH_MAX];
    if (metadata_path(root, ".rosetta/refs/current", path, sizeof(path)) != 0) return -1;
    char *data;
    size_t length;
    if (read_file(path, &data, &length) != 0) return errno == ENOENT ? 1 : -1;
    while (length > 0 && (data[length - 1] == '\n' || data[length - 1] == '\r')) data[--length] = '\0';
    if (length == 0) { free(data); return 1; }
    snprintf(name, capacity, "%s", data);
    free(data);
    return 0;
}

/* Moves the current branch pointer to a commit, creating "main" on first use. */
static int advance_current_branch(const char *root, const char *id)
{
    char name[64];
    int have = current_branch(root, name, sizeof(name));
    if (have < 0) return -1;
    if (have != 0) snprintf(name, sizeof(name), "main");
    char directory[PATH_MAX], path[PATH_MAX], current_path[PATH_MAX];
    if (heads_directory(root, directory, sizeof(directory)) != 0 ||
        branch_path(root, name, path, sizeof(path)) != 0 ||
        metadata_path(root, ".rosetta/refs/current", current_path, sizeof(current_path)) != 0) return -1;
    if (write_ref_file(path, id) != 0) return -1;
    return atomic_write(current_path, name, strlen(name));
}

static int compare_branch_names(const void *left, const void *right)
{
    return strcmp(*(const char *const *)left, *(const char *const *)right);
}

static int list_branches(const char *root)
{
    char directory[PATH_MAX];
    if (heads_directory(root, directory, sizeof(directory)) != 0) return -1;
    char current[64] = "";
    int have_current = current_branch(root, current, sizeof(current)) == 0;
    DIR *dir = opendir(directory);
    if (dir == NULL) return -1;
    char **names = NULL;
    size_t count = 0, capacity = 0, added = 0;
    struct dirent *entry;
    while ((entry = readdir(dir)) != NULL) {
        if (entry->d_name[0] == '.' || !valid_branch_name(entry->d_name)) continue;
        if (count == capacity) {
            capacity = capacity == 0 ? 8 : capacity * 2;
            char **grown = realloc(names, capacity * sizeof(*names));
            if (grown == NULL) { for (size_t i = 0; i < added; ++i) free(names[i]); free(names); (void)closedir(dir); return -1; }
            names = grown;
        }
        names[added] = strdup(entry->d_name);
        if (names[added] != NULL) added++;
        count = added;
    }
    (void)closedir(dir);
    if (added == 0) {
        free(names);
        puts("No branches yet. Make a commit first, then run 'rosetta branch <name>'.");
        return 0;
    }
    qsort(names, added, sizeof(*names), compare_branch_names);
    puts("Branches:");
    for (size_t i = 0; i < added; ++i) {
        printf("%c %s\n", have_current && strcmp(names[i], current) == 0 ? '*' : ' ', names[i]);
        free(names[i]);
    }
    free(names);
    return 0;
}

int rosetta_branch(const char *root, const char *name)
{
    RosettaLock lock;
    if (rosetta_lock_acquire(root, &lock) != 0) return -1;
    if (name == NULL) {
        int result = list_branches(root);
        rosetta_lock_release(&lock);
        return result;
    }
    if (!valid_branch_name(name)) {
        fprintf(stderr, "Use a short branch name with letters, numbers, dots, dashes or underscores.\n");
        rosetta_lock_release(&lock);
        return -1;
    }
    char head[65];
    if (read_head(root, head) != 0 || head[0] == '\0') {
        puts("Make a commit before creating a branch.");
        rosetta_lock_release(&lock);
        return -1;
    }
    char directory[PATH_MAX], path[PATH_MAX];
    if (heads_directory(root, directory, sizeof(directory)) != 0 ||
        branch_path(root, name, path, sizeof(path)) != 0) {
        rosetta_lock_release(&lock);
        return -1;
    }
    if (access(path, F_OK) == 0) {
        fprintf(stderr, "A branch named '%s' already exists.\n", name);
        rosetta_lock_release(&lock);
        return -1;
    }
    int result = write_ref_file(path, head);
    rosetta_lock_release(&lock);
    if (result != 0) return -1;
    printf("Created branch '%s' at %.12s.\n", name, head);
    return 0;
}

int rosetta_checkout(const char *root, const char *name)
{
    if (!valid_branch_name(name)) {
        fprintf(stderr, "That is not a valid branch name. Run 'rosetta branch' to see the list.\n");
        return -1;
    }
    RosettaLock lock;
    if (rosetta_lock_acquire(root, &lock) != 0) return -1;
    char path[PATH_MAX], target[65], head_path[PATH_MAX], index_path[PATH_MAX];
    if (branch_path(root, name, path, sizeof(path)) != 0) { rosetta_lock_release(&lock); return -1; }
    int found = read_ref_file(path, target);
    if (found != 0) {
        fprintf(stderr, "There is no branch named '%s'. Run 'rosetta branch' to see the list.\n", name);
        rosetta_lock_release(&lock);
        return -1;
    }
    char old_head[65];
    if (metadata_path(root, ".rosetta/refs/HEAD", head_path, sizeof(head_path)) != 0 ||
        metadata_path(root, ".rosetta/index", index_path, sizeof(index_path)) != 0 ||
        read_head(root, old_head) != 0) { rosetta_lock_release(&lock); return -1; }
    char *saved_index;
    size_t saved_length;
    if (read_file(index_path, &saved_index, &saved_length) != 0) { rosetta_lock_release(&lock); return -1; }
    char current_path[PATH_MAX];
    if (metadata_path(root, ".rosetta/refs/current", current_path, sizeof(current_path)) != 0 ||
        write_ref_file(head_path, target) != 0 ||
        atomic_write(current_path, name, strlen(name)) != 0 ||
        atomic_write(index_path, "", 0) != 0) {
        free(saved_index);
        rosetta_lock_release(&lock);
        return -1;
    }
    {
        char label[128];
        snprintf(label, sizeof(label), "checkout %s", name);
        (void)rosetta_undo_push(root, label, saved_index, saved_length, old_head);
    }
    free(saved_index);
    rosetta_lock_release(&lock);
    printf("Switched to branch '%s' at %.12s.\n", name, target);
    return 0;
}

typedef struct {
    char (*items)[65];
    size_t count;
    size_t capacity;
} IdStack;

static int stack_push(IdStack *stack, const char *id)
{
    if (id == NULL || !valid_hash(id)) return 0;
    if (stack->count == stack->capacity) {
        size_t capacity = stack->capacity == 0 ? 32 : stack->capacity * 2;
        char (*grown)[65] = realloc(stack->items, capacity * sizeof(*grown));
        if (grown == NULL) return -1;
        stack->items = grown;
        stack->capacity = capacity;
    }
    memcpy(stack->items[stack->count++], id, 65);
    return 0;
}

static int stack_pop(IdStack *stack, char id[65])
{
    if (stack->count == 0) return 0;
    memcpy(id, stack->items[--stack->count], 65);
    return 1;
}

static int collect_ancestors(const char *root, const char *start, RosettaHashTable *seen)
{
    IdStack stack = {0};
    int result = stack_push(&stack, start);
    char id[65];
    while (result == 0 && stack_pop(&stack, id)) {
        if (rosetta_hash_table_contains(seen, id)) continue;
        if (rosetta_hash_table_insert(seen, id) != 0) { result = -1; break; }
        RosettaCommit commit;
        if (rosetta_load_commit(root, id, &commit) != 0) continue;
        if (stack_push(&stack, commit.parent) != 0) result = -1;
        if (result == 0 && stack_push(&stack, commit.merge_parent) != 0) result = -1;
        rosetta_commit_free(&commit);
    }
    free(stack.items);
    return result;
}

static int find_merge_base(const char *root, const char *ours, const char *theirs, char base[65])
{
    RosettaHashTable seen;
    rosetta_hash_table_init(&seen);
    int result = collect_ancestors(root, ours, &seen);
    if (result != 0) { rosetta_hash_table_free(&seen); return -1; }
    IdStack stack = {0};
    result = stack_push(&stack, theirs);
    char id[65];
    int found = 0;
    while (result == 0 && stack_pop(&stack, id)) {
        if (rosetta_hash_table_contains(&seen, id)) {
            memcpy(base, id, 65);
            found = 1;
            break;
        }
        RosettaCommit commit;
        if (rosetta_load_commit(root, id, &commit) != 0) continue;
        if (stack_push(&stack, commit.parent) != 0) result = -1;
        if (result == 0 && stack_push(&stack, commit.merge_parent) != 0) result = -1;
        rosetta_commit_free(&commit);
    }
    free(stack.items);
    rosetta_hash_table_free(&seen);
    if (result != 0) return -1;
    return found;
}

static const char *entry_hash_of(const RosettaEntries *entries, const char *path)
{
    size_t index = entry_index(entries, path);
    if (index == entries->count || entries->items[index].deleted) return "";
    return entries->items[index].hash;
}

static int add_merge_path(RosettaHashTable *seen, const RosettaEntries *base, const RosettaEntries *ours,
                          const RosettaEntries *theirs, const char *path, RosettaEntries *merged, int *conflicts)
{
    if (rosetta_hash_table_contains(seen, path)) return 0;
    if (rosetta_hash_table_insert(seen, path) != 0) return -1;
    const char *base_hash = entry_hash_of(base, path);
    const char *our_hash = entry_hash_of(ours, path);
    const char *their_hash = entry_hash_of(theirs, path);
    const char *result;
    if (strcmp(our_hash, their_hash) == 0) result = our_hash;
    else if (strcmp(base_hash, our_hash) == 0) result = their_hash;
    else if (strcmp(base_hash, their_hash) == 0) result = our_hash;
    else {
        printf("  both changed: %s\n", path);
        (*conflicts)++;
        return 0;
    }
    if (result[0] == '\0') return entries_mark_deleted(merged, path);
    return entries_set(merged, path, result);
}

int rosetta_merge(const char *root, const char *name)
{
    if (!valid_branch_name(name)) {
        fprintf(stderr, "That is not a valid branch name. Run 'rosetta branch' to see the list.\n");
        return -1;
    }
    RosettaLock lock;
    if (rosetta_lock_acquire(root, &lock) != 0) return -1;
    char ours[65], theirs[65], path[PATH_MAX];
    if (read_head(root, ours) != 0 || ours[0] == '\0') {
        puts("Make a commit before merging.");
        rosetta_lock_release(&lock);
        return -1;
    }
    if (branch_path(root, name, path, sizeof(path)) != 0 || read_ref_file(path, theirs) != 0) {
        fprintf(stderr, "There is no branch named '%s'. Run 'rosetta branch' to see the list.\n", name);
        rosetta_lock_release(&lock);
        return -1;
    }
    if (strcmp(ours, theirs) == 0) {
        printf("Already up to date with '%s'.\n", name);
        rosetta_lock_release(&lock);
        return 0;
    }
    char base_id[65];
    int base_found = find_merge_base(root, ours, theirs, base_id);
    if (base_found < 0) { rosetta_lock_release(&lock); return -1; }
    RosettaCommit base = {0}, ours_commit, theirs_commit;
    int have_base = 0;
    if (base_found == 1) {
        if (rosetta_load_commit(root, base_id, &base) != 0) { rosetta_lock_release(&lock); return -1; }
        have_base = 1;
    }
    if (rosetta_load_commit(root, ours, &ours_commit) != 0) {
        if (have_base) rosetta_commit_free(&base);
        rosetta_lock_release(&lock);
        return -1;
    }
    if (rosetta_load_commit(root, theirs, &theirs_commit) != 0) {
        rosetta_commit_free(&ours_commit);
        if (have_base) rosetta_commit_free(&base);
        rosetta_lock_release(&lock);
        return -1;
    }
    RosettaEntries merged = {0};
    RosettaHashTable seen;
    rosetta_hash_table_init(&seen);
    int conflicts = 0, result = 0;
    puts("Merging changes...");
    for (int pass = 0; pass < 3 && result == 0; ++pass) {
        const RosettaEntries *source = pass == 0 ? &ours_commit.entries
                                    : pass == 1 ? &theirs_commit.entries
                                                : &base.entries;
        if (pass == 2 && !have_base) break;
        for (size_t i = 0; i < source->count; ++i) {
            if (source->items[i].deleted) continue;
            result = add_merge_path(&seen, &base.entries, &ours_commit.entries, &theirs_commit.entries,
                                    source->items[i].path, &merged, &conflicts);
            if (result != 0) break;
        }
    }
    rosetta_hash_table_free(&seen);
    if (result != 0) {
        rosetta_entries_free(&merged);
        rosetta_commit_free(&ours_commit);
        rosetta_commit_free(&theirs_commit);
        if (have_base) rosetta_commit_free(&base);
        rosetta_lock_release(&lock);
        return -1;
    }
    if (conflicts > 0) {
        printf("Merge stopped: %d file%s changed in both branches. Nothing was changed.\n", conflicts,
               conflicts == 1 ? "" : "s");
        puts("Resolve them by hand, then run the merge again.");
        rosetta_entries_free(&merged);
        rosetta_commit_free(&ours_commit);
        rosetta_commit_free(&theirs_commit);
        if (have_base) rosetta_commit_free(&base);
        rosetta_lock_release(&lock);
        return -1;
    }

    Buffer record = {0};
    char message[160];
    snprintf(message, sizeof(message), "Merge branch '%s'", name);
    int built = build_commit_record(root, ours, theirs, message, &merged, &record);
    char id[65];
    if (built == 0) built = publish_commit(root, &record, id);
    free(record.data);
    rosetta_entries_free(&merged);
    rosetta_commit_free(&ours_commit);
    rosetta_commit_free(&theirs_commit);
    if (have_base) rosetta_commit_free(&base);
    if (built != 0) { rosetta_lock_release(&lock); return -1; }

    char index_path[PATH_MAX], head_path[PATH_MAX], marker_path[PATH_MAX];
    if (metadata_path(root, ".rosetta/index", index_path, sizeof(index_path)) != 0 ||
        metadata_path(root, ".rosetta/refs/HEAD", head_path, sizeof(head_path)) != 0 ||
        metadata_path(root, ".rosetta/journal.log", marker_path, sizeof(marker_path)) != 0) {
        rosetta_lock_release(&lock);
        return -1;
    }
    char *saved_index;
    size_t saved_length;
    if (read_file(index_path, &saved_index, &saved_length) != 0) { rosetta_lock_release(&lock); return -1; }
    Buffer transaction = {0};
    if (append_text(&transaction, ours) != 0 || append_text(&transaction, "\n") != 0 ||
        append_text(&transaction, id) != 0 || append_text(&transaction, "\n") != 0 ||
        buffer_append(&transaction, saved_index, saved_length) != 0 ||
        atomic_write(marker_path, transaction.data, transaction.length) != 0 ||
        atomic_write(index_path, "", 0) != 0) {
        free(transaction.data);
        free(saved_index);
        (void)unlink(marker_path);
        rosetta_lock_release(&lock);
        return -1;
    }
    free(transaction.data);
    char head_value[67];
    int written = snprintf(head_value, sizeof(head_value), "%s\n", id);
    if (written < 0 || (size_t)written >= sizeof(head_value) || atomic_write(head_path, head_value, (size_t)written) != 0) {
        free(saved_index);
        (void)rosetta_recover(root);
        rosetta_lock_release(&lock);
        return -1;
    }
    (void)unlink(marker_path);
    (void)advance_current_branch(root, id);
    (void)rosetta_undo_push(root, message, saved_index, saved_length, ours);
    free(saved_index);
    rosetta_lock_release(&lock);
    printf("Merged '%s' into your current branch as %.12s.\n", name, id);
    return 0;
}

int rosetta_commit_preview(const char *root, const char *message)
{
    if (message == NULL || message[0] == '\0') return -1;
    char index_path[PATH_MAX], head[65];
    RosettaStageQueue staged;
    rosetta_stage_queue_init(&staged);
    if (metadata_path(root, ".rosetta/index", index_path, sizeof(index_path)) != 0 ||
        load_stage_queue(index_path, &staged) != 0 || read_head(root, head) != 0 || staged.count == 0) {
        rosetta_stage_queue_free(&staged);
        return -1;
    }
    RosettaEntries before = {0}, after = {0};
    if (head[0] != '\0') {
        RosettaCommit current;
        if (rosetta_load_commit(root, head, &current) != 0) { rosetta_stage_queue_free(&staged); return -1; }
        for (size_t i = 0; i < current.entries.count; ++i) {
            if (entries_set(&before, current.entries.items[i].path, current.entries.items[i].hash) != 0) {
                rosetta_commit_free(&current); rosetta_stage_queue_free(&staged); rosetta_entries_free(&before); return -1;
            }
        }
        rosetta_commit_free(&current);
    }
    for (size_t i = 0; i < before.count; ++i)
        if (entries_set(&after, before.items[i].path, before.items[i].hash) != 0) {
            rosetta_stage_queue_free(&staged); rosetta_entries_free(&before); rosetta_entries_free(&after); return -1;
        }
    if (entries_apply_queue(&after, &staged) != 0) {
        rosetta_stage_queue_free(&staged); rosetta_entries_free(&before); rosetta_entries_free(&after); return -1;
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
    rosetta_stage_queue_free(&staged);
    rosetta_entries_free(&before);
    rosetta_entries_free(&after);
    return 0;
}

int rosetta_log_limit(const char *root, size_t limit)
{
    char id[65];
    (void)rosetta_theme_init(root);
    if (read_head(root, id) != 0) return -1;
    if (id[0] == '\0') { puts("No commits yet."); return 0; }
    size_t count = 0;
    while (id[0] != '\0' && (limit == 0 || count < limit)) {
        if (++count > 100000) return -1;
        RosettaCommit commit;
        if (rosetta_load_commit(root, id, &commit) != 0) return -1;
        time_t value = (time_t)commit.timestamp;
        struct tm *tm_value = localtime(&value);
        char date[64] = "unknown date";
        if (tm_value != NULL && strftime(date, sizeof(date), "%Y-%m-%d %H:%M:%S", tm_value) == 0) strcpy(date, "unknown date");
        printf("%scommit %.12s%s\nDate: %s\nAuthor: %s\n\n    %s\n\n",
               rosetta_theme_label(ROSETTA_LABEL_HEADER), commit.id, rosetta_theme_reset(),
               date, commit.author, commit.message);
        memcpy(id, commit.parent, sizeof(id));
        rosetta_commit_free(&commit);
    }
    return 0;
}

int rosetta_log(const char *root)
{
    return rosetta_log_limit(root, 0);
}

static const char *entry_status(const RosettaStageQueue *staged, const RosettaEntries *committed, const char *path, const char *hash)
{
    size_t staged_index = rosetta_stage_queue_find(staged, path);
    if (staged_index < staged->count) {
        const RosettaEntry *entry = rosetta_stage_queue_at_const(staged, staged_index);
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
        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0 || strcmp(entry->d_name, ".rosetta") == 0) continue;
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
    const RosettaTreeOptions *options;
    int first_json_item;
    size_t items;
    RosettaRepoSummary *summary;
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
    if (output->summary != NULL) {
        if (!directory) {
            if (strncmp(status, "staged", 6) == 0) output->summary->staged_count++;
            else if (strncmp(status, "modified", 8) == 0) output->summary->modified_count++;
            else if (strcmp(status, "untracked") == 0) output->summary->untracked_count++;
        }
        output->items++;
        return;
    }
    const RosettaTreeOptions *options = output->options;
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
    const char *colour;
    const char *reset = rosetta_theme_reset();
    if (directory) {
        colour = rosetta_theme_label(ROSETTA_LABEL_HEADER);
        printf("%s%s/%s", colour, label, reset);
    } else {
        if (strncmp(status, "staged", 6) == 0) colour = rosetta_theme_label(ROSETTA_LABEL_STAGED);
        else if (strncmp(status, "modified", 8) == 0) colour = rosetta_theme_label(ROSETTA_LABEL_MODIFIED);
        else if (strcmp(status, "committed") == 0) colour = rosetta_theme_label(ROSETTA_LABEL_COMMITTED);
        else colour = rosetta_theme_label(ROSETTA_LABEL_UNTRACKED);
        if (strcmp(status, "staged deletion") == 0) printf("%s[staged]%s %s (deleted)", colour, reset, label);
        else if (strcmp(status, "modified deletion") == 0) printf("%s[modified]%s %s (deleted)", colour, reset, label);
        else printf("%s[%s]%s %s", colour, status, reset, label);
    }
    if (options->show_size && !directory) printf(" (%llu bytes)", size);
    putchar('\n');
    output->items++;
}

static int print_tree(const char *root, const char *relative_dir, const RosettaStageQueue *staged, const RosettaEntries *committed, unsigned int depth, TreeOutput *output)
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
            size_t staged_index = rosetta_stage_queue_find(staged, path);
            const char *status_label;
            char hash[65];
            if (staged_index < staged->count && rosetta_stage_queue_at_const(staged, staged_index)->deleted) {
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
            const RosettaEntry *entry = rosetta_stage_queue_at_const(staged, i);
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
            if (rosetta_stage_queue_find(staged, committed->items[i].path) < staged->count) continue;
            int missing = path_missing(root, committed->items[i].path);
            if (missing < 0) return -1;
            if (missing > 0 && (!output->options->max_depth_set || depth <= output->options->depth))
                tree_item(output, committed->items[i].path, "modified deletion", 0, depth, 0);
        }
    }
    return 0;
}

int rosetta_tree_with_options(const char *root, const RosettaTreeOptions *options)
{
    char index_path[PATH_MAX], head[65];
    (void)rosetta_theme_init(root);
    RosettaStageQueue staged;
    rosetta_stage_queue_init(&staged);
    RosettaEntries committed = {0};
    if (metadata_path(root, ".rosetta/index", index_path, sizeof(index_path)) != 0 ||
        load_stage_queue(index_path, &staged) != 0 || read_head(root, head) != 0) { rosetta_stage_queue_free(&staged); return -1; }
    if (head[0] != '\0') {
        RosettaCommit last;
        if (rosetta_load_commit(root, head, &last) != 0) { rosetta_stage_queue_free(&staged); return -1; }
        committed = last.entries;
        last.entries.items = NULL;
        last.entries.count = 0;
        rosetta_commit_free(&last);
    }
    TreeOutput output = {options, 1, 0, NULL};
    if (options->json) putchar('[');
    int result = print_tree(root, "", &staged, &committed, 0, &output);
    if (options->json) puts("]");
    if (result == 0 && options->status_only && !options->json && output.items == 0) {
        /* A depth limit can hide a real change, so never claim there is none. */
        if (options->max_depth_set) printf("No changes within depth %u.\n", options->depth);
        else puts("No changes since your last save.");
    }
    rosetta_stage_queue_free(&staged);
    rosetta_entries_free(&committed);
    return result;
}

int rosetta_tree(const char *root)
{
    const RosettaTreeOptions options = {0};
    return rosetta_tree_with_options(root, &options);
}

int rosetta_current_branch(const char *root, char *branch, size_t capacity)
{
    if (root == NULL || branch == NULL || capacity == 0) return -1;
    int have = current_branch(root, branch, capacity);
    if (have < 0) return -1;
    if (have == 0) return 0;
    char head[65];
    if (read_head(root, head) != 0) return -1;
    snprintf(branch, capacity, "%s", head[0] != '\0' ? "detached" : "main");
    return 0;
}

int rosetta_repo_summary(const char *root, RosettaRepoSummary *summary)
{
    if (root == NULL || summary == NULL) return -1;
    memset(summary, 0, sizeof(*summary));
    char index_path[PATH_MAX], head[65];
    RosettaStageQueue staged;
    rosetta_stage_queue_init(&staged);
    RosettaEntries committed = {0};
    if (metadata_path(root, ".rosetta/index", index_path, sizeof(index_path)) != 0 ||
        load_stage_queue(index_path, &staged) != 0 || read_head(root, head) != 0) {
        rosetta_stage_queue_free(&staged);
        return -1;
    }
    int have_branch = current_branch(root, summary->branch, sizeof(summary->branch));
    if (have_branch != 0)
        snprintf(summary->branch, sizeof(summary->branch), "%s", head[0] != '\0' ? "detached" : "main");

    char id[65];
    memcpy(id, head, sizeof(id));
    while (id[0] != '\0' && summary->commit_count < 100000) {
        RosettaCommit commit;
        if (rosetta_load_commit(root, id, &commit) != 0) break;
        if (summary->commit_count == 0) {
            summary->last_commit_time = commit.timestamp;
            committed = commit.entries;
            commit.entries.items = NULL;
            commit.entries.count = 0;
        }
        summary->commit_count++;
        memcpy(id, commit.parent, sizeof(id));
        rosetta_commit_free(&commit);
    }

    RosettaTreeOptions options = {0};
    TreeOutput output = {&options, 1, 0, summary};
    int result = print_tree(root, "", &staged, &committed, 0, &output);
    rosetta_stage_queue_free(&staged);
    rosetta_entries_free(&committed);
    return result;
}

static int status_matches(const char *filter, const char *label)
{
    if (strcmp(filter, label) == 0) return 1;
    if (strcmp(filter, "staged") == 0 && strcmp(label, "staged (working copy modified)") == 0) return 1;
    if (strcmp(filter, "modified") == 0 && strcmp(label, "modified deletion") == 0) return 1;
    return 0;
}

static int find_files(const char *root, const char *relative_dir, const RosettaStageQueue *staged,
                      const RosettaEntries *committed, const RosettaFindOptions *options, size_t *matches)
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

int rosetta_find(const char *root, const RosettaFindOptions *options)
{
    if (root == NULL || options == NULL) return -1;
    if ((options->has_larger_than && options->has_smaller_than && options->larger_than >= options->smaller_than) ||
        (options->status != NULL && strcmp(options->status, "staged") != 0 && strcmp(options->status, "committed") != 0 &&
         strcmp(options->status, "modified") != 0 && strcmp(options->status, "untracked") != 0)) return -1;
    char index_path[PATH_MAX], head[65];
    RosettaStageQueue staged;
    rosetta_stage_queue_init(&staged);
    RosettaEntries committed = {0};
    if (metadata_path(root, ".rosetta/index", index_path, sizeof(index_path)) != 0 ||
        load_stage_queue(index_path, &staged) != 0 || read_head(root, head) != 0) { rosetta_stage_queue_free(&staged); return -1; }
    if (head[0] != '\0') {
        RosettaCommit last;
        if (rosetta_load_commit(root, head, &last) != 0) { rosetta_stage_queue_free(&staged); return -1; }
        committed = last.entries;
        last.entries.items = NULL;
        last.entries.count = 0;
        rosetta_commit_free(&last);
    }
    size_t matches = 0;
    int result = find_files(root, "", &staged, &committed, options, &matches);
    if (result == 0 && matches == 0) puts("No files matched those filters.");
    rosetta_stage_queue_free(&staged);
    rosetta_entries_free(&committed);
    return result;
}
