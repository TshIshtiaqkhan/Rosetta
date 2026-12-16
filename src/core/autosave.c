#define _POSIX_C_SOURCE 200809L

#include "autosave.h"
#include "config.h"
#include "jobs.h"
#include "repository.h"
#include "watch.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

typedef struct {
    char **items;
    size_t count;
    size_t capacity;
} PathList;

static volatile sig_atomic_t daemon_running = 1;

static void stop_daemon_signal(int signal_number)
{
    (void)signal_number;
    daemon_running = 0;
}

static int metadata_path(const char *root, const char *relative, char *path, size_t capacity)
{
    int written = snprintf(path, capacity, "%s/%s", root, relative);
    return written >= 0 && (size_t)written < capacity ? 0 : -1;
}

static int write_pid(const char *root, pid_t pid)
{
    char path[PATH_MAX], text[32];
    if (metadata_path(root, ".rosetta/autosave.pid", path, sizeof(path)) != 0) return -1;
    int length = snprintf(text, sizeof(text), "%ld\n", (long)pid);
    if (length <= 0) return -1;
    char temporary[PATH_MAX];
    int written = snprintf(temporary, sizeof(temporary), "%s.tmp.XXXXXX", path);
    if (written < 0 || (size_t)written >= sizeof(temporary)) return -1;
    int fd = mkstemp(temporary);
    if (fd < 0) return -1;
    int result = 0;
    if (write(fd, text, (size_t)length) != length) result = -1;
    if (result == 0 && fsync(fd) != 0) result = -1;
    if (close(fd) != 0) result = -1;
    if (result == 0 && rename(temporary, path) != 0) result = -1;
    if (result != 0) (void)unlink(temporary);
    return result;
}

static pid_t read_pid(const char *root)
{
    char path[PATH_MAX];
    if (metadata_path(root, ".rosetta/autosave.pid", path, sizeof(path)) != 0) return 0;
    FILE *file = fopen(path, "rb");
    if (file == NULL) return 0;
    long value = 0;
    if (fscanf(file, "%ld", &value) != 1) value = 0;
    (void)fclose(file);
    return value > 1 ? (pid_t)value : 0;
}

static int process_alive(pid_t pid)
{
    if (pid <= 1) return 0;
    if (kill(pid, 0) == 0) return 1;
    return errno == EPERM;
}

static int remove_pid_if_ours(const char *root, pid_t pid)
{
    if (read_pid(root) != pid) return 0;
    char path[PATH_MAX];
    if (metadata_path(root, ".rosetta/autosave.pid", path, sizeof(path)) != 0) return -1;
    return unlink(path);
}

static void log_line(const char *root, const char *format, ...)
{
    char path[PATH_MAX];
    if (metadata_path(root, ".rosetta/autosave.log", path, sizeof(path)) != 0) return;
    FILE *file = fopen(path, "ab");
    if (file == NULL) return;
    time_t now = time(NULL);
    struct tm *value = localtime(&now);
    char stamp[32] = "";
    if (value != NULL) (void)strftime(stamp, sizeof(stamp), "%Y-%m-%d %H:%M:%S", value);
    fprintf(file, "%s ", stamp);
    va_list arguments;
    va_start(arguments, format);
    vfprintf(file, format, arguments);
    va_end(arguments);
    fputc('\n', file);
    (void)fclose(file);
}

static int list_push(PathList *list, const char *path)
{
    if (list->count == list->capacity) {
        size_t capacity = list->capacity == 0 ? 16 : list->capacity * 2;
        char **grown = realloc(list->items, capacity * sizeof(*grown));
        if (grown == NULL) return -1;
        list->items = grown;
        list->capacity = capacity;
    }
    list->items[list->count] = strdup(path);
    if (list->items[list->count] == NULL) return -1;
    list->count++;
    return 0;
}

static void list_free(PathList *list)
{
    for (size_t i = 0; i < list->count; ++i) free(list->items[i]);
    free(list->items);
    memset(list, 0, sizeof(*list));
}

static int collect_files(const char *root, const char *relative, PathList *list)
{
    char directory[PATH_MAX];
    if (relative[0] == '\0') snprintf(directory, sizeof(directory), "%s", root);
    else {
        int written = snprintf(directory, sizeof(directory), "%s/%s", root, relative);
        if (written < 0 || (size_t)written >= sizeof(directory)) return -1;
    }
    DIR *dir = opendir(directory);
    if (dir == NULL) return -1;
    struct dirent *entry;
    int result = 0;
    while ((entry = readdir(dir)) != NULL) {
        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0) continue;
        if (strcmp(entry->d_name, ".rosetta") == 0) continue;
        char path[PATH_MAX], full[PATH_MAX];
        int written = relative[0] == '\0'
                          ? snprintf(path, sizeof(path), "%s", entry->d_name)
                          : snprintf(path, sizeof(path), "%s/%s", relative, entry->d_name);
        if (written < 0 || (size_t)written >= sizeof(path)) { result = -1; break; }
        written = snprintf(full, sizeof(full), "%s/%s", root, path);
        if (written < 0 || (size_t)written >= sizeof(full)) { result = -1; break; }
        struct stat status;
        if (lstat(full, &status) != 0) continue;
        if (S_ISDIR(status.st_mode)) {
            if (collect_files(root, path, list) != 0) { result = -1; break; }
        } else if (S_ISREG(status.st_mode)) {
            if (list_push(list, path) != 0) { result = -1; break; }
        }
    }
    (void)closedir(dir);
    return result;
}

static int path_is_missing(const char *root, const char *relative)
{
    char full[PATH_MAX];
    int written = snprintf(full, sizeof(full), "%s/%s", root, relative);
    if (written < 0 || (size_t)written >= sizeof(full)) return 0;
    struct stat status;
    if (lstat(full, &status) == 0) return S_ISREG(status.st_mode) ? 0 : 1;
    return errno == ENOENT || errno == ENOTDIR ? 1 : 0;
}

static int stage_worktree(const char *root)
{
    PathList files = {0};
    int result = collect_files(root, "", &files);
    if (result == 0 && files.count > 0)
        result = rosetta_add_many(root, (const char *const *)files.items, files.count);
    list_free(&files);
    if (result != 0) return -1;

    char head_path[PATH_MAX];
    if (metadata_path(root, ".rosetta/refs/HEAD", head_path, sizeof(head_path)) != 0) return -1;
    FILE *file = fopen(head_path, "rb");
    if (file != NULL) {
        char line[80] = "";
        if (fgets(line, sizeof(line), file) == NULL) line[0] = '\0';
        (void)fclose(file);
        size_t length = strlen(line);
        while (length > 0 && (line[length - 1] == '\n' || line[length - 1] == '\r')) line[--length] = '\0';
        if (length == 64) {
            RosettaCommit commit;
            if (rosetta_load_commit(root, line, &commit) == 0) {
                for (size_t i = 0; i < commit.entries.count; ++i) {
                    if (commit.entries.items[i].deleted) continue;
                    if (path_is_missing(root, commit.entries.items[i].path))
                        (void)rosetta_remove(root, commit.entries.items[i].path);
                }
                rosetta_commit_free(&commit);
            }
        }
    }
    return rosetta_has_staged(root);
}

static int take_snapshot(const char *root)
{
    int staged = stage_worktree(root);
    if (staged < 0) {
        log_line(root, "could not stage changes");
        return -1;
    }
    if (staged == 0) return 0;
    time_t now = time(NULL);
    struct tm *value = localtime(&now);
    char message[96];
    if (value != NULL) {
        char stamp[32];
        (void)strftime(stamp, sizeof(stamp), "%Y-%m-%d %H:%M:%S", value);
        snprintf(message, sizeof(message), "autosave %s", stamp);
    } else {
        snprintf(message, sizeof(message), "autosave");
    }
    unsigned long id = 0;
    if (rosetta_jobs_enqueue(root, message, &id) != 0) {
        log_line(root, "could not queue snapshot");
        return -1;
    }
    int result = rosetta_jobs_run(root);
    if (result != 0) log_line(root, "snapshot job #%lu failed", id);
    else log_line(root, "queued snapshot job #%lu", id);
    return result;
}

static unsigned long configured_interval(const char *root)
{
    unsigned long seconds = 0;
    if (rosetta_config_get_id(root, "autosave_interval", &seconds) != 0 || seconds == 0) seconds = 600;
    return seconds;
}

static int autosave_is_on(const char *root)
{
    char state[16];
    return rosetta_config_get(root, "autosave", state, sizeof(state)) == 0 && strcmp(state, "on") == 0;
}

static void sleep_interval(unsigned long seconds)
{
    while (seconds > 0 && daemon_running) {
        unsigned int chunk = seconds > 1 ? 1 : (unsigned int)seconds;
        if (sleep(chunk) > 0) break;
        seconds -= chunk;
    }
}

static void daemon_loop(const char *root)
{
    daemon_running = 1;
    struct sigaction action;
    memset(&action, 0, sizeof(action));
    action.sa_handler = stop_daemon_signal;
    sigemptyset(&action.sa_mask);
    (void)sigaction(SIGTERM, &action, NULL);
    (void)sigaction(SIGINT, &action, NULL);

    unsigned long long last = 0;
    if (rosetta_worktree_fingerprint(root, &last) != 0) last = 0;
    while (daemon_running && autosave_is_on(root)) {
        unsigned long long current = 0;
        if (rosetta_worktree_fingerprint(root, &current) != 0) {
            log_line(root, "could not scan the working tree");
            sleep_interval(configured_interval(root));
            continue;
        }
        if (current != last) {
            if (take_snapshot(root) != 0) log_line(root, "snapshot attempt finished with an error");
            last = current;
        }
        sleep_interval(configured_interval(root));
    }
}

static int stop_existing(const char *root, int announce)
{
    pid_t pid = read_pid(root);
    if (pid == 0) return 0;
    if (!process_alive(pid)) {
        (void)remove_pid_if_ours(root, pid);
        return 0;
    }
    if (kill(pid, SIGTERM) != 0 && errno != ESRCH) return -1;
    for (int attempt = 0; attempt < 100; ++attempt) {
        if (!process_alive(pid)) break;
        struct timespec delay = {0, 50 * 1000 * 1000L};
        (void)nanosleep(&delay, NULL);
    }
    if (process_alive(pid)) {
        if (kill(pid, SIGKILL) != 0 && errno != ESRCH) return -1;
        for (int attempt = 0; attempt < 20; ++attempt) {
            if (!process_alive(pid)) break;
            struct timespec delay = {0, 50 * 1000 * 1000L};
            (void)nanosleep(&delay, NULL);
        }
    }
    (void)remove_pid_if_ours(root, pid);
    if (announce) puts("Auto-save stopped.");
    return 0;
}

int rosetta_autosave_on(const char *root, unsigned long interval_seconds)
{
    if (root == NULL || interval_seconds < 1 || interval_seconds > 7UL * 24UL * 60UL * 60UL) return -1;
    if (stop_existing(root, 0) != 0) return -1;
    if (rosetta_config_set(root, "autosave", "on") != 0 ||
        rosetta_config_set_id(root, "autosave_interval", interval_seconds) != 0) {
        (void)rosetta_config_set(root, "autosave", "off");
        return -1;
    }

    int handshake[2];
    if (pipe(handshake) != 0) return -1;
    fflush(stdout);
    fflush(stderr);
    pid_t child = fork();
    if (child < 0) {
        (void)close(handshake[0]);
        (void)close(handshake[1]);
        return -1;
    }
    if (child == 0) {
        (void)close(handshake[0]);
        (void)setsid();
        umask(0077);
        int null_fd = open("/dev/null", O_RDWR);
        if (null_fd >= 0) {
            (void)dup2(null_fd, STDIN_FILENO);
            (void)dup2(null_fd, STDOUT_FILENO);
            (void)dup2(null_fd, STDERR_FILENO);
            if (null_fd > STDERR_FILENO) (void)close(null_fd);
        }
        int started = write_pid(root, getpid()) == 0 ? 1 : 0;
        if (started) (void)write(handshake[1], "1", 1);
        (void)close(handshake[1]);
        if (started) {
            daemon_loop(root);
            (void)remove_pid_if_ours(root, getpid());
        }
        _exit(started ? 0 : 1);
    }
    (void)close(handshake[1]);
    char ready = 0;
    ssize_t got;
    do {
        got = read(handshake[0], &ready, 1);
    } while (got < 0 && errno == EINTR);
    (void)close(handshake[0]);
    if (got != 1 || ready != '1') {
        (void)rosetta_config_set(root, "autosave", "off");
        fprintf(stderr, "Could not start auto-save.\n");
        return -1;
    }
    printf("Auto-save is on. A snapshot is saved after changes, checked every %lu second%s.\n",
           interval_seconds, interval_seconds == 1 ? "" : "s");
    puts("Turn it off with 'rosetta autosave off'.");
    return 0;
}

int rosetta_autosave_off(const char *root)
{
    if (root == NULL) return -1;
    if (stop_existing(root, 1) != 0) return -1;
    if (rosetta_config_set(root, "autosave", "off") != 0) return -1;
    puts("Auto-save will not create new snapshots.");
    return 0;
}

int rosetta_autosave_status(const char *root)
{
    if (root == NULL) return -1;
    unsigned long seconds = configured_interval(root);
    pid_t pid = read_pid(root);
    int alive = process_alive(pid);
    if (autosave_is_on(root) && alive) {
        printf("Auto-save is on, checking every %lu second%s (process %ld).\n",
               seconds, seconds == 1 ? "" : "s", (long)pid);
    } else if (autosave_is_on(root)) {
        puts("Auto-save is marked on, but no process is running. Run 'rosetta autosave on --every 10m'.");
        return 1;
    } else {
        puts("Auto-save is off.");
    }
    return 0;
}

int rosetta_autosave_info(const char *root, int *running, unsigned long *interval_seconds)
{
    if (root == NULL || running == NULL || interval_seconds == NULL) return -1;
    *interval_seconds = configured_interval(root);
    pid_t pid = read_pid(root);
    *running = autosave_is_on(root) && process_alive(pid);
    return 0;
}
