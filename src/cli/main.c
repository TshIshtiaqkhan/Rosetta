#define _XOPEN_SOURCE 700
#include "../core/repository.h"

#include <limits.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

static void usage(FILE *stream)
{
    fprintf(stream, "Usage:\n"
                    "  roseta init [directory]\n"
                    "  roseta add <file>...\n"
                    "  roseta remove <file>...\n"
                    "  roseta commit -m <message>\n"
                    "  roseta log\n"
                    "  roseta tree\n");
}

int main(int argc, char **argv)
{
    if (argc < 2) {
        usage(stderr);
        return 2;
    }
    if (strcmp(argv[1], "init") == 0) {
        if (argc > 3) { usage(stderr); return 2; }
        char current[PATH_MAX];
        const char *path = argc == 3 ? argv[2] : getcwd(current, sizeof(current));
        if (path == NULL || roseta_init(path) != 0) {
            fprintf(stderr, "Could not initialize repository. Check the directory and permissions.\n");
            return 1;
        }
        return 0;
    }

    char root[PATH_MAX];
    if (roseta_find_root(root, sizeof(root)) != 0) {
        fprintf(stderr, "No Roseta repository found. Run 'roseta init' first.\n");
        return 1;
    }
    if (roseta_recover(root) != 0) {
        fprintf(stderr, "Could not recover an interrupted commit. Keep the repository unchanged and inspect .roseta/commit.txn.\n");
        return 1;
    }
    if (strcmp(argv[1], "add") == 0) {
        if (argc < 3) { usage(stderr); return 2; }
        if (roseta_add_many(root, (const char *const *)&argv[2], (size_t)(argc - 2)) != 0) {
            fprintf(stderr, "Could not stage the requested files. Use regular files inside the repository, without '..'.\n");
            return 1;
        }
        return 0;
    }
    if (strcmp(argv[1], "remove") == 0) {
        if (argc < 3) { usage(stderr); return 2; }
        for (int i = 2; i < argc; ++i) {
            if (roseta_remove(root, argv[i]) != 0) {
                fprintf(stderr, "Could not stage removal of '%s'. Use a path that is staged or committed.\n", argv[i]);
                return 1;
            }
        }
        return 0;
    }
    if (strcmp(argv[1], "commit") == 0) {
        if (argc != 4 || strcmp(argv[2], "-m") != 0) { usage(stderr); return 2; }
        char id[65];
        if (roseta_commit(root, argv[3], id) != 0) {
            fprintf(stderr, "Could not create commit. Add files first and provide a message.\n");
            return 1;
        }
        return 0;
    }
    if (strcmp(argv[1], "log") == 0) {
        if (argc != 2) { usage(stderr); return 2; }
        if (roseta_log(root) != 0) {
            fprintf(stderr, "Could not read commit history. Repository metadata may be damaged.\n");
            return 1;
        }
        return 0;
    }
    if (strcmp(argv[1], "tree") == 0) {
        if (argc != 2) { usage(stderr); return 2; }
        if (roseta_tree(root) != 0) {
            fprintf(stderr, "Could not read the project tree. Check file permissions and repository metadata.\n");
            return 1;
        }
        return 0;
    }
    usage(stderr);
    return 2;
}
