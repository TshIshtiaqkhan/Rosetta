#define _POSIX_C_SOURCE 200809L

#include "graph.h"
#include "repository.h"
#include "theme.h"

#include <dirent.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

#define MAX_LANES 64

typedef struct {
    char name[64];
    char id[65];
} BranchRef;

static int metadata_path(const char *root, const char *relative, char *path, size_t capacity)
{
    int written = snprintf(path, capacity, "%s/%s", root, relative);
    return written >= 0 && (size_t)written < capacity ? 0 : -1;
}

static int valid_hash(const char *text)
{
    if (text == NULL || strlen(text) != 64) return 0;
    for (size_t i = 0; i < 64; ++i)
        if (!((text[i] >= '0' && text[i] <= '9') || (text[i] >= 'a' && text[i] <= 'f'))) return 0;
    return 1;
}

static int read_text(const char *path, char **data, size_t *length)
{
    FILE *file = fopen(path, "rb");
    if (file == NULL) return -1;
    size_t size = 0, capacity = 128;
    char *buffer = malloc(capacity);
    if (buffer == NULL) { (void)fclose(file); return -1; }
    for (;;) {
        if (size + 1 >= capacity) {
            capacity *= 2;
            char *grown = realloc(buffer, capacity);
            if (grown == NULL) { free(buffer); (void)fclose(file); return -1; }
            buffer = grown;
        }
        size_t got = fread(buffer + size, 1, capacity - size - 1, file);
        size += got;
        if (got == 0) break;
    }
    if (ferror(file) || fclose(file) != 0) { free(buffer); return -1; }
    buffer[size] = '\0';
    *data = buffer;
    *length = size;
    return 0;
}

static int trim_id(char *text, size_t *length)
{
    while (*length > 0 && (text[*length - 1] == '\n' || text[*length - 1] == '\r' ||
                           text[*length - 1] == ' ' || text[*length - 1] == '\t'))
        text[--(*length)] = '\0';
    return *length == 0 ? 1 : (valid_hash(text) ? 0 : -1);
}

static int compare_refs(const void *left, const void *right)
{
    const BranchRef *a = left;
    const BranchRef *b = right;
    return strcmp(a->name, b->name);
}

static int load_refs(const char *root, BranchRef **refs, size_t *count, char current[64])
{
    *refs = NULL;
    *count = 0;
    current[0] = '\0';
    char path[PATH_MAX];
    if (metadata_path(root, ".rosetta/refs/current", path, sizeof(path)) == 0) {
        char *data;
        size_t length;
        if (read_text(path, &data, &length) == 0) {
            while (length > 0 && (data[length - 1] == '\n' || data[length - 1] == '\r')) data[--length] = '\0';
            snprintf(current, 64, "%s", data);
            free(data);
        }
    }
    if (metadata_path(root, ".rosetta/refs/heads", path, sizeof(path)) != 0) return 0;
    DIR *dir = opendir(path);
    if (dir == NULL) return errno == ENOENT ? 0 : -1;
    BranchRef *list = NULL;
    size_t used = 0;
    struct dirent *entry;
    while ((entry = readdir(dir)) != NULL) {
        if (entry->d_name[0] == '.') continue;
        char file[PATH_MAX];
        int written = snprintf(file, sizeof(file), "%s/%s", path, entry->d_name);
        if (written < 0 || (size_t)written >= sizeof(file)) continue;
        char *data;
        size_t length;
        if (read_text(file, &data, &length) != 0) continue;
        int valid = trim_id(data, &length);
        if (valid == 0) {
            BranchRef *grown = realloc(list, (used + 1) * sizeof(*list));
            if (grown == NULL) { free(data); free(list); (void)closedir(dir); return -1; }
            list = grown;
            size_t name_length = strlen(entry->d_name);
            if (name_length >= sizeof(list[used].name)) name_length = sizeof(list[used].name) - 1;
            memcpy(list[used].name, entry->d_name, name_length);
            list[used].name[name_length] = '\0';
            memcpy(list[used].id, data, 65);
            used++;
        }
        free(data);
    }
    (void)closedir(dir);
    qsort(list, used, sizeof(*list), compare_refs);
    *refs = list;
    *count = used;
    return 0;
}

static int lane_find(char lanes[][65], const char *id)
{
    for (int i = 0; i < MAX_LANES; ++i)
        if (lanes[i][0] != '\0' && strcmp(lanes[i], id) == 0) return i;
    return -1;
}

static int lane_empty_from(char lanes[][65], int start)
{
    for (int i = start; i < MAX_LANES; ++i)
        if (lanes[i][0] == '\0') return i;
    return -1;
}

static int highest_lane(char lanes[][65])
{
    int highest = -1;
    for (int i = 0; i < MAX_LANES; ++i)
        if (lanes[i][0] != '\0') highest = i;
    return highest;
}

static void print_prefix(char lanes[][65], int column, int max_column)
{
    for (int i = 0; i <= max_column; ++i) {
        if (i == column) fputs("* ", stdout);
        else if (lanes[i][0] != '\0') fputs("| ", stdout);
        else fputs("  ", stdout);
    }
}

static void print_labels(const char *head, const BranchRef *refs, size_t count, const char *current,
                         const char *id)
{
    char labels[512] = "";
    size_t used = 0;
    int first = 1;
    if (head != NULL && strcmp(head, id) == 0) {
        int written;
        if (current[0] != '\0') written = snprintf(labels, sizeof(labels), "HEAD -> %s", current);
        else written = snprintf(labels, sizeof(labels), "HEAD");
        if (written > 0 && (size_t)written < sizeof(labels)) used = (size_t)written;
        first = 0;
    }
    for (size_t i = 0; i < count; ++i) {
        if (strcmp(refs[i].id, id) != 0) continue;
        if (current[0] != '\0' && strcmp(refs[i].name, current) == 0 && !first) continue;
        int written = snprintf(labels + used, sizeof(labels) - used, "%s%s",
                               first ? "" : ", ", refs[i].name);
        if (written < 0 || (size_t)written >= sizeof(labels) - used) break;
        used += (size_t)written;
        first = 0;
    }
    if (used > 0) printf("(%s) ", labels);
}

int rosetta_log_graph(const char *root, size_t limit)
{
    char head[65] = "";
    char head_path[PATH_MAX];
    (void)rosetta_theme_init(root);
    if (metadata_path(root, ".rosetta/refs/HEAD", head_path, sizeof(head_path)) == 0) {
        char *data;
        size_t length;
        if (read_text(head_path, &data, &length) == 0) {
            if (trim_id(data, &length) == 0) memcpy(head, data, 65);
            free(data);
        }
    }
    if (head[0] == '\0') {
        puts("No commits yet.");
        return 0;
    }

    BranchRef *refs = NULL;
    size_t ref_count = 0;
    char current[64];
    if (load_refs(root, &refs, &ref_count, current) != 0) {
        fputs("Could not read branch names.\n", stderr);
        return -1;
    }

    char lanes[MAX_LANES][65];
    memset(lanes, 0, sizeof(lanes));
    memcpy(lanes[0], head, 65);
    size_t printed = 0;
    const char *header = rosetta_theme_label(ROSETTA_LABEL_HEADER);
    const char *reset = rosetta_theme_reset();

    while (printed < (limit == 0 ? (size_t)-1 : limit)) {
        int column = -1;
        for (int i = 0; i < MAX_LANES; ++i) {
            if (lanes[i][0] != '\0') { column = i; break; }
        }
        if (column < 0) break;
        char id[65];
        memcpy(id, lanes[column], 65);

        RosettaCommit commit;
        if (rosetta_load_commit(root, id, &commit) != 0) {
            printf("%*s%s... could not read %.12s%s\n", column * 2, "", header, id, reset);
            memset(lanes[column], 0, 65);
            continue;
        }

        char date[32] = "";
        time_t value = (time_t)commit.timestamp;
        struct tm *tm_value = localtime(&value);
        if (tm_value != NULL) (void)strftime(date, sizeof(date), "%Y-%m-%d", tm_value);
        char message[512];
        snprintf(message, sizeof(message), "%s", commit.message);
        for (char *c = message; *c != '\0'; ++c) if (*c == '\n' || *c == '\r') *c = ' ';

        int max_column = highest_lane(lanes);
        print_prefix(lanes, column, max_column);
        printf("%s", header);
        print_labels(head, refs, ref_count, current, id);
        printf("%.12s%s %s  %s\n", id, reset, date, message);
        printed++;

        char parent[65];
        memcpy(parent, commit.parent, 65);
        char merge_parent[65];
        memcpy(merge_parent, commit.merge_parent, 65);
        rosetta_commit_free(&commit);

        memset(lanes[column], 0, 65);
        const char *parents[2] = {parent, merge_parent};
        int introduced = -1;
        for (int p = 0; p < 2; ++p) {
            if (parents[p][0] == '\0') continue;
            if (lane_find(lanes, parents[p]) >= 0) continue;
            int target = p == 0 ? lane_empty_from(lanes, column) : lane_empty_from(lanes, column + 1);
            if (target < 0) target = lane_empty_from(lanes, 0);
            if (target < 0) continue;
            memcpy(lanes[target], parents[p], 65);
            if (p == 1) introduced = target;
        }
        if (introduced > column) {
            for (int i = 0; i <= highest_lane(lanes); ++i) {
                if (i == column) fputs("| ", stdout);
                else if (i == introduced) fputs("\\ ", stdout);
                else if (lanes[i][0] != '\0') fputs("| ", stdout);
                else fputs("  ", stdout);
            }
            putchar('\n');
        }
    }
    free(refs);
    return 0;
}
