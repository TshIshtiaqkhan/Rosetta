#define _DEFAULT_SOURCE
#define _POSIX_C_SOURCE 200809L

#include "jobs.h"
#include "lock.h"
#include "repository.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

typedef struct {
    unsigned long id;
    char state[16];
    char *message;
    char result[65];
    long long created;
    long long started;
    long long finished;
} RosettaJob;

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

static int jobs_directory(const char *root, char *path, size_t capacity)
{
    if (metadata_path(root, ".rosetta/jobs", path, capacity) != 0) return -1;
    if (mkdir(path, 0700) != 0 && errno != EEXIST) return -1;
    return 0;
}

static int job_path(const char *root, unsigned long id, char *path, size_t capacity)
{
    char relative[64];
    int written = snprintf(relative, sizeof(relative), ".rosetta/jobs/job-%lu", id);
    if (written < 0 || (size_t)written >= sizeof(relative)) return -1;
    return metadata_path(root, relative, path, capacity);
}

static int append_hex(char **buffer, size_t *length, size_t *capacity, const char *text)
{
    static const char digits[] = "0123456789abcdef";
    size_t needed = strlen(text) * 2;
    while (*length + needed + 1 > *capacity) {
        *capacity *= 2;
        char *grown = realloc(*buffer, *capacity);
        if (grown == NULL) return -1;
        *buffer = grown;
    }
    for (const unsigned char *p = (const unsigned char *)text; *p != '\0'; ++p) {
        (*buffer)[(*length)++] = digits[*p >> 4];
        (*buffer)[(*length)++] = digits[*p & 0xF];
    }
    (*buffer)[*length] = '\0';
    return 0;
}

static int append_text(char **buffer, size_t *length, size_t *capacity, const char *text)
{
    size_t needed = strlen(text);
    while (*length + needed + 1 > *capacity) {
        *capacity *= 2;
        char *grown = realloc(*buffer, *capacity);
        if (grown == NULL) return -1;
        *buffer = grown;
    }
    memcpy(*buffer + *length, text, needed + 1);
    *length += needed;
    return 0;
}

static int decode_hex(const char *hex, char **text)
{
    size_t length = strlen(hex);
    if (length % 2 != 0) return -1;
    char *decoded = malloc(length / 2 + 1);
    if (decoded == NULL) return -1;
    for (size_t i = 0; i < length; i += 2) {
        int high = hex[i] >= '0' && hex[i] <= '9' ? hex[i] - '0'
                 : hex[i] >= 'a' && hex[i] <= 'f' ? hex[i] - 'a' + 10
                 : hex[i] >= 'A' && hex[i] <= 'F' ? hex[i] - 'A' + 10 : -1;
        int low = hex[i + 1] >= '0' && hex[i + 1] <= '9' ? hex[i + 1] - '0'
                : hex[i + 1] >= 'a' && hex[i + 1] <= 'f' ? hex[i + 1] - 'a' + 10
                : hex[i + 1] >= 'A' && hex[i + 1] <= 'F' ? hex[i + 1] - 'A' + 10 : -1;
        if (high < 0 || low < 0) { free(decoded); return -1; }
        decoded[i / 2] = (char)((high << 4) | low);
    }
    decoded[length / 2] = '\0';
    *text = decoded;
    return 0;
}

static void job_free(RosettaJob *job)
{
    free(job->message);
    memset(job, 0, sizeof(*job));
}

static int parse_job(const char *data, size_t length, RosettaJob *job)
{
    memset(job, 0, sizeof(*job));
    char *copy = malloc(length + 1);
    if (copy == NULL) return -1;
    memcpy(copy, data, length);
    copy[length] = '\0';
    char *cursor = copy;
    if (strncmp(cursor, "ROSETTAJOB1\n", 12) != 0) { free(copy); return -1; }
    cursor += 12;
    while (*cursor != '\0') {
        char *newline = strchr(cursor, '\n');
        if (newline == NULL) { free(copy); return -1; }
        *newline = '\0';
        if (strncmp(cursor, "id ", 3) == 0) job->id = strtoul(cursor + 3, NULL, 10);
        else if (strncmp(cursor, "state ", 6) == 0) {
            snprintf(job->state, sizeof(job->state), "%s", cursor + 6);
        } else if (strncmp(cursor, "message ", 8) == 0) {
            if (decode_hex(cursor + 8, &job->message) != 0) { free(copy); return -1; }
        } else if (strncmp(cursor, "result ", 7) == 0) {
            snprintf(job->result, sizeof(job->result), "%s", cursor + 7);
        } else if (strncmp(cursor, "created ", 8) == 0) job->created = strtoll(cursor + 8, NULL, 10);
        else if (strncmp(cursor, "started ", 8) == 0) job->started = strtoll(cursor + 8, NULL, 10);
        else if (strncmp(cursor, "finished ", 9) == 0) job->finished = strtoll(cursor + 9, NULL, 10);
        cursor = newline + 1;
    }
    free(copy);
    return job->id != 0 && job->state[0] != '\0' && job->message != NULL ? 0 : -1;
}

static int load_job(const char *root, unsigned long id, RosettaJob *job)
{
    char path[PATH_MAX];
    char *data;
    size_t length;
    if (job_path(root, id, path, sizeof(path)) != 0 || read_file(path, &data, &length) != 0) return -1;
    int result = parse_job(data, length, job);
    free(data);
    if (result != 0) { job_free(job); return -1; }
    return 0;
}

static int save_job(const char *root, RosettaJob *job)
{
    char path[PATH_MAX];
    if (job_path(root, job->id, path, sizeof(path)) != 0) return -1;
    size_t capacity = 512, length = 0;
    char *buffer = malloc(capacity);
    if (buffer == NULL) return -1;
    buffer[0] = '\0';
    int written = snprintf(buffer, capacity, "ROSETTAJOB1\nid %lu\nstate %s\nresult %s\ncreated %lld\nstarted %lld\nfinished %lld\nmessage ",
                           job->id, job->state, job->result[0] == '\0' ? "-" : job->result,
                           job->created, job->started, job->finished);
    if (written < 0) { free(buffer); return -1; }
    length = (size_t)written;
    if (append_hex(&buffer, &length, &capacity, job->message == NULL ? "" : job->message) != 0) {
        free(buffer);
        return -1;
    }
    if (append_text(&buffer, &length, &capacity, "\n") != 0) { free(buffer); return -1; }
    int result = atomic_write(path, buffer, length);
    free(buffer);
    return result;
}

static int read_next_id(const char *root, unsigned long *next)
{
    char path[PATH_MAX];
    *next = 1;
    if (metadata_path(root, ".rosetta/jobs/next", path, sizeof(path)) != 0) return -1;
    char *data;
    size_t length;
    if (read_file(path, &data, &length) != 0) return errno == ENOENT ? 0 : -1;
    char *end;
    errno = 0;
    unsigned long value = strtoul(data, &end, 10);
    free(data);
    if (errno != 0) return -1;
    *next = value == 0 ? 1 : value;
    return 0;
}

static int write_next_id(const char *root, unsigned long next)
{
    char path[PATH_MAX];
    char text[32];
    if (metadata_path(root, ".rosetta/jobs/next", path, sizeof(path)) != 0) return -1;
    int length = snprintf(text, sizeof(text), "%lu\n", next);
    return length > 0 ? atomic_write(path, text, (size_t)length) : -1;
}

int rosetta_jobs_enqueue(const char *root, const char *message, unsigned long *id)
{
    if (root == NULL || message == NULL) return -1;
    char directory[PATH_MAX];
    if (jobs_directory(root, directory, sizeof(directory)) != 0) return -1;
    RosettaLock lock;
    if (rosetta_lock_acquire(root, &lock) != 0) return -1;
    unsigned long next;
    if (read_next_id(root, &next) != 0) { rosetta_lock_release(&lock); return -1; }
    RosettaJob job;
    memset(&job, 0, sizeof(job));
    job.id = next;
    snprintf(job.state, sizeof(job.state), "queued");
    job.message = (char *)message;
    job.created = (long long)time(NULL);
    int result = save_job(root, &job);
    if (result == 0) result = write_next_id(root, next + 1);
    rosetta_lock_release(&lock);
    if (result == 0 && id != NULL) *id = next;
    return result;
}

static int compare_ids(const void *left, const void *right)
{
    unsigned long a = *(const unsigned long *)left;
    unsigned long b = *(const unsigned long *)right;
    return a < b ? -1 : a > b ? 1 : 0;
}

static int collect_ids(const char *root, unsigned long **ids, size_t *count)
{
    char directory[PATH_MAX];
    if (jobs_directory(root, directory, sizeof(directory)) != 0) return -1;
    DIR *dir = opendir(directory);
    if (dir == NULL) return -1;
    size_t capacity = 8, used = 0;
    unsigned long *list = malloc(capacity * sizeof(*list));
    if (list == NULL) { (void)closedir(dir); return -1; }
    struct dirent *entry;
    while ((entry = readdir(dir)) != NULL) {
        if (strncmp(entry->d_name, "job-", 4) != 0) continue;
        char *end;
        errno = 0;
        unsigned long id = strtoul(entry->d_name + 4, &end, 10);
        if (errno != 0 || *end != '\0' || id == 0) continue;
        if (used == capacity) {
            capacity *= 2;
            unsigned long *grown = realloc(list, capacity * sizeof(*list));
            if (grown == NULL) { free(list); (void)closedir(dir); return -1; }
            list = grown;
        }
        list[used++] = id;
    }
    (void)closedir(dir);
    qsort(list, used, sizeof(*list), compare_ids);
    *ids = list;
    *count = used;
    return 0;
}

static int find_next_queued(const char *root, unsigned long *id)
{
    unsigned long *ids;
    size_t count;
    if (collect_ids(root, &ids, &count) != 0) return -1;
    int found = 0;
    for (size_t i = 0; i < count; ++i) {
        RosettaJob job;
        if (load_job(root, ids[i], &job) != 0) continue;
        if (strcmp(job.state, "queued") == 0) { *id = ids[i]; found = 1; }
        job_free(&job);
        if (found) break;
    }
    free(ids);
    return found ? 0 : 1;
}

int rosetta_jobs_run(const char *root)
{
    char directory[PATH_MAX];
    if (jobs_directory(root, directory, sizeof(directory)) != 0) return -1;
    char runner_path[PATH_MAX];
    if (metadata_path(root, ".rosetta/jobs/.runner", runner_path, sizeof(runner_path)) != 0) return -1;
    int runner = open(runner_path, O_RDWR | O_CREAT | O_CLOEXEC, 0600);
    if (runner < 0) return -1;
    while (flock(runner, LOCK_EX) != 0 && errno == EINTR) { }
    int result = 0;
    for (;;) {
        unsigned long id;
        int next = find_next_queued(root, &id);
        if (next == 1) break;
        if (next != 0) { result = -1; break; }
        RosettaJob job;
        if (load_job(root, id, &job) != 0) { result = -1; break; }
        snprintf(job.state, sizeof(job.state), "running");
        job.started = (long long)time(NULL);
        if (save_job(root, &job) != 0) { job_free(&job); result = -1; break; }
        char commit_id[65];
        int committed = rosetta_commit(root, job.message, commit_id);
        if (committed == 0) {
            snprintf(job.state, sizeof(job.state), "done");
            snprintf(job.result, sizeof(job.result), "%s", commit_id);
        } else {
            snprintf(job.state, sizeof(job.state), "failed");
            job.result[0] = '\0';
        }
        job.finished = (long long)time(NULL);
        if (save_job(root, &job) != 0) result = -1;
        job_free(&job);
        if (result != 0) break;
    }
    (void)flock(runner, LOCK_UN);
    (void)close(runner);
    return result;
}

int rosetta_jobs_list(const char *root)
{
    unsigned long *ids;
    size_t count;
    if (collect_ids(root, &ids, &count) != 0) return -1;
    if (count == 0) {
        puts("No background jobs yet.");
        free(ids);
        return 0;
    }
    puts("Background jobs run in the order they were queued.");
    for (size_t i = 0; i < count; ++i) {
        RosettaJob job;
        if (load_job(root, ids[i], &job) != 0) continue;
        printf("#%lu [%s] %s", job.id, job.state, job.message);
        if (strcmp(job.state, "done") == 0 && job.result[0] != '\0') printf(" -> %s", job.result);
        putchar('\n');
        job_free(&job);
    }
    free(ids);
    return 0;
}

int rosetta_jobs_summary(const char *root, size_t *queued, size_t *running)
{
    if (root == NULL || queued == NULL || running == NULL) return -1;
    *queued = 0;
    *running = 0;
    unsigned long *ids;
    size_t count;
    if (collect_ids(root, &ids, &count) != 0) return -1;
    for (size_t i = 0; i < count; ++i) {
        RosettaJob job;
        if (load_job(root, ids[i], &job) != 0) continue;
        if (strcmp(job.state, "queued") == 0) (*queued)++;
        else if (strcmp(job.state, "running") == 0) (*running)++;
        job_free(&job);
    }
    free(ids);
    return 0;
}

int rosetta_commit_background(const char *root, const char *message)
{
    unsigned long id;
    if (rosetta_jobs_enqueue(root, message, &id) != 0) return -1;
    pid_t child = fork();
    if (child < 0) return -1;
    if (child == 0) {
        int null_fd = open("/dev/null", O_WRONLY);
        if (null_fd >= 0) {
            (void)dup2(null_fd, STDOUT_FILENO);
            (void)dup2(null_fd, STDERR_FILENO);
            if (null_fd > STDERR_FILENO) (void)close(null_fd);
        }
        (void)rosetta_jobs_run(root);
        _exit(0);
    }
    printf("Background commit #%lu queued. Check it with 'rosetta jobs'.\n", id);
    return 0;
}
