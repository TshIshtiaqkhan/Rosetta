#define _POSIX_C_SOURCE 200809L

#include "watch.h"

#include <dirent.h>
#include <errno.h>
#include <limits.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

static volatile sig_atomic_t watch_running = 1;

static void stop_watch(int signal_number)
{
    (void)signal_number;
    watch_running = 0;
}

static void mix(unsigned long long *hash, unsigned long long value)
{
    *hash ^= value;
    *hash *= 1099511628211ULL;
}

static void mix_text(unsigned long long *hash, const char *text)
{
    for (const unsigned char *cursor = (const unsigned char *)text; *cursor != '\0'; ++cursor)
        mix(hash, *cursor);
    mix(hash, 0xFF);
}

static int compare_names(const void *left, const void *right)
{
    const char *const *a = left;
    const char *const *b = right;
    return strcmp(*a, *b);
}

static int scan_tree(const char *root, const char *relative, unsigned long long *hash)
{
    char directory[PATH_MAX];
    if (relative[0] == '\0') snprintf(directory, sizeof(directory), "%s", root);
    else {
        int written = snprintf(directory, sizeof(directory), "%s/%s", root, relative);
        if (written < 0 || (size_t)written >= sizeof(directory)) return -1;
    }
    DIR *dir = opendir(directory);
    if (dir == NULL) return -1;
    char **names = NULL;
    size_t used = 0;
    struct dirent *entry;
    while ((entry = readdir(dir)) != NULL) {
        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0) continue;
        if (strcmp(entry->d_name, ".rosetta") == 0) continue;
        char **grown = realloc(names, (used + 1) * sizeof(*names));
        if (grown == NULL) {
            for (size_t i = 0; i < used; ++i) free(names[i]);
            free(names);
            (void)closedir(dir);
            return -1;
        }
        names = grown;
        names[used] = strdup(entry->d_name);
        if (names[used] == NULL) {
            for (size_t i = 0; i < used; ++i) free(names[i]);
            free(names);
            (void)closedir(dir);
            return -1;
        }
        used++;
    }
    (void)closedir(dir);
    qsort(names, used, sizeof(*names), compare_names);
    for (size_t i = 0; i < used; ++i) {
        char path[PATH_MAX], full[PATH_MAX];
        int written = relative[0] == '\0'
                          ? snprintf(path, sizeof(path), "%s", names[i])
                          : snprintf(path, sizeof(path), "%s/%s", relative, names[i]);
        if (written < 0 || (size_t)written >= sizeof(path)) { free(names[i]); continue; }
        written = snprintf(full, sizeof(full), "%s/%s", root, path);
        if (written < 0 || (size_t)written >= sizeof(full)) { free(names[i]); continue; }
        struct stat status;
        if (lstat(full, &status) == 0) {
            mix_text(hash, path);
            mix(hash, (unsigned long long)status.st_mode);
            mix(hash, (unsigned long long)status.st_size);
            mix(hash, (unsigned long long)status.st_mtime);
            mix(hash, (unsigned long long)status.st_mtim.tv_nsec);
            if (S_ISDIR(status.st_mode)) (void)scan_tree(root, path, hash);
        }
        free(names[i]);
    }
    free(names);
    return 0;
}

int rosetta_worktree_fingerprint(const char *root, unsigned long long *fingerprint)
{
    if (root == NULL || fingerprint == NULL) return -1;
    unsigned long long hash = 1469598103934665603ULL;
    int result = scan_tree(root, "", &hash);
    *fingerprint = hash;
    return result;
}

int rosetta_tree_watch(const char *root, const RosettaTreeOptions *options, unsigned int interval_ms)
{
    if (root == NULL || options == NULL) return -1;
    if (interval_ms < 50) interval_ms = 50;
    struct sigaction action;
    memset(&action, 0, sizeof(action));
    action.sa_handler = stop_watch;
    sigemptyset(&action.sa_mask);
    (void)sigaction(SIGINT, &action, NULL);
    (void)sigaction(SIGTERM, &action, NULL);
    watch_running = 1;

    unsigned long long previous = 0;
    if (rosetta_worktree_fingerprint(root, &previous) != 0) return 1;
    printf("Watching for changes. Press Ctrl-C to stop.\n\n");
    int result = rosetta_tree_with_options(root, options);
    fflush(stdout);

    struct timespec delay;
    delay.tv_sec = interval_ms / 1000;
    delay.tv_nsec = (long)(interval_ms % 1000) * 1000000L;
    while (watch_running) {
        struct timespec remaining = delay;
        while (nanosleep(&remaining, &remaining) != 0 && errno == EINTR && watch_running) { }
        if (!watch_running) break;
        unsigned long long current = 0;
        if (rosetta_worktree_fingerprint(root, &current) != 0) { result = 1; break; }
        if (current == previous) continue;
        previous = current;
        fflush(stdout);
        printf("\nChange detected. Refreshing...\n\n");
        result = rosetta_tree_with_options(root, options);
        fflush(stdout);
        if (result != 0) break;
    }
    puts("\nStopped watching.");
    return result;
}
