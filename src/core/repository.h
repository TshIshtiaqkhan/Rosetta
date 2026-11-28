#ifndef ROSETA_REPOSITORY_H
#define ROSETA_REPOSITORY_H

#include <stddef.h>
#include <time.h>

typedef struct {
    char *path;
    char hash[65];
    int deleted;
} RosetaEntry;

typedef struct {
    RosetaEntry *items;
    size_t count;
} RosetaEntries;

typedef struct {
    char id[65];
    char parent[65];
    long long timestamp;
    char *author;
    char *message;
    RosetaEntries entries;
} RosetaCommit;

int roseta_find_root(char *root, size_t capacity);
int roseta_init(const char *path);
int roseta_add(const char *root, const char *path);
int roseta_add_many(const char *root, const char *const paths[], size_t count);
int roseta_read_object(const char *root, const char *hash, unsigned char **data, size_t *length);
int roseta_remove(const char *root, const char *path);
int roseta_commit(const char *root, const char *message, char id[65]);
int roseta_log(const char *root);
int roseta_tree(const char *root);
int roseta_recover(const char *root);
int roseta_load_entries(const char *path, RosetaEntries *entries);
int roseta_load_commit(const char *root, const char *id, RosetaCommit *commit);
void roseta_entries_free(RosetaEntries *entries);
void roseta_commit_free(RosetaCommit *commit);

#endif
