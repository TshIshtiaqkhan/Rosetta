#define _POSIX_C_SOURCE 200809L

#include "doctor.h"
#include "config.h"
#include "hash_table.h"
#include "repository.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

typedef struct {
    size_t problems;
    size_t objects;
    size_t commits;
    size_t refs;
} DoctorReport;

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

static void problem(DoctorReport *report, const char *format, ...)
{
    va_list arguments;
    va_start(arguments, format);
    fputs("  Problem: ", stdout);
    vprintf(format, arguments);
    putchar('\n');
    va_end(arguments);
    report->problems++;
}

static int read_text(const char *path, char **data, size_t *length)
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

static int commit_exists(const char *root, const char *id)
{
    char path[PATH_MAX];
    char relative[96];
    int written = snprintf(relative, sizeof(relative), ".rosetta/commits/%s", id);
    if (written < 0 || (size_t)written >= sizeof(relative) ||
        metadata_path(root, relative, path, sizeof(path)) != 0) return 0;
    struct stat status;
    return stat(path, &status) == 0 && S_ISREG(status.st_mode);
}

static int check_object(DoctorReport *report, RosettaHashTable *checked, const char *root,
                        const char *hash, const char *context)
{
    if (!valid_hash(hash)) {
        problem(report, "%s refers to an invalid object name '%s'", context, hash == NULL ? "" : hash);
        return -1;
    }
    if (rosetta_hash_table_contains(checked, hash)) return 0;
    if (rosetta_hash_table_insert(checked, hash) != 0) {
        problem(report, "ran out of memory while checking objects");
        return -1;
    }
    unsigned char *data;
    size_t length;
    if (rosetta_read_object(root, hash, &data, &length) != 0) {
        problem(report, "%s refers to object %.12s, which is missing or corrupt", context, hash);
        return -1;
    }
    free(data);
    report->objects++;
    return 0;
}

static int check_entries(DoctorReport *report, RosettaHashTable *checked, const char *root,
                         const RosettaEntries *entries, const char *context)
{
    int result = 0;
    for (size_t i = 0; i < entries->count; ++i) {
        if (entries->items[i].deleted) continue;
        if (check_object(report, checked, root, entries->items[i].hash, context) != 0) result = -1;
    }
    return result;
}

static void check_layout(DoctorReport *report, const char *root)
{
    static const char *const required[] = {
        ".rosetta", ".rosetta/objects", ".rosetta/commits", ".rosetta/refs",
        ".rosetta/index", ".rosetta/refs/HEAD", ".rosetta/config",
    };
    int missing = 0;
    for (size_t i = 0; i < sizeof(required) / sizeof(required[0]); ++i) {
        char path[PATH_MAX];
        struct stat status;
        if (metadata_path(root, required[i], path, sizeof(path)) != 0 || stat(path, &status) != 0) {
            missing = 1;
            problem(report, "missing %s", required[i]);
        }
    }
    if (!missing) puts("  repository layout: ok");
}

static void check_objects(DoctorReport *report, RosettaHashTable *checked, const char *root)
{
    char directory[PATH_MAX];
    if (metadata_path(root, ".rosetta/objects", directory, sizeof(directory)) != 0) return;
    DIR *dir = opendir(directory);
    if (dir == NULL) return;
    struct dirent *entry;
    size_t files = 0;
    while ((entry = readdir(dir)) != NULL) {
        if (entry->d_name[0] == '.' || !valid_hash(entry->d_name)) continue;
        files++;
        (void)check_object(report, checked, root, entry->d_name, "the object store");
    }
    (void)closedir(dir);
    printf("  objects: %zu stored file%s checked\n", files, files == 1 ? "" : "s");
}

static void check_commits(DoctorReport *report, RosettaHashTable *checked, const char *root)
{
    char directory[PATH_MAX];
    if (metadata_path(root, ".rosetta/commits", directory, sizeof(directory)) != 0) return;
    DIR *dir = opendir(directory);
    if (dir == NULL) return;
    struct dirent *entry;
    while ((entry = readdir(dir)) != NULL) {
        if (entry->d_name[0] == '.' || !valid_hash(entry->d_name)) continue;
        RosettaCommit commit;
        if (rosetta_load_commit(root, entry->d_name, &commit) != 0) {
            problem(report, "snapshot %.12s cannot be read", entry->d_name);
            continue;
        }
        report->commits++;
        if (commit.parent[0] != '\0' && !commit_exists(root, commit.parent))
            problem(report, "snapshot %.12s has a missing parent %.12s", commit.id, commit.parent);
        if (commit.merge_parent[0] != '\0' && !commit_exists(root, commit.merge_parent))
            problem(report, "snapshot %.12s has a missing merge parent %.12s", commit.id, commit.merge_parent);
        if (check_entries(report, checked, root, &commit.entries, "a snapshot") != 0) { }
        rosetta_commit_free(&commit);
    }
    (void)closedir(dir);
    printf("  snapshots: %zu checked\n", report->commits);
}

static void check_ref_file(DoctorReport *report, const char *root, const char *path, const char *label)
{
    char *data;
    size_t length;
    if (read_text(path, &data, &length) != 0) {
        problem(report, "cannot read %s", label);
        return;
    }
    while (length > 0 && (data[length - 1] == '\n' || data[length - 1] == '\r' ||
                          data[length - 1] == ' ' || data[length - 1] == '\t'))
        data[--length] = '\0';
    report->refs++;
    if (length == 0) { free(data); return; }
    if (!valid_hash(data)) problem(report, "%s is not a valid snapshot name", label);
    else if (!commit_exists(root, data)) problem(report, "%s points to missing snapshot %.12s", label, data);
    free(data);
}

static void check_refs(DoctorReport *report, const char *root)
{
    char path[PATH_MAX];
    if (metadata_path(root, ".rosetta/refs/HEAD", path, sizeof(path)) == 0)
        check_ref_file(report, root, path, "HEAD");
    if (metadata_path(root, ".rosetta/refs", path, sizeof(path)) == 0) {
        DIR *dir = opendir(path);
        if (dir != NULL) {
            struct dirent *entry;
            while ((entry = readdir(dir)) != NULL) {
                if (entry->d_name[0] == '.') continue;
                char branch[PATH_MAX];
                int written = snprintf(branch, sizeof(branch), "%s/%s", path, entry->d_name);
                if (written < 0 || (size_t)written >= sizeof(branch)) continue;
                struct stat status;
                if (stat(branch, &status) != 0 || !S_ISREG(status.st_mode)) continue;
                if (strcmp(entry->d_name, "HEAD") == 0 || strcmp(entry->d_name, "current") == 0) continue;
                char label[300];
                snprintf(label, sizeof(label), "branch '%s'", entry->d_name);
                check_ref_file(report, root, branch, label);
            }
            (void)closedir(dir);
        }
    }
    if (metadata_path(root, ".rosetta/refs/heads", path, sizeof(path)) == 0) {
        DIR *dir = opendir(path);
        if (dir != NULL) {
            struct dirent *entry;
            while ((entry = readdir(dir)) != NULL) {
                if (entry->d_name[0] == '.') continue;
                char branch[PATH_MAX];
                int written = snprintf(branch, sizeof(branch), "%s/%s", path, entry->d_name);
                if (written < 0 || (size_t)written >= sizeof(branch)) continue;
                char label[300];
                snprintf(label, sizeof(label), "branch '%s'", entry->d_name);
                check_ref_file(report, root, branch, label);
            }
            (void)closedir(dir);
        }
    }
    printf("  branches and HEAD: %zu reference%s checked\n", report->refs, report->refs == 1 ? "" : "s");
}

static void check_index(DoctorReport *report, RosettaHashTable *checked, const char *root)
{
    char path[PATH_MAX];
    RosettaEntries entries = {0};
    if (metadata_path(root, ".rosetta/index", path, sizeof(path)) != 0) return;
    if (rosetta_load_entries(path, &entries) != 0) {
        problem(report, "the staging area cannot be read");
        return;
    }
    (void)check_entries(report, checked, root, &entries, "the staging area");
    rosetta_entries_free(&entries);
    puts("  staging area: ok");
}

static void check_undo(DoctorReport *report, RosettaHashTable *checked, const char *root)
{
    char directory[PATH_MAX];
    if (metadata_path(root, ".rosetta/undo", directory, sizeof(directory)) != 0) return;
    DIR *dir = opendir(directory);
    if (dir == NULL) {
        if (errno == ENOENT) puts("  undo snapshots: none");
        return;
    }
    size_t files = 0;
    struct dirent *entry;
    while ((entry = readdir(dir)) != NULL) {
        size_t length = strlen(entry->d_name);
        if (length > 5 && strcmp(entry->d_name + length - 5, ".head") == 0) {
            char path[PATH_MAX];
            int written = snprintf(path, sizeof(path), "%s/%s", directory, entry->d_name);
            if (written < 0 || (size_t)written >= sizeof(path)) continue;
            files++;
            char *data;
            size_t size;
            if (read_text(path, &data, &size) != 0) { problem(report, "cannot read an undo snapshot"); continue; }
            if (size > 0 && size < 65) {
                char id[65];
                memcpy(id, data, size);
                id[size] = '\0';
                size_t used = size;
                while (used > 0 && (id[used - 1] == '\n' || id[used - 1] == '\r')) id[--used] = '\0';
                if (!valid_hash(id)) problem(report, "an undo snapshot has an invalid HEAD name");
                else if (!commit_exists(root, id)) problem(report, "an undo snapshot points to missing snapshot %.12s", id);
            }
            free(data);
        } else if (length > 6 && strcmp(entry->d_name + length - 6, ".index") == 0) {
            char path[PATH_MAX];
            int written = snprintf(path, sizeof(path), "%s/%s", directory, entry->d_name);
            if (written < 0 || (size_t)written >= sizeof(path)) continue;
            files++;
            RosettaEntries entries = {0};
            if (rosetta_load_entries(path, &entries) != 0) problem(report, "an undo staging snapshot cannot be read");
            else (void)check_entries(report, checked, root, &entries, "an undo snapshot");
            rosetta_entries_free(&entries);
        }
    }
    (void)closedir(dir);
    printf("  undo snapshots: %zu file%s checked\n", files, files == 1 ? "" : "s");
}

static void check_journal(DoctorReport *report, const char *root)
{
    char path[PATH_MAX], legacy[PATH_MAX];
    struct stat status;
    int has_journal = metadata_path(root, ".rosetta/journal.log", path, sizeof(path)) == 0 &&
                      stat(path, &status) == 0;
    int has_legacy = metadata_path(root, ".rosetta/commit.txn", legacy, sizeof(legacy)) == 0 &&
                     stat(legacy, &status) == 0;
    if (has_journal)
        problem(report, "an interrupted commit is waiting; the next Rosetta command will recover it");
    else if (has_legacy)
        problem(report, "an old-format journal is waiting; the next Rosetta command will migrate and recover it");
}

static void check_lock(DoctorReport *report, const char *root)
{
    char path[PATH_MAX];
    if (metadata_path(root, ".rosetta/lock", path, sizeof(path)) != 0) return;
    int fd = open(path, O_RDWR | O_CLOEXEC);
    if (fd < 0) {
        if (errno == ENOENT) puts("  lock: free (no lock file)");
        else problem(report, "cannot open the lock file");
        return;
    }
    if (flock(fd, LOCK_EX | LOCK_NB) != 0) {
        if (errno == EWOULDBLOCK) puts("  lock: held by another Rosetta process right now");
        else problem(report, "cannot check the lock file");
    } else {
        (void)flock(fd, LOCK_UN);
        puts("  lock: free");
    }
    (void)close(fd);
}

static void check_autosave(DoctorReport *report, const char *root)
{
    char path[PATH_MAX];
    if (metadata_path(root, ".rosetta/autosave.pid", path, sizeof(path)) != 0) return;
    char *data;
    size_t length;
    if (read_text(path, &data, &length) != 0) {
        if (errno == ENOENT) puts("  auto-save: off");
        else problem(report, "cannot read the auto-save process file");
        return;
    }
    char *end;
    errno = 0;
    long pid = strtol(data, &end, 10);
    free(data);
    if (errno != 0 || pid <= 1) {
        problem(report, "the auto-save process file does not contain a valid process id");
        return;
    }
    if (kill((pid_t)pid, 0) == 0) {
        printf("  auto-save: running as process %ld\n", pid);
    } else if (errno == ESRCH) {
        problem(report, "stale auto-save process file for process %ld; run 'rosetta autosave off'", pid);
    } else {
        printf("  auto-save: process %ld belongs to another user\n", pid);
    }
}

static void check_config(DoctorReport *report, const char *root)
{
    char author[128];
    if (rosetta_config_author(root, author, sizeof(author)) != 0 || author[0] == '\0')
        problem(report, "the author name is missing from .rosetta/config; run 'rosetta login <name>'");
}

int rosetta_doctor(const char *root)
{
    if (root == NULL) return -1;
    DoctorReport report = {0};
    RosettaHashTable checked;
    rosetta_hash_table_init(&checked);

    puts("Checking your project...");
    check_layout(&report, root);
    check_objects(&report, &checked, root);
    check_commits(&report, &checked, root);
    check_refs(&report, root);
    check_index(&report, &checked, root);
    check_undo(&report, &checked, root);
    check_journal(&report, root);
    check_lock(&report, root);
    check_autosave(&report, root);
    check_config(&report, root);

    rosetta_hash_table_free(&checked);
    if (report.problems == 0) {
        puts("Everything looks healthy.");
        return 0;
    }
    printf("Found %zu problem%s. Your files were not changed.\n", report.problems,
           report.problems == 1 ? "" : "s");
    return 1;
}
