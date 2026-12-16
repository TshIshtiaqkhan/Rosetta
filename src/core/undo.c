#define _POSIX_C_SOURCE 200809L

#include "undo.h"

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

static int metadata_path(const char *root, const char *relative, char *path, size_t capacity)
{
    int written = snprintf(path, capacity, "%s/%s", root, relative);
    return written >= 0 && (size_t)written < capacity ? 0 : -1;
}

static int write_all(int fd, const char *data, size_t length)
{
    while (length > 0) {
        ssize_t written = write(fd, data, length);
        if (written < 0 && errno == EINTR) continue;
        if (written <= 0) return -1;
        data += written;
        length -= (size_t)written;
    }
    return 0;
}

static int atomic_write(const char *path, const char *data, size_t length)
{
    char temporary[PATH_MAX];
    int written = snprintf(temporary, sizeof(temporary), "%s.tmp.XXXXXX", path);
    if (written < 0 || (size_t)written >= sizeof(temporary)) return -1;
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
    *data = buffer;
    *length = size;
    return 0;
}

static int undo_directory(const char *root, char *path, size_t capacity)
{
    if (metadata_path(root, ".rosetta/undo", path, capacity) != 0) return -1;
    if (mkdir(path, 0700) != 0 && errno != EEXIST) return -1;
    return 0;
}

static int read_top(const char *root, unsigned long *top)
{
    char directory[PATH_MAX], path[PATH_MAX];
    if (undo_directory(root, directory, sizeof(directory)) != 0 ||
        metadata_path(root, ".rosetta/undo/top", path, sizeof(path)) != 0) return -1;
    char *data;
    size_t length;
    if (read_file(path, &data, &length) != 0) {
        if (errno == ENOENT) { *top = 0; return 0; }
        return -1;
    }
    while (length > 0 && (data[length - 1] == '\n' || data[length - 1] == '\r')) data[--length] = '\0';
    char *end;
    errno = 0;
    unsigned long value = strtoul(data, &end, 10);
    int result = (errno == 0 && *end == '\0') ? 0 : -1;
    free(data);
    if (result == 0) *top = value;
    return result;
}

static int write_top(const char *root, unsigned long top)
{
    char path[PATH_MAX];
    char text[32];
    if (metadata_path(root, ".rosetta/undo/top", path, sizeof(path)) != 0) return -1;
    int length = snprintf(text, sizeof(text), "%lu\n", top);
    return length > 0 ? atomic_write(path, text, (size_t)length) : -1;
}

static int slot_path(const char *root, unsigned long slot, const char *suffix, char *path, size_t capacity)
{
    char relative[64];
    int written = snprintf(relative, sizeof(relative), ".rosetta/undo/%lu.%s", slot, suffix);
    if (written < 0 || (size_t)written >= sizeof(relative)) return -1;
    return metadata_path(root, relative, path, capacity);
}

int rosetta_undo_push(const char *root, const char *label, const char *index_data, size_t index_length,
                     const char *head)
{
    if (root == NULL || label == NULL || index_data == NULL) return -1;
    char directory[PATH_MAX];
    if (undo_directory(root, directory, sizeof(directory)) != 0) return -1;
    unsigned long top;
    if (read_top(root, &top) != 0) return -1;
    unsigned long slot = top + 1;
    char index_path[PATH_MAX], head_path[PATH_MAX], label_path[PATH_MAX];
    if (slot_path(root, slot, "index", index_path, sizeof(index_path)) != 0 ||
        slot_path(root, slot, "head", head_path, sizeof(head_path)) != 0 ||
        slot_path(root, slot, "label", label_path, sizeof(label_path)) != 0) return -1;
    if (atomic_write(index_path, index_data, index_length) != 0 ||
        atomic_write(head_path, head == NULL ? "" : head, head == NULL ? 0 : strlen(head)) != 0 ||
        atomic_write(label_path, label, strlen(label)) != 0) return -1;
    return write_top(root, slot);
}

int rosetta_undo_preview(const char *root, char *label, size_t capacity)
{
    if (root == NULL || label == NULL || capacity == 0) return -1;
    unsigned long top;
    if (read_top(root, &top) != 0 || top == 0) return -1;
    char path[PATH_MAX];
    if (slot_path(root, top, "label", path, sizeof(path)) != 0) return -1;
    char *data;
    size_t length;
    if (read_file(path, &data, &length) != 0) return -1;
    size_t copied = length < capacity - 1 ? length : capacity - 1;
    memcpy(label, data, copied);
    label[copied] = '\0';
    free(data);
    return 0;
}

static int restore(const char *root, unsigned long slot)
{
    char index_path[PATH_MAX], head_path[PATH_MAX];
    if (slot_path(root, slot, "index", index_path, sizeof(index_path)) != 0 ||
        slot_path(root, slot, "head", head_path, sizeof(head_path)) != 0) return -1;
    char *index_data;
    size_t index_length;
    if (read_file(index_path, &index_data, &index_length) != 0) return -1;
    char *head_data;
    size_t head_length;
    if (read_file(head_path, &head_data, &head_length) != 0) { free(index_data); return -1; }
    while (head_length > 0 && (head_data[head_length - 1] == '\n' || head_data[head_length - 1] == '\r'))
        head_data[--head_length] = '\0';
    char target_index[PATH_MAX], target_head[PATH_MAX];
    int result = metadata_path(root, ".rosetta/index", target_index, sizeof(target_index));
    if (result == 0) result = metadata_path(root, ".rosetta/refs/HEAD", target_head, sizeof(target_head));
    if (result == 0) result = atomic_write(target_index, index_data, index_length);
    if (result == 0) {
        char line[80];
        int length = head_length == 0 ? snprintf(line, sizeof(line), "\n")
                                      : snprintf(line, sizeof(line), "%.*s\n", (int)head_length, head_data);
        if (length < 0) result = -1;
        else result = atomic_write(target_head, line, (size_t)length);
    }
    free(index_data);
    free(head_data);
    return result;
}

int rosetta_undo_pop(const char *root, char *label, size_t capacity)
{
    if (rosetta_undo_preview(root, label, capacity) != 0) return -1;
    unsigned long top;
    if (read_top(root, &top) != 0 || top == 0) return -1;
    if (restore(root, top) != 0) return -1;
    char path[PATH_MAX];
    if (slot_path(root, top, "index", path, sizeof(path)) == 0) (void)unlink(path);
    if (slot_path(root, top, "head", path, sizeof(path)) == 0) (void)unlink(path);
    if (slot_path(root, top, "label", path, sizeof(path)) == 0) (void)unlink(path);
    return write_top(root, top - 1);
}

size_t rosetta_undo_count(const char *root)
{
    unsigned long top;
    if (read_top(root, &top) != 0) return 0;
    return (size_t)top;
}
