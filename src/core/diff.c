#define _POSIX_C_SOURCE 200809L

#include "diff.h"
#include "repository.h"

#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

typedef struct {
    const char *text;
    size_t length;
} DiffLine;

static int path_join(const char *root, const char *relative, char *path, size_t capacity)
{
    int written = snprintf(path, capacity, "%s/%s", root, relative);
    return written >= 0 && (size_t)written < capacity ? 0 : -1;
}

static int read_head_id(const char *root, char id[65])
{
    char path[PATH_MAX];
    FILE *file;
    id[0] = '\0';
    if (path_join(root, ".rosetta/refs/HEAD", path, sizeof(path)) != 0) return -1;
    file = fopen(path, "rb");
    if (file == NULL) return errno == ENOENT ? 0 : -1;
    char buffer[80];
    size_t got = fread(buffer, 1, sizeof(buffer) - 1, file);
    int failed = ferror(file);
    (void)fclose(file);
    if (failed) return -1;
    buffer[got] = '\0';
    size_t length = strlen(buffer);
    while (length > 0 && (buffer[length - 1] == '\n' || buffer[length - 1] == '\r')) buffer[--length] = '\0';
    if (length == 0) return 0;
    if (length != 64) return -1;
    memcpy(id, buffer, 65);
    return 0;
}

static int read_whole_file(const char *path, char **data, size_t *length)
{
    FILE *file = fopen(path, "rb");
    if (file == NULL) {
        if (errno == ENOENT) {
            *data = malloc(1);
            if (*data == NULL) return -1;
            (*data)[0] = '\0';
            *length = 0;
            return 0;
        }
        return -1;
    }
    size_t size = 0, capacity = 4096;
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

static int object_text(const char *root, const char *hash, char **data, size_t *length)
{
    if (hash == NULL || hash[0] == '\0') {
        *data = malloc(1);
        if (*data == NULL) return -1;
        (*data)[0] = '\0';
        *length = 0;
        return 0;
    }
    unsigned char *contents;
    size_t size;
    if (rosetta_read_object(root, hash, &contents, &size) != 0) return -1;
    *data = (char *)contents;
    *length = size;
    return 0;
}

static int entry_hash(const RosettaEntries *entries, const char *path, char hash[65])
{
    for (size_t i = 0; i < entries->count; ++i) {
        if (strcmp(entries->items[i].path, path) == 0 && !entries->items[i].deleted) {
            memcpy(hash, entries->items[i].hash, 65);
            return 1;
        }
    }
    hash[0] = '\0';
    return 0;
}

static size_t split_lines(const char *data, size_t length, DiffLine **lines)
{
    *lines = NULL;
    if (length == 0) return 0;
    size_t capacity = 64, count = 0;
    DiffLine *list = malloc(capacity * sizeof(*list));
    if (list == NULL) return 0;
    size_t start = 0;
    for (size_t i = 0; i <= length; ++i) {
        if (i == length || data[i] == '\n') {
            if (i == length && start == length) break;
            if (count == capacity) {
                capacity *= 2;
                DiffLine *grown = realloc(list, capacity * sizeof(*list));
                if (grown == NULL) { free(list); return 0; }
                list = grown;
            }
            list[count].text = data + start;
            size_t line_length = i - start;
            if (line_length > 0 && list[count].text[line_length - 1] == '\r') line_length--;
            list[count].length = line_length;
            count++;
            start = i + 1;
        }
    }
    *lines = list;
    return count;
}

static int lines_equal(const DiffLine *left, const DiffLine *right)
{
    return left->length == right->length && memcmp(left->text, right->text, left->length) == 0;
}

static void print_line(char prefix, const DiffLine *line)
{
    putchar(prefix);
    if (line->length > 0) fwrite(line->text, 1, line->length, stdout);
    putchar('\n');
}

static int diff_text(const char *old_text, size_t old_length, const char *new_text, size_t new_length)
{
    if (memchr(old_text, '\0', old_length) != NULL || memchr(new_text, '\0', new_length) != NULL) {
        puts("Binary files differ.");
        return 0;
    }
    DiffLine *old_lines = NULL, *new_lines = NULL;
    size_t old_count = split_lines(old_text, old_length, &old_lines);
    size_t new_count = split_lines(new_text, new_length, &new_lines);
    if (old_count == 0 && new_count == 0) {
        free(old_lines);
        free(new_lines);
        return 0;
    }
    if (old_count > 2000 || new_count > 2000) {
        for (size_t i = 0; i < old_count; ++i) print_line('-', &old_lines[i]);
        for (size_t i = 0; i < new_count; ++i) print_line('+', &new_lines[i]);
        free(old_lines);
        free(new_lines);
        return 0;
    }
    size_t width = new_count + 1;
    size_t cells = (old_count + 1) * width;
    if (cells > 4000000) {
        for (size_t i = 0; i < old_count; ++i) print_line('-', &old_lines[i]);
        for (size_t i = 0; i < new_count; ++i) print_line('+', &new_lines[i]);
        free(old_lines);
        free(new_lines);
        return 0;
    }
    int *table = calloc(cells, sizeof(*table));
    if (table == NULL) { free(old_lines); free(new_lines); return -1; }
    for (size_t i = old_count; i-- > 0;) {
        for (size_t j = new_count; j-- > 0;) {
            if (lines_equal(&old_lines[i], &new_lines[j]))
                table[i * width + j] = table[(i + 1) * width + (j + 1)] + 1;
            else {
                int down = table[(i + 1) * width + j];
                int right = table[i * width + (j + 1)];
                table[i * width + j] = down >= right ? down : right;
            }
        }
    }
    size_t i = 0, j = 0;
    while (i < old_count && j < new_count) {
        if (lines_equal(&old_lines[i], &new_lines[j])) {
            print_line(' ', &old_lines[i]);
            i++;
            j++;
        } else if (table[(i + 1) * width + j] >= table[i * width + (j + 1)]) {
            print_line('-', &old_lines[i++]);
        } else {
            print_line('+', &new_lines[j++]);
        }
    }
    while (i < old_count) print_line('-', &old_lines[i++]);
    while (j < new_count) print_line('+', &new_lines[j++]);
    free(table);
    free(old_lines);
    free(new_lines);
    return 0;
}

static int diff_one(const char *root, const char *path, const RosettaEntries *snapshot, const RosettaEntries *index,
                    int staged, int print_header)
{
    char old_hash[65], new_hash[65];
    entry_hash(snapshot, path, old_hash);
    char *old_text;
    size_t old_length;
    if (object_text(root, old_hash, &old_text, &old_length) != 0) return -1;

    char *new_text = NULL;
    size_t new_length = 0;
    if (staged) {
        entry_hash(index, path, new_hash);
        if (object_text(root, new_hash, &new_text, &new_length) != 0) { free(old_text); return -1; }
    } else {
        char full[PATH_MAX];
        if (path_join(root, path, full, sizeof(full)) != 0 ||
            read_whole_file(full, &new_text, &new_length) != 0) { free(old_text); return -1; }
    }

    int same = old_length == new_length && memcmp(old_text, new_text, old_length) == 0;
    if (same) {
        free(old_text);
        free(new_text);
        return 0;
    }
    if (print_header) printf("--- a/%s (last save)\n+++ b/%s (%s)\n", path, path, staged ? "staged" : "working copy");
    int result = diff_text(old_text, old_length, new_text, new_length);
    free(old_text);
    free(new_text);
    return result == 0 ? 1 : -1;
}

int rosetta_diff(const char *root, const char *path, int staged)
{
    char head[65];
    if (read_head_id(root, head) != 0) return -1;
    RosettaEntries snapshot = {0};
    if (head[0] != '\0') {
        RosettaCommit commit;
        if (rosetta_load_commit(root, head, &commit) != 0) return -1;
        snapshot = commit.entries;
        commit.entries.items = NULL;
        commit.entries.count = 0;
        rosetta_commit_free(&commit);
    }
    RosettaEntries index = {0};
    if (staged) {
        char index_path[PATH_MAX];
        if (path_join(root, ".rosetta/index", index_path, sizeof(index_path)) != 0 ||
            rosetta_load_entries(index_path, &index) != 0) {
            rosetta_entries_free(&snapshot);
            return -1;
        }
    }

    int changed = 0;
    if (path != NULL) {
        int result = diff_one(root, path, &snapshot, &index, staged, 1);
        if (result < 0) { rosetta_entries_free(&snapshot); rosetta_entries_free(&index); return -1; }
        changed = result;
    } else {
        for (size_t i = 0; i < snapshot.count; ++i) {
            if (snapshot.items[i].deleted) continue;
            int result = diff_one(root, snapshot.items[i].path, &snapshot, &index, staged, 1);
            if (result < 0) { rosetta_entries_free(&snapshot); rosetta_entries_free(&index); return -1; }
            changed += result;
        }
    }
    rosetta_entries_free(&snapshot);
    rosetta_entries_free(&index);
    if (changed == 0) puts("No changes to show.");
    return 0;
}
