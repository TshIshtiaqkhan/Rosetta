#define _XOPEN_SOURCE 700
#include "../core/diff.h"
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

static void write_file(const char *root, const char *name, const void *data, size_t length)
{
    char path[4096];
    assert(snprintf(path, sizeof(path), "%s/%s", root, name) > 0);
    FILE *file = fopen(path, "wb");
    assert(file != NULL);
    if (length > 0) assert(fwrite(data, 1, length, file) == length);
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
    char temporary[] = "/tmp/rosetta-diff-test.XXXXXX";
    char *root = mkdtemp(temporary);
    assert(root != NULL);
    assert(rosetta_init(root) == 0);

    /* No history and no changes: the diff explains there is nothing to show. */
    capture_start();
    assert(rosetta_diff(root, NULL, 0) == 0);
    assert(strstr(capture_stop(), "No changes to show.") != NULL);

    /* Build a committed baseline. */
    const char *v1 = "one\ntwo\nthree\n";
    write_file(root, "a.txt", v1, strlen(v1));
    assert(rosetta_add(root, "a.txt") == 0);
    char commit_id[65];
    assert(rosetta_commit(root, "v1", commit_id) == 0);
    assert(strlen(commit_id) == 64);

    /* Working copy identical to the last save: nothing to show. */
    capture_start();
    assert(rosetta_diff(root, NULL, 0) == 0);
    assert(strstr(capture_stop(), "No changes to show.") != NULL);

    /* Modified working copy: one changed line and one added line. */
    const char *v2 = "one\nTWO\nthree\nfour\n";
    write_file(root, "a.txt", v2, strlen(v2));
    capture_start();
    assert(rosetta_diff(root, NULL, 0) == 0);
    const char *out = capture_stop();
    assert(strstr(out, "-two") != NULL);
    assert(strstr(out, "+TWO") != NULL);
    assert(strstr(out, "+four") != NULL);
    assert(strstr(out, "--- a/a.txt") != NULL);

    /* Staging the change makes the staged diff report the same edit while
     * the working copy and the index now agree. */
    assert(rosetta_add(root, "a.txt") == 0);
    capture_start();
    assert(rosetta_diff(root, NULL, 1) == 0);
    out = capture_stop();
    assert(strstr(out, "-two") != NULL);
    assert(strstr(out, "+TWO") != NULL);

    /* A path-scoped diff touches only that file. */
    capture_start();
    assert(rosetta_diff(root, "a.txt", 0) == 0);
    out = capture_stop();
    assert(strstr(out, "--- a/a.txt") != NULL);

    /* Binary content is reported, not dumped. */
    const char binary[] = {'x', '\0', 'y', 'z', '\n'};
    write_file(root, "a.txt", binary, sizeof(binary));
    capture_start();
    assert(rosetta_diff(root, "a.txt", 0) == 0);
    assert(strstr(capture_stop(), "Binary files differ.") != NULL);

    remove_tree(root);
    return 0;
}
