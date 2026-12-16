#define _XOPEN_SOURCE 700
#include "../core/jobs.h"
#include "../core/repository.h"

#include <assert.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static int saved_stdout = -1;
static FILE *capture_file = NULL;

static void capture_start(void)
{
    fflush(stdout);
    saved_stdout = dup(STDOUT_FILENO);
    capture_file = tmpfile();
    assert(saved_stdout >= 0 && capture_file != NULL);
    assert(dup2(fileno(capture_file), STDOUT_FILENO) >= 0);
}

static const char *capture_stop(void)
{
    static char buffer[8192];
    fflush(stdout);
    assert(dup2(saved_stdout, STDOUT_FILENO) >= 0);
    close(saved_stdout);
    rewind(capture_file);
    size_t got = fread(buffer, 1, sizeof(buffer) - 1, capture_file);
    buffer[got] = '\0';
    fclose(capture_file);
    return buffer;
}

static void write_file(const char *root, const char *name, const char *text)
{
    char path[4096];
    assert(snprintf(path, sizeof(path), "%s/%s", root, name) > 0);
    FILE *file = fopen(path, "wb");
    assert(file != NULL);
    assert(fwrite(text, 1, strlen(text), file) == strlen(text));
    assert(fclose(file) == 0);
}

static void empty_dir(const char *path)
{
    DIR *dir = opendir(path);
    if (dir == NULL) return;
    struct dirent *entry;
    char child[4096];
    while ((entry = readdir(dir)) != NULL) {
        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0) continue;
        if (snprintf(child, sizeof(child), "%s/%s", path, entry->d_name) > 0) (void)unlink(child);
    }
    (void)closedir(dir);
    (void)rmdir(path);
}

static void remove_tree(const char *root)
{
    char path[4096];
    const char *subdirs[] = {"objects", "commits", "undo", "jobs", "refs/heads"};
    for (size_t i = 0; i < sizeof(subdirs) / sizeof(subdirs[0]); ++i) {
        assert(snprintf(path, sizeof(path), "%s/.rosetta/%s", root, subdirs[i]) > 0);
        empty_dir(path);
    }
    assert(snprintf(path, sizeof(path), "%s/.rosetta/refs", root) > 0);
    empty_dir(path);
    assert(snprintf(path, sizeof(path), "%s/.rosetta", root) > 0);
    empty_dir(path);
    /* Remove the worktree files, then the repository root itself. */
    empty_dir(root);
}

int main(void)
{
    /* --- Queue ordering and persistence (no execution) --- */
    char temporary_a[] = "/tmp/rosetta-jobs-queue.XXXXXX";
    char *root = mkdtemp(temporary_a);
    assert(root != NULL);
    assert(rosetta_init(root) == 0);

    unsigned long first = 0, second = 0, third = 0;
    assert(rosetta_jobs_enqueue(root, "alpha", &first) == 0);
    assert(rosetta_jobs_enqueue(root, "beta", &second) == 0);
    assert(rosetta_jobs_enqueue(root, "gamma", &third) == 0);
    /* FIFO ids are assigned in the order jobs are queued. */
    assert(first == 1 && second == 2 && third == 3);

    capture_start();
    assert(rosetta_jobs_list(root) == 0);
    const char *out = capture_stop();
    assert(strstr(out, "alpha") != NULL);
    assert(strstr(out, "beta") != NULL);
    assert(strstr(out, "gamma") != NULL);
    assert(strstr(out, "#1 ") != NULL);
    assert(strstr(out, "#3 ") != NULL);
    /* Listing order follows ids, so #1 is printed before #3. */
    assert(strstr(out, "#1 ") < strstr(out, "#3 "));
    /* A freshly queued job is still waiting. */
    assert(strstr(out, "[queued]") != NULL);

    /* Messages with whitespace and quotes survive the hex round-trip. */
    const char *tricky = "line one\nline \"two\" with \"quotes\"";
    unsigned long fourth = 0;
    assert(rosetta_jobs_enqueue(root, tricky, &fourth) == 0);
    assert(fourth == 4);
    capture_start();
    assert(rosetta_jobs_list(root) == 0);
    out = capture_stop();
    assert(strstr(out, "line one\nline \"two\" with \"quotes\"") != NULL);

    /* Ids keep increasing after the counter is persisted; a restart of the
     * process (fresh call) must not reuse an id. */
    unsigned long fifth = 0;
    assert(rosetta_jobs_enqueue(root, "epsilon", &fifth) == 0);
    assert(fifth == 5);

    /* A corrupt job file is skipped rather than crashing the listing. */
    char corrupt[4096];
    assert(snprintf(corrupt, sizeof(corrupt), "%s/.rosetta/jobs/job-99", root) > 0);
    FILE *bad = fopen(corrupt, "wb");
    assert(bad != NULL);
    assert(fwrite("not a job", 1, 9, bad) == 9);
    assert(fclose(bad) == 0);
    capture_start();
    assert(rosetta_jobs_list(root) == 0);
    out = capture_stop();
    assert(strstr(out, "alpha") != NULL); /* valid jobs still shown */

    remove_tree(root);

    /* --- FIFO execution order --- */
    char temporary_b[] = "/tmp/rosetta-jobs-run.XXXXXX";
    char *run_root = mkdtemp(temporary_b);
    assert(run_root != NULL);
    assert(rosetta_init(run_root) == 0);
    write_file(run_root, "c.txt", "data\n");
    assert(rosetta_add(run_root, "c.txt") == 0);

    unsigned long run_first = 0, run_second = 0;
    assert(rosetta_jobs_enqueue(run_root, "first-commit", &run_first) == 0);
    assert(rosetta_jobs_enqueue(run_root, "second-commit", &run_second) == 0);
    assert(run_first < run_second);

    assert(rosetta_jobs_run(run_root) == 0);

    capture_start();
    assert(rosetta_jobs_list(run_root) == 0);
    out = capture_stop();
    /*
     * The runner drains the lowest id first. It consumes the staged file and
     * clears the index, so the earlier job is "done" (with a commit id) and
     * the later job, now with nothing staged, has "failed". That ordering is
     * what proves FIFO execution rather than reverse or arbitrary order.
     */
    assert(strstr(out, "#1 [done] first-commit -> ") != NULL);
    assert(strstr(out, "#2 [failed] second-commit") != NULL);

    remove_tree(run_root);
    return 0;
}
