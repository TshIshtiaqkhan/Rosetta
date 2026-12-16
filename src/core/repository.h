#ifndef ROSETTA_REPOSITORY_H
#define ROSETTA_REPOSITORY_H

#include <stddef.h>
#include <time.h>

typedef struct {
    char *path;
    char hash[65];
    int deleted;
} RosettaEntry;

typedef struct {
    RosettaEntry *items;
    size_t count;
} RosettaEntries;

typedef struct {
    char id[65];
    char parent[65];
    char merge_parent[65];
    long long timestamp;
    char *author;
    char *message;
    RosettaEntries entries;
} RosettaCommit;

typedef struct {
    unsigned int depth;
    int max_depth_set;
    int show_size;
    int status_only;
    int json;
} RosettaTreeOptions;

typedef struct {
    unsigned long long larger_than;
    int has_larger_than;
    unsigned long long smaller_than;
    int has_smaller_than;
    time_t modified_after;
    int has_modified_after;
    const char *status;
} RosettaFindOptions;

typedef struct {
    char branch[128];
    size_t commit_count;
    long long last_commit_time;
    size_t staged_count;
    size_t modified_count;
    size_t untracked_count;
} RosettaRepoSummary;

int rosetta_find_root(char *root, size_t capacity);
int rosetta_current_branch(const char *root, char *branch, size_t capacity);
int rosetta_repo_summary(const char *root, RosettaRepoSummary *summary);
int rosetta_init(const char *path);
int rosetta_has_staged(const char *root);
int rosetta_add(const char *root, const char *path);
int rosetta_add_many(const char *root, const char *const paths[], size_t count);
int rosetta_read_object(const char *root, const char *hash, unsigned char **data, size_t *length);
int rosetta_remove(const char *root, const char *path);
int rosetta_commit(const char *root, const char *message, char id[65]);
int rosetta_commit_preview(const char *root, const char *message);
int rosetta_log(const char *root);
int rosetta_log_limit(const char *root, size_t limit);
int rosetta_tree(const char *root);
int rosetta_tree_with_options(const char *root, const RosettaTreeOptions *options);
int rosetta_find(const char *root, const RosettaFindOptions *options);
int rosetta_recover(const char *root);
int rosetta_undo_last(char *label, size_t capacity, int dry_run);
int rosetta_memory_report(const char *root);
int rosetta_login(const char *root, const char *name);
int rosetta_whoami(const char *root);
int rosetta_branch(const char *root, const char *name);
int rosetta_checkout(const char *root, const char *name);
int rosetta_merge(const char *root, const char *name);
int rosetta_load_entries(const char *path, RosettaEntries *entries);
int rosetta_load_commit(const char *root, const char *id, RosettaCommit *commit);
void rosetta_entries_free(RosettaEntries *entries);
void rosetta_commit_free(RosettaCommit *commit);

#endif
