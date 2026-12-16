#define _XOPEN_SOURCE 700
#include "../core/autosave.h"
#include "../core/bench.h"
#include "../core/diff.h"
#include "../core/doctor.h"
#include "../core/gc.h"
#include "../core/graph.h"
#include "../core/jobs.h"
#include "../core/repository.h"
#include "../core/size.h"
#include "../core/theme.h"
#include "../core/watch.h"
#include "../ui/pager.h"
#include "../ui/tui.h"
#include "parser.h"
#include "shell_exec.h"

#include <ctype.h>
#include <limits.h>
#include <readline/history.h>
#include <readline/readline.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

typedef struct {
    const char *name;
    const char *usage;
    const char *explanation;
    const char *example;
} CommandHelp;

static const CommandHelp commands[] = {
    {"init", "init [directory]", "Create a Rosetta project here or in a directory.", "rosetta init my-project"},
    {"add", "add <file>...", "Stage files so they can be saved in a snapshot.", "rosetta add notes.txt"},
    {"remove", "remove <file>...", "Stage removal of saved files.", "rosetta remove old-notes.txt"},
    {"commit", "commit -m <message> [--background]", "Save the staged changes as a snapshot.", "rosetta commit -m \"first draft\""},
    {"log", "log [--limit N]", "Show saved snapshots, newest first.", "rosetta log --limit 3"},
    {"tree", "tree [options]", "Show project files and their current status.", "rosetta tree --depth 2 --size"},
    {"status", "status [--memory]", "Show staged, changed, and new files, or memory use.", "rosetta status --memory"},
    {"find", "find [filters]", "Find files by size, age, or status.", "rosetta find --larger-than 10MB"},
    {"diff", "diff [file] [--staged]", "Show added and removed lines since the last save.", "rosetta diff notes.txt"},
    {"size", "size [--sort]", "Show disk space used by each snapshot.", "rosetta size --sort"},
    {"branch", "branch [name]", "List branches or create one at the current snapshot.", "rosetta branch feature"},
    {"checkout", "checkout <name>", "Switch to another branch.", "rosetta checkout main"},
    {"merge", "merge <name>", "Combine another branch into the current one.", "rosetta merge feature"},
    {"gc", "gc", "Remove saved objects that nothing references.", "rosetta gc"},
    {"login", "login <name>", "Set the author name used on new snapshots.", "rosetta login ada"},
    {"whoami", "whoami", "Show the author name used on new snapshots.", "rosetta whoami"},
    {"undo", "undo [--dry-run]", "Undo your last add, remove, or commit.", "rosetta undo --dry-run"},
    {"jobs", "jobs", "Show background commits in the order they will run.", "rosetta jobs"},
    {"theme", "theme [name|preview|list]", "Choose a color theme for labels and headings.", "rosetta theme forest"},
    {"doctor", "doctor", "Check the project for missing or damaged data.", "rosetta doctor"},
    {"bench", "bench", "Time snapshots at several file sizes.", "rosetta bench"},
    {"autosave", "autosave on|off|status [--every <duration>]", "Save a snapshot automatically when files change.", "rosetta autosave on --every 10m"},
    {"tui", "tui", "Open the three-panel terminal view.", "rosetta tui"},
    {"shell", "shell", "Start the interactive shell: run any command, pipes, redirection, && and ||.", "rosetta shell"},
};

static const CommandHelp *lookup_command(const char *name)
{
    for (size_t i = 0; i < sizeof(commands) / sizeof(commands[0]); ++i)
        if (strcmp(name, commands[i].name) == 0) return &commands[i];
    return NULL;
}

static void usage(FILE *stream)
{
    fprintf(stream, "Usage: rosetta <command> [arguments]\nUse 'rosetta help' to see commands and examples.\n");
}

static void help(void)
{
    puts("Rosetta saves and shows snapshots of your project.\n");
    for (size_t i = 0; i < sizeof(commands) / sizeof(commands[0]); ++i)
        printf("rosetta %s\n  %s\n  Example: %s\n", commands[i].usage, commands[i].explanation, commands[i].example);
    puts("Interactive mode: 'rosetta shell' opens a prompt where you can run any shell command, pipes, redirection, && and ||. Type Rosetta commands as 'rosetta <command>'. Use Ctrl-D or 'exit' to leave.");
}

static int help_command(const char *name)
{
    const CommandHelp *command = lookup_command(name);
    if (command == NULL) {
        fprintf(stderr, "I don't know a command called '%s'. Try 'rosetta help'.\n", name);
        return 2;
    }
    printf("rosetta %s\n  %s\n  Example: %s\n", command->usage, command->explanation, command->example);
    return 0;
}

static int ask_yes_no(const char *question)
{
    char *answer = readline(question);
    if (answer == NULL) return 0;
    int yes = answer[0] != '\0' && (tolower((unsigned char)answer[0]) == 'y');
    free(answer);
    return yes;
}

static int ask_line(const char *question, char *answer, size_t capacity)
{
    char *line = readline(question);
    if (line == NULL) return -1;
    size_t length = strlen(line);
    if (length >= capacity) length = capacity - 1;
    memcpy(answer, line, length);
    answer[length] = '\0';
    free(line);
    return 0;
}

static int open_repository(char root[PATH_MAX])
{
    if (rosetta_find_root(root, PATH_MAX) != 0) {
        fprintf(stderr, "No Rosetta repository found. Run 'rosetta init' first.\n");
        return -1;
    }
    if (rosetta_recover(root) != 0) {
        fprintf(stderr, "Could not recover an interrupted commit. Inspect .rosetta/journal.log before continuing.\n");
        return -1;
    }
    return 0;
}

static int do_init(const char *path)
{
    char current[PATH_MAX];
    const char *target = path != NULL ? path : getcwd(current, sizeof(current));
    if (target == NULL || rosetta_init(target) != 0) {
        fprintf(stderr, "Could not initialize repository. Check the directory and permissions.\n");
        return 1;
    }
    puts("Your project is ready to save versions.");
    return 0;
}

static int do_commit(const char *root, const char *message, int dry_run, int background, int interactive)
{
    int staged = rosetta_has_staged(root);
    if (staged < 0) {
        fprintf(stderr, "Could not read the staging area. Inspect .rosetta/index before continuing.\n");
        return 1;
    }
    if (staged == 0) {
        puts("Nothing is staged. Add a file with 'rosetta add <file>' first.");
        return 1;
    }
    char answer[ROSETTA_INTENT_ARGUMENT];
    if (message == NULL || message[0] == '\0') {
        if (!interactive) {
            fprintf(stderr, "Add a message with -m \"your note\". For example: rosetta commit -m \"first draft\"\n");
            return 2;
        }
        if (ask_line("What would you like the snapshot message to say? ", answer, sizeof(answer)) != 0 || answer[0] == '\0') {
            puts("No changes were made.");
            return 0;
        }
        message = answer;
    }
    if (background) {
        if (rosetta_commit_background(root, message) != 0) {
            fprintf(stderr, "Could not start the background commit.\n");
            return 1;
        }
        return 0;
    }
    if (dry_run) {
        if (rosetta_commit_preview(root, message) != 0) {
            fprintf(stderr, "Could not preview the commit. Stage at least one file first.\n");
            return 1;
        }
        return 0;
    }
    char id[65];
    if (rosetta_commit(root, message, id) != 0) {
        fprintf(stderr, "Could not create commit. Add files first and provide a message.\n");
        return 1;
    }
    puts("Your changes have been saved as a snapshot.");
    return 0;
}

static int parse_find_args(int argc, char **argv, RosettaFindOptions *options)
{
    memset(options, 0, sizeof(*options));
    for (int i = 1; i < argc; i += 2) {
        if (i + 1 >= argc) return -1;
        const char *flag = argv[i];
        const char *value = argv[i + 1];
        if (strcmp(flag, "--larger-than") == 0) {
            if (rosetta_parse_size(value, &options->larger_than) != 0) return -1;
            options->has_larger_than = 1;
        } else if (strcmp(flag, "--smaller-than") == 0) {
            if (rosetta_parse_size(value, &options->smaller_than) != 0) return -1;
            options->has_smaller_than = 1;
        } else if (strcmp(flag, "--modified-within") == 0) {
            if (rosetta_parse_age(value, time(NULL), &options->modified_after) != 0) return -1;
            options->has_modified_after = 1;
        } else if (strcmp(flag, "--status") == 0) {
            options->status = value;
        } else {
            return -1;
        }
    }
    return 0;
}

static int parse_tree_args(int argc, char **argv, RosettaTreeOptions *options, int *watch,
                           unsigned int *interval_ms)
{
    memset(options, 0, sizeof(*options));
    *watch = 0;
    *interval_ms = 250;
    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "--depth") == 0) {
            if (i + 1 >= argc) return -1;
            char *end;
            unsigned long depth = strtoul(argv[++i], &end, 10);
            if (*end != '\0' || depth > 128) return -1;
            options->depth = (unsigned int)depth;
            options->max_depth_set = 1;
        } else if (strncmp(argv[i], "--depth=", 8) == 0) {
            if (argv[i][8] == '\0') return -1;
            char *end;
            unsigned long depth = strtoul(argv[i] + 8, &end, 10);
            if (*end != '\0' || depth > 128) return -1;
            options->depth = (unsigned int)depth;
            options->max_depth_set = 1;
        } else if (strcmp(argv[i], "--size") == 0) options->show_size = 1;
        else if (strcmp(argv[i], "--status") == 0) options->status_only = 1;
        else if (strcmp(argv[i], "--json") == 0) options->json = 1;
        else if (strcmp(argv[i], "--watch") == 0) *watch = 1;
        else if (strcmp(argv[i], "--interval") == 0 && i + 1 < argc) {
            char *end;
            unsigned long value = strtoul(argv[++i], &end, 10);
            if (*end != '\0' || value < 50 || value > 60000) return -1;
            *interval_ms = (unsigned int)value;
        } else if (strncmp(argv[i], "--interval=", 11) == 0) {
            char *end;
            unsigned long value = strtoul(argv[i] + 11, &end, 10);
            if (*end != '\0' || value < 50 || value > 60000) return -1;
            *interval_ms = (unsigned int)value;
        } else return -1;
    }
    if (*watch && options->json) return -1;
    return 0;
}

static int parse_log_args(int argc, char **argv, size_t *limit, int *has_limit, int *graph)
{
    *limit = 0;
    *has_limit = 0;
    *graph = 0;
    for (int i = 1; i < argc; ++i) {
        if ((strcmp(argv[i], "--limit") == 0 || strcmp(argv[i], "-n") == 0) && i + 1 < argc) {
            char *end;
            unsigned long value = strtoul(argv[++i], &end, 10);
            if (*end != '\0' || value == 0) return -1;
            *limit = (size_t)value;
            *has_limit = 1;
        } else if (strcmp(argv[i], "--graph") == 0) {
            *graph = 1;
        } else {
            return -1;
        }
    }
    return 0;
}

/* Accepts seconds ("90"), or a duration such as "30s", "10m", "2h", "1d". */
static int parse_duration(const char *text, unsigned long *seconds)
{
    if (text == NULL || seconds == NULL || text[0] == '\0') return -1;
    char *end;
    unsigned long value = strtoul(text, &end, 10);
    if (end == text || value == 0) return -1;
    unsigned long multiplier = 1;
    if (*end == '\0') multiplier = 1;
    else if (strcmp(end, "s") == 0) multiplier = 1;
    else if (strcmp(end, "m") == 0) multiplier = 60;
    else if (strcmp(end, "h") == 0) multiplier = 60 * 60;
    else if (strcmp(end, "d") == 0) multiplier = 24 * 60 * 60;
    else return -1;
    if (value > 7UL * 24UL * 60UL * 60UL / multiplier) return -1;
    *seconds = value * multiplier;
    return 0;
}

static int parse_commit_args(int argc, char **argv, int *dry_run, int *background, const char **message)
{
    *dry_run = 0;
    *background = 0;
    *message = NULL;
    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "--dry-run") == 0) {
            *dry_run = 1;
        } else if (strcmp(argv[i], "--background") == 0) {
            *background = 1;
        } else if (strcmp(argv[i], "-m") == 0) {
            if (i + 1 >= argc) return -1;
            *message = argv[++i];
        } else {
            return -1;
        }
    }
    if (*dry_run && *background) return -1;
    return 0;
}

static int run_command(int argc, char **argv, int interactive);
static int interactive_shell(void);

static int do_log(const char *root, size_t limit, int has_limit, int graph)
{
    (void)rosetta_theme_init(root);
    RosettaPager pager;
    int paged = rosetta_pager_begin(&pager);
    int result = graph ? rosetta_log_graph(root, has_limit ? limit : 0)
                       : rosetta_log_limit(root, has_limit ? limit : 0);
    if (result != 0) {
        if (paged == 0) (void)rosetta_pager_end(&pager);
        fprintf(stderr, "Could not read commit history.\n");
        return 1;
    }
    if (graph) puts("The lines show how snapshots connect. Labels mark branches.");
    else puts("This is the history of your saved versions.");
    if (paged == 0) (void)rosetta_pager_end(&pager);
    return 0;
}

static int do_tree(const char *root, const RosettaTreeOptions *options, int announce)
{
    (void)rosetta_theme_init(root);
    RosettaPager pager;
    int paged = rosetta_pager_begin(&pager);
    int result = rosetta_tree_with_options(root, options);
    if (result == 0 && !options->json && announce && !options->status_only)
        puts("The labels show which files are saved, staged, changed, or new.");
    if (paged == 0) (void)rosetta_pager_end(&pager);
    return result == 0 ? 0 : 1;
}

static int do_theme(const char *root, const char *argument)
{
    return rosetta_theme_command(root, argument) == 0 ? 0 : 1;
}

static int do_autosave(const char *root, int argc, char **argv)
{
    if (argc < 2) {
        fprintf(stderr, "Use 'rosetta autosave on --every 10m', 'rosetta autosave off', or 'rosetta autosave status'.\n");
        return 2;
    }
    const char *action = argv[1];
    int start = 2;
    if (strcmp(action, "--every") == 0) {
        /* PRD form: `autosave --every 10m` turns auto-save on. */
        action = "on";
        start = 1;
    }
    if (strcmp(action, "status") == 0) {
        if (argc != 2) { usage(stderr); return 2; }
        return rosetta_autosave_status(root) == 0 ? 0 : 1;
    }
    if (strcmp(action, "off") == 0) {
        if (argc != 2) { usage(stderr); return 2; }
        if (rosetta_autosave_off(root) != 0) {
            fprintf(stderr, "Could not stop auto-save.\n");
            return 1;
        }
        return 0;
    }
    if (strcmp(action, "on") == 0) {
        unsigned long seconds = 600;
        for (int i = start; i < argc; ++i) {
            if (strcmp(argv[i], "--every") == 0 && i + 1 < argc) {
                if (parse_duration(argv[++i], &seconds) != 0) {
                    fprintf(stderr, "Use a duration like 30s, 10m, 2h, or 1d.\n");
                    return 2;
                }
            } else {
                usage(stderr);
                return 2;
            }
        }
        if (rosetta_autosave_on(root, seconds) != 0) {
            fprintf(stderr, "Could not start auto-save.\n");
            return 1;
        }
        return 0;
    }
    fprintf(stderr, "Unknown auto-save action '%s'. Use on, off, or status.\n", action);
    return 2;
}

static int do_find(const char *root, const RosettaFindOptions *options)
{
    RosettaPager pager;
    int paged = rosetta_pager_begin(&pager);
    int result = rosetta_find(root, options);
    if (paged == 0) (void)rosetta_pager_end(&pager);
    if (result != 0) {
        fprintf(stderr, "I couldn't apply those file filters. Use sizes like 10MB, ages like 7d, or a known status.\n");
        return 2;
    }
    return 0;
}

static int do_undo(int dry_run)
{
    char label[256];
    if (rosetta_undo_last(label, sizeof(label), dry_run) != 0) {
        puts("There is nothing to undo.");
        return 0;
    }
    if (dry_run) {
        printf("Would undo: %s. No changes were made.\n", label);
        return 0;
    }
    printf("Undid: %s.\nYour project is back to how it was before that.\n", label);
    return 0;
}

static int do_jobs(const char *root)
{
    RosettaPager pager;
    int paged = rosetta_pager_begin(&pager);
    int result = rosetta_jobs_list(root);
    if (paged == 0) (void)rosetta_pager_end(&pager);
    if (result != 0) {
        fprintf(stderr, "Could not read the background job list.\n");
        return 1;
    }
    return 0;
}

static int do_diff(const char *root, const char *path, int staged)
{
    RosettaPager pager;
    int paged = rosetta_pager_begin(&pager);
    int result = rosetta_diff(root, path, staged);
    if (paged == 0) (void)rosetta_pager_end(&pager);
    if (result != 0) {
        fprintf(stderr, "Could not compare that file. Check that it is tracked and the path is inside the project.\n");
        return 1;
    }
    return 0;
}

static int do_size(const char *root, int sort)
{
    RosettaPager pager;
    int paged = rosetta_pager_begin(&pager);
    int result = rosetta_size(root, sort);
    if (paged == 0) (void)rosetta_pager_end(&pager);
    if (result != 0) {
        fprintf(stderr, "Could not measure snapshot sizes.\n");
        return 1;
    }
    return 0;
}

static int do_memory(const char *root)
{
    if (rosetta_memory_report(root) != 0) {
        fprintf(stderr, "Could not read the memory report.\n");
        return 1;
    }
    return 0;
}

static int explain_unavailable(const char *command, const char *phase, int interactive)
{
    if (strcmp(command, "theme") == 0 && interactive) {
        if (!ask_yes_no("Do you want to change the color theme? [y/N] ")) {
            puts("No changes made.");
            return 0;
        }
    }
    printf("That feature is planned for %s and is not available yet. No changes were made.\n", phase);
    return 0;
}

static int execute_intent(const RosettaIntent *intent, int interactive)
{
    if (intent->command == NULL) return 2;
    if (strcmp(intent->command, "init") == 0)
        return do_init(intent->has_argument ? intent->argument : NULL);
    if (strcmp(intent->command, "help") == 0) { help(); return 0; }
    if (strcmp(intent->command, "delete-everything") == 0) {
        puts("I won't delete everything. That is too risky. Use 'remove <file>' on one file at a time, and try a dry run first.");
        return 0;
    }
    if (intent->unavailable_phase != NULL)
        return explain_unavailable(intent->command, intent->unavailable_phase, interactive);

    /*
     * Fuzzy matching returns only a command name, so a near-miss synonym for a
     * later phase ("make it preti" -> "theme") loses its phase on the way here.
     * Recover it from the name rather than falling through to a silent exit.
     */
    const char *reserved = rosetta_reserved_phase(intent->command);
    if (reserved != NULL) return explain_unavailable(intent->command, reserved, interactive);

    char root[PATH_MAX];
    if (open_repository(root) != 0) return 1;

    if (strcmp(intent->command, "commit") == 0)
        return do_commit(root, intent->has_argument ? intent->argument : NULL, 0, 0, interactive);
    if (strcmp(intent->command, "log") == 0)
        return do_log(root, intent->limit, intent->has_limit, 0);
    if (strcmp(intent->command, "tree") == 0 || strcmp(intent->command, "status") == 0) {
        RosettaTreeOptions options = {0};
        options.depth = intent->depth;
        options.max_depth_set = intent->has_depth;
        options.show_size = intent->show_size;
        options.status_only = strcmp(intent->command, "status") == 0;
        return do_tree(root, &options, 0);
    }
    if (strcmp(intent->command, "find") == 0)
        return do_find(root, &intent->find);
    if (strcmp(intent->command, "undo") == 0) return do_undo(0);
    if (strcmp(intent->command, "jobs") == 0) return do_jobs(root);
    if (strcmp(intent->command, "diff") == 0) return do_diff(root, NULL, 0);
    if (strcmp(intent->command, "size") == 0) return do_size(root, 0);
    if (strcmp(intent->command, "status-memory") == 0) return do_memory(root);
    if (strcmp(intent->command, "branch") == 0) return rosetta_branch(root, NULL) == 0 ? 0 : 1;
    if (strcmp(intent->command, "gc") == 0) return rosetta_gc(root) == 0 ? 0 : 1;
    if (strcmp(intent->command, "whoami") == 0) return rosetta_whoami(root) == 0 ? 0 : 1;
    if (strcmp(intent->command, "checkout") == 0)
        return rosetta_checkout(root, intent->has_argument ? intent->argument : "") == 0 ? 0 : 1;
    if (strcmp(intent->command, "merge") == 0)
        return rosetta_merge(root, intent->has_argument ? intent->argument : "") == 0 ? 0 : 1;
    if (strcmp(intent->command, "login") == 0)
        return rosetta_login(root, intent->has_argument ? intent->argument : "") == 0 ? 0 : 1;
    if (strcmp(intent->command, "theme") == 0)
        return do_theme(root, intent->has_argument ? intent->argument : NULL);
    if (strcmp(intent->command, "doctor") == 0) return rosetta_doctor(root) == 0 ? 0 : 1;
    if (strcmp(intent->command, "autosave-on") == 0)
        return rosetta_autosave_on(root, 600) == 0 ? 0 : 1;
    if (strcmp(intent->command, "autosave-off") == 0)
        return rosetta_autosave_off(root) == 0 ? 0 : 1;
    return 2;
}

static int join_arguments(int argc, char **argv, char *line, size_t capacity)
{
    size_t used = 0;
    for (int i = 0; i < argc; ++i) {
        size_t length = strlen(argv[i]);
        if (used + length + 2 > capacity) return -1;
        if (i > 0) line[used++] = ' ';
        memcpy(line + used, argv[i], length);
        used += length;
    }
    line[used] = '\0';
    return 0;
}

static int guided_mode(const char *line, int interactive)
{
    if (!interactive) {
        fprintf(stderr, "I couldn't match that command. Try 'rosetta help' for examples.\n");
        return 2;
    }
    char lower[1024];
    size_t length = strlen(line);
    if (length >= sizeof(lower)) length = sizeof(lower) - 1;
    for (size_t i = 0; i < length; ++i) lower[i] = (char)tolower((unsigned char)line[i]);
    lower[length] = '\0';
    if (strstr(lower, "delete") != NULL || strstr(lower, "erase") != NULL || strstr(lower, "wipe") != NULL) {
        puts("I won't delete everything. That is too risky. Use 'remove <file>' on one file at a time, and try a dry run first.");
        return 0;
    }
    if (strstr(lower, "pretty") != NULL || strstr(lower, "color") != NULL || strstr(lower, "theme") != NULL) {
        if (ask_yes_no("Do you want to change the color theme? [y/N] "))
            puts("Themes arrive in Phase 5. No changes were made.");
        else
            puts("No changes made.");
        return 0;
    }
    RosettaIntent intent;
    if (ask_yes_no("Do you want to save your work? [y/N] ")) {
        memset(&intent, 0, sizeof(intent));
        intent.command = "commit";
        return execute_intent(&intent, 1);
    }
    if (ask_yes_no("Do you want to see your history? [y/N] ")) {
        memset(&intent, 0, sizeof(intent));
        intent.command = "log";
        return execute_intent(&intent, 1);
    }
    if (ask_yes_no("Do you want to see the project tree? [y/N] ")) {
        memset(&intent, 0, sizeof(intent));
        intent.command = "tree";
        return execute_intent(&intent, 1);
    }
    puts("No problem. Type 'help' to see the available commands.");
    return 0;
}

/*
 * A command that belongs to a later phase. Returns -1 when the name is not
 * reserved, so callers can fall through to the fuzzy/guided paths.
 */
static int run_reserved(const char *name, int interactive)
{
    const char *phase = rosetta_reserved_phase(name);
    if (phase == NULL) return -1;
    RosettaIntent intent;
    memset(&intent, 0, sizeof(intent));
    intent.command = name;
    intent.unavailable_phase = phase;
    return execute_intent(&intent, interactive);
}

static int handle_unknown(int argc, char **argv, int interactive)
{
    char line[4096];
    if (join_arguments(argc, argv, line, sizeof(line)) != 0) {
        fprintf(stderr, "That input is too long. Try 'rosetta help'.\n");
        return 2;
    }
    RosettaIntent intent;
    if (rosetta_parse_plain_english(line, &intent)) return execute_intent(&intent, interactive);

    if (strlen(argv[0]) >= 2) {
        const char *corrected = rosetta_fuzzy_command_name(argv[0]);
        if (corrected != NULL) {
            char question[128];
            snprintf(question, sizeof(question), "Did you mean '%s'? [y/N] ", corrected);
            if (interactive && !ask_yes_no(question)) return 0;
            if (!interactive) printf("I think you meant '%s'. Running it.\n", corrected);
            argv[0] = (char *)corrected;
            return run_command(argc, argv, interactive);
        }
    }

    const char *phrase = rosetta_fuzzy_phrase(line);
    if (phrase != NULL) {
        memset(&intent, 0, sizeof(intent));
        intent.command = phrase;
        return execute_intent(&intent, interactive);
    }
    return guided_mode(line, interactive);
}

static int run_command(int argc, char **argv, int interactive)
{
    if (argc == 0) return 0;
    if (strcmp(argv[0], "help") == 0 || strcmp(argv[0], "--help") == 0) {
        if (argc > 2) { usage(stderr); return 2; }
        return argc == 2 ? help_command(argv[1]) : (help(), 0);
    }
    if (strcmp(argv[0], "exit") == 0 || strcmp(argv[0], "quit") == 0) return -2;
    if (strcmp(argv[0], "init") == 0) {
        if (argc > 2) { usage(stderr); return 2; }
        if (argc == 2 && argv[1][0] == '-') { usage(stderr); return 2; }
        return do_init(argc == 2 ? argv[1] : NULL);
    }
    if (lookup_command(argv[0]) == NULL) {
        int reserved = run_reserved(argv[0], interactive);
        if (reserved >= 0) return reserved;
        return handle_unknown(argc, argv, interactive);
    }

    if (strcmp(argv[0], "bench") == 0) {
        if (argc != 1) { usage(stderr); return 2; }
        return rosetta_bench();
    }
    if (strcmp(argv[0], "shell") == 0) {
        if (argc != 1) { usage(stderr); return 2; }
        return interactive_shell();
    }
    if (strcmp(argv[0], "doctor") == 0) {
        if (argc != 1) { usage(stderr); return 2; }
        char root[PATH_MAX];
        if (rosetta_find_root(root, sizeof(root)) != 0) {
            fprintf(stderr, "No Rosetta repository found. Run 'rosetta init' first.\n");
            return 1;
        }
        return rosetta_doctor(root) == 0 ? 0 : 1;
    }

    char root[PATH_MAX];
    if (open_repository(root) != 0) return 1;

    if (strcmp(argv[0], "theme") == 0) {
        if (argc > 2) { usage(stderr); return 2; }
        return do_theme(root, argc == 2 ? argv[1] : NULL);
    }
    if (strcmp(argv[0], "autosave") == 0) return do_autosave(root, argc, argv);
    if (strcmp(argv[0], "tui") == 0) {
        if (argc != 1) { usage(stderr); return 2; }
        return rosetta_tui(root) == 0 ? 0 : 1;
    }

    if (strcmp(argv[0], "add") == 0) {
        if (argc < 2 || rosetta_add_many(root, (const char *const *)&argv[1], (size_t)(argc - 1)) != 0) {
            fprintf(stderr, "Could not stage the requested files. Use regular files inside the repository, without '..'.\n");
            return 1;
        }
        puts("Your files are ready to be saved in a snapshot.");
        return 0;
    }
    if (strcmp(argv[0], "remove") == 0) {
        if (argc < 2) { usage(stderr); return 2; }
        for (int i = 1; i < argc; ++i) {
            if (rosetta_remove(root, argv[i]) != 0) {
                fprintf(stderr, "Could not stage removal of '%s'. Use a path that is staged or committed.\n", argv[i]);
                return 1;
            }
        }
        puts("Those files are marked for removal from the next snapshot.");
        return 0;
    }
    if (strcmp(argv[0], "commit") == 0) {
        int dry_run, background;
        const char *message;
        if (parse_commit_args(argc, argv, &dry_run, &background, &message) != 0) {
            if (!interactive) { usage(stderr); return 2; }
            for (int i = 1; i < argc; ++i)
                if (argv[i][0] == '-') { usage(stderr); return 2; }
            message = NULL;
            dry_run = 0;
            background = 0;
        }
        return do_commit(root, message, dry_run, background, interactive);
    }
    if (strcmp(argv[0], "log") == 0) {
        size_t limit;
        int has_limit, graph;
        if (parse_log_args(argc, argv, &limit, &has_limit, &graph) != 0) { usage(stderr); return 2; }
        return do_log(root, limit, has_limit, graph);
    }
    if (strcmp(argv[0], "tree") == 0) {
        RosettaTreeOptions options;
        int watch;
        unsigned int interval_ms;
        if (parse_tree_args(argc, argv, &options, &watch, &interval_ms) != 0) { usage(stderr); return 2; }
        if (watch) return rosetta_tree_watch(root, &options, interval_ms) == 0 ? 0 : 1;
        return do_tree(root, &options, 1);
    }
    if (strcmp(argv[0], "status") == 0) {
        if (argc == 2 && strcmp(argv[1], "--memory") == 0) return do_memory(root);
        if (argc != 1) { usage(stderr); return 2; }
        RosettaTreeOptions options = {0};
        options.status_only = 1;
        return do_tree(root, &options, 0);
    }
    if (strcmp(argv[0], "diff") == 0) {
        const char *path = NULL;
        int staged = 0;
        for (int i = 1; i < argc; ++i) {
            if (strcmp(argv[i], "--staged") == 0) staged = 1;
            else if (path == NULL) path = argv[i];
            else { usage(stderr); return 2; }
        }
        return do_diff(root, path, staged);
    }
    if (strcmp(argv[0], "size") == 0) {
        int sort = 0;
        for (int i = 1; i < argc; ++i) {
            if (strcmp(argv[i], "--sort") == 0) sort = 1;
            else { usage(stderr); return 2; }
        }
        return do_size(root, sort);
    }
    if (strcmp(argv[0], "branch") == 0) {
        if (argc > 2) { usage(stderr); return 2; }
        return rosetta_branch(root, argc == 2 ? argv[1] : NULL) == 0 ? 0 : 1;
    }
    if (strcmp(argv[0], "checkout") == 0 || strcmp(argv[0], "merge") == 0) {
        if (argc != 2) { usage(stderr); return 2; }
        int result = strcmp(argv[0], "checkout") == 0 ? rosetta_checkout(root, argv[1])
                                                      : rosetta_merge(root, argv[1]);
        return result == 0 ? 0 : 1;
    }
    if (strcmp(argv[0], "gc") == 0) {
        if (argc != 1) { usage(stderr); return 2; }
        return rosetta_gc(root) == 0 ? 0 : 1;
    }
    if (strcmp(argv[0], "login") == 0) {
        if (argc != 2) { usage(stderr); return 2; }
        return rosetta_login(root, argv[1]) == 0 ? 0 : 1;
    }
    if (strcmp(argv[0], "whoami") == 0) {
        if (argc != 1) { usage(stderr); return 2; }
        return rosetta_whoami(root) == 0 ? 0 : 1;
    }
    if (strcmp(argv[0], "find") == 0) {
        RosettaFindOptions options;
        if (parse_find_args(argc, argv, &options) != 0) {
            fprintf(stderr, "I couldn't understand those file filters. Try 'rosetta help'.\n");
            return 2;
        }
        return do_find(root, &options);
    }
    if (strcmp(argv[0], "undo") == 0) {
        if (argc == 1) return do_undo(0);
        if (argc == 2 && strcmp(argv[1], "--dry-run") == 0) return do_undo(1);
        usage(stderr);
        return 2;
    }
    if (strcmp(argv[0], "jobs") == 0) {
        if (argc != 1) { usage(stderr); return 2; }
        return do_jobs(root);
    }
    return 2;
}

static const char *const commit_options[] = {"-m", "--dry-run", "--background", NULL};
static const char *const log_options[] = {"--limit", "-n", "--graph", NULL};
static const char *const tree_options[] = {"--depth", "--size", "--status", "--json", "--watch", "--interval", NULL};
static const char *const find_options[] = {"--larger-than", "--smaller-than", "--modified-within", "--status", NULL};
static const char *const diff_options[] = {"--staged", NULL};
static const char *const size_options[] = {"--sort", NULL};
static const char *const status_options[] = {"--memory", NULL};
static const char *const autosave_options[] = {"--every", NULL};
static const char *const *active_options;

static const char *const *options_for(const char *command)
{
    if (strcmp(command, "commit") == 0) return commit_options;
    if (strcmp(command, "log") == 0) return log_options;
    if (strcmp(command, "tree") == 0) return tree_options;
    if (strcmp(command, "find") == 0) return find_options;
    if (strcmp(command, "diff") == 0) return diff_options;
    if (strcmp(command, "size") == 0) return size_options;
    if (strcmp(command, "status") == 0) return status_options;
    if (strcmp(command, "autosave") == 0) return autosave_options;
    return NULL;
}

static char *command_generator(const char *text, int state)
{
    static size_t index;
    if (!state) index = 0;
    while (index < sizeof(commands) / sizeof(commands[0])) {
        const char *name = commands[index++].name;
        if (strncmp(name, text, strlen(text)) == 0) return strdup(name);
    }
    return NULL;
}

static char *option_generator(const char *text, int state)
{
    static size_t index;
    if (!state) index = 0;
    while (active_options != NULL && active_options[index] != NULL) {
        const char *option = active_options[index++];
        if (strncmp(option, text, strlen(text)) == 0) return strdup(option);
    }
    return NULL;
}

static char **command_completion(const char *text, int start, int end)
{
    (void)end;
    if (start == 0) return rl_completion_matches(text, command_generator);

    char first[64];
    size_t used = 0;
    const char *cursor = rl_line_buffer;
    while (*cursor != '\0' && !isspace((unsigned char)*cursor) && used + 1 < sizeof(first)) first[used++] = *cursor++;
    first[used] = '\0';
    active_options = options_for(first);
    if (text[0] == '-' && active_options != NULL) return rl_completion_matches(text, option_generator);
    return rl_completion_matches(text, rl_filename_completion_function);
}

static void history_path(char *path, size_t capacity)
{
    char root[PATH_MAX];
    int written;
    if (rosetta_find_root(root, sizeof(root)) == 0) {
        written = snprintf(path, capacity, "%s/.rosetta/history", root);
    } else {
        const char *home = getenv("HOME");
        written = snprintf(path, capacity, "%s/.rosetta_history", home != NULL ? home : ".");
    }
    if (written < 0 || (size_t)written >= capacity) path[0] = '\0';
}

static void load_history(void)
{
    stifle_history(1000);
    char path[PATH_MAX];
    history_path(path, sizeof(path));
    (void)read_history(path);
}

static void save_history(void)
{
    char path[PATH_MAX];
    history_path(path, sizeof(path));
    (void)write_history(path);
    (void)history_truncate_file(path, 1000);
}

static int shell_run_rosetta(int argc, char **argv)
{
    return run_command(argc, argv, 1);
}

static int shell_is_rosetta_command(const char *word)
{
    return lookup_command(word) != NULL || strcmp(word, "help") == 0;
}

/* "rosetta (project:branch)> " inside a repository, "rosetta> " elsewhere. */
static void build_prompt(char *prompt, size_t capacity)
{
    char root[PATH_MAX];
    if (rosetta_find_root(root, sizeof(root)) != 0) {
        snprintf(prompt, capacity, "rosetta> ");
        return;
    }
    const char *slash = strrchr(root, '/');
    const char *project = (slash != NULL && slash[1] != '\0') ? slash + 1 : root;
    char branch[64] = "main";
    char path[PATH_MAX];
    if (snprintf(path, sizeof(path), "%s/.rosetta/refs/current", root) < (int)sizeof(path)) {
        FILE *file = fopen(path, "r");
        if (file != NULL) {
            if (fgets(branch, sizeof(branch), file) != NULL) branch[strcspn(branch, "\r\n")] = '\0';
            (void)fclose(file);
            if (branch[0] == '\0') snprintf(branch, sizeof(branch), "main");
        }
    }
    snprintf(prompt, capacity, "rosetta (%.100s:%.60s)> ", project, branch);
}

static int interactive_shell(void)
{
    /*
     * Inside the shell the terminal is shared with readline. A pager would
     * steal the next typed line as a key press, so keep output on the
     * scrollback here; standalone commands still page.
     */
    (void)setenv("ROSETTA_NO_PAGER", "1", 0);
    rl_catch_signals = 0;
    rosetta_shell_install_signals();
    rl_attempted_completion_function = command_completion;
    load_history();

    const RosettaShellHooks hooks = {shell_run_rosetta, shell_is_rosetta_command};
    int status = 0;
    for (;;) {
        rosetta_shell_reap_children();
        char prompt[PATH_MAX + 128];
        build_prompt(prompt, sizeof(prompt));
        char *line = readline(prompt);
        if (line == NULL) {
            if (isatty(STDIN_FILENO)) putchar('\n');
            break;
        }
        if (*line != '\0') add_history(line);
        int want_exit = 0;
        status = rosetta_shell_run(line, &hooks, status, &want_exit);
        free(line);
        if (want_exit) break;
    }
    save_history();
    return status;
}

int main(int argc, char **argv)
{
    if (argc == 1) {
        if (isatty(STDIN_FILENO)) return interactive_shell();
        usage(stderr);
        return 2;
    }
    return run_command(argc - 1, &argv[1], isatty(STDIN_FILENO));
}
