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
    char merge_parent[65];
    long long timestamp;
    char *author;
    char *message;
    RosetaEntries entries;
} RosetaCommit;

typedef struct {
    unsigned int depth;
    int max_depth_set;
    int show_size;
    int status_only;
    int json;
} RosetaTreeOptions;

typedef struct {
    unsigned long long larger_than;
    int has_larger_than;
    unsigned long long smaller_than;
    int has_smaller_than;
    time_t modified_after;
    int has_modified_after;
    const char *status;
} RosetaFindOptions;

int roseta_find_root(char *root, size_t capacity);
int roseta_init(const char *path);
int roseta_has_staged(const char *root);
int roseta_add(const char *root, const char *path);
int roseta_add_many(const char *root, const char *const paths[], size_t count);
int roseta_read_object(const char *root, const char *hash, unsigned char **data, size_t *length);
int roseta_remove(const char *root, const char *path);
int roseta_commit(const char *root, const char *message, char id[65]);
int roseta_commit_preview(const char *root, const char *message);
int roseta_log(const char *root);
int roseta_log_limit(const char *root, size_t limit);
int roseta_tree(const char *root);
int roseta_tree_with_options(const char *root, const RosetaTreeOptions *options);
int roseta_find(const char *root, const RosetaFindOptions *options);
int roseta_recover(const char *root);
int roseta_undo_last(char *label, size_t capacity, int dry_run);
int roseta_memory_report(const char *root);
int roseta_login(const char *root, const char *name);
int roseta_whoami(const char *root);
int roseta_branch(const char *root, const char *name);
int roseta_checkout(const char *root, const char *name);
int roseta_merge(const char *root, const char *name);
int roseta_load_entries(const char *path, RosetaEntries *entries);
int roseta_load_commit(const char *root, const char *id, RosetaCommit *commit);
void roseta_entries_free(RosetaEntries *entries);
void roseta_commit_free(RosetaCommit *commit);

#endif
