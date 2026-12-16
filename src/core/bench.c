#define _POSIX_C_SOURCE 200809L

#include "bench.h"
#include "repository.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

static double now_seconds(void)
{
    struct timespec value;
    if (clock_gettime(CLOCK_MONOTONIC, &value) != 0) return 0.0;
    return (double)value.tv_sec + (double)value.tv_nsec / 1000000000.0;
}

static void human_size(unsigned long long bytes, char *text, size_t capacity)
{
    if (bytes >= 1024ULL * 1024ULL) snprintf(text, capacity, "%.1f MB", (double)bytes / (1024.0 * 1024.0));
    else if (bytes >= 1024ULL) snprintf(text, capacity, "%.1f KB", (double)bytes / 1024.0);
    else snprintf(text, capacity, "%llu B", bytes);
}

static int fill_file(const char *path, unsigned long long size)
{
    FILE *file = fopen(path, "wb");
    if (file == NULL) return -1;
    unsigned char buffer[8192];
    uint32_t state = 0x9E3779B9U;
    unsigned long long written = 0;
    while (written < size) {
        size_t chunk = sizeof(buffer);
        if ((unsigned long long)chunk > size - written) chunk = (size_t)(size - written);
        for (size_t i = 0; i < chunk; ++i) {
            state ^= state << 13;
            state ^= state >> 17;
            state ^= state << 5;
            buffer[i] = (unsigned char)(state >> 24);
        }
        if (fwrite(buffer, 1, chunk, file) != chunk) { (void)fclose(file); return -1; }
        written += chunk;
    }
    return fclose(file) == 0 ? 0 : -1;
}

static int remove_tree(const char *path)
{
    struct stat status;
    if (lstat(path, &status) != 0) return errno == ENOENT ? 0 : -1;
    if (!S_ISDIR(status.st_mode)) return unlink(path);
    DIR *dir = opendir(path);
    if (dir == NULL) return -1;
    struct dirent *entry;
    while ((entry = readdir(dir)) != NULL) {
        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0) continue;
        char child[PATH_MAX];
        int written = snprintf(child, sizeof(child), "%s/%s", path, entry->d_name);
        if (written < 0 || (size_t)written >= sizeof(child)) { (void)closedir(dir); return -1; }
        if (remove_tree(child) != 0) { (void)closedir(dir); return -1; }
    }
    (void)closedir(dir);
    return rmdir(path);
}

static int run_trial(const char *base, unsigned long long size, double *seconds)
{
    char directory[PATH_MAX], path[PATH_MAX];
    int written = snprintf(directory, sizeof(directory), "%s/size-%llu", base, size);
    if (written < 0 || (size_t)written >= sizeof(directory)) return -1;
    if (mkdir(directory, 0700) != 0 && errno != EEXIST) return -1;
    written = snprintf(path, sizeof(path), "%s/bench.bin", directory);
    if (written < 0 || (size_t)written >= sizeof(path)) return -1;

    fflush(stdout);
    int saved = dup(STDOUT_FILENO);
    int quiet = open("/dev/null", O_WRONLY);
    if (saved < 0) return -1;
    if (quiet >= 0) (void)dup2(quiet, STDOUT_FILENO);
    int result = rosetta_init(directory);
    if (result == 0) result = fill_file(path, size);
    double start = now_seconds();
    if (result == 0) result = rosetta_add(directory, "bench.bin");
    char id[65];
    if (result == 0) result = rosetta_commit(directory, "benchmark snapshot", id);
    double finish = now_seconds();
    fflush(stdout);
    (void)dup2(saved, STDOUT_FILENO);
    (void)close(saved);
    if (quiet >= 0) (void)close(quiet);
    *seconds = finish - start;
    return result;
}

int rosetta_bench(void)
{
    static const unsigned long long sizes[] = {1024ULL, 10ULL * 1024ULL, 100ULL * 1024ULL, 1024ULL * 1024ULL};
    char temporary[] = "/tmp/rosetta-bench.XXXXXX";
    char *base = mkdtemp(temporary);
    if (base == NULL) {
        fprintf(stderr, "Could not create a temporary repository for the benchmark.\n");
        return 1;
    }
    puts("Benchmark: staging and saving one file (add + commit)");
    puts("Size        Time        Throughput");
    puts("----------  ----------  ----------------");
    int failed = 0;
    for (size_t i = 0; i < sizeof(sizes) / sizeof(sizes[0]); ++i) {
        double seconds = 0.0;
        if (run_trial(base, sizes[i], &seconds) != 0) {
            fprintf(stderr, "Benchmark failed at %llu bytes.\n", sizes[i]);
            failed = 1;
            break;
        }
        char label[32];
        human_size(sizes[i], label, sizeof(label));
        double throughput = seconds > 0.0 ? (double)sizes[i] / (1024.0 * 1024.0) / seconds : 0.0;
        printf("%-10s  %7.1f ms  %7.1f MB/s\n", label, seconds * 1000.0, throughput);
    }
    if (remove_tree(base) != 0) fputs("Note: the temporary benchmark folder could not be removed.\n", stderr);
    if (failed) return 1;
    puts("\nSmaller snapshots are dominated by fixed costs; throughput shows the data path.");
    return 0;
}
