#define _POSIX_C_SOURCE 200809L

#include "shell.h"
#include "../core/repository.h"
#include "../core/theme.h"
#include "../ui/banner.h"

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <readline/history.h>
#include <readline/readline.h>
#include <setjmp.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

typedef struct {
    char **argv;
    int argc;
    int cap;
    char *in_file;
    char *out_file;
    int out_append;
    char *err_file;
    int err_append;
    char *raw;
} ShellStage;

typedef struct {
    ShellStage *stages;
    size_t count;
    size_t cap;
} ShellPipeline;

static sigjmp_buf prompt_jmp;
static volatile sig_atomic_t in_readline;
static volatile sig_atomic_t sigint_seen;

static void shell_sigint_handler(int sig)
{
    (void)sig;
    sigint_seen = 1;
    if (in_readline) {
        in_readline = 0;
        siglongjmp(prompt_jmp, 1);
    }
}

void rosetta_shell_prompt(char *buffer, size_t capacity)
{
    if (buffer == NULL || capacity == 0) return;
    const char *hdr = rosetta_theme_label(ROSETTA_LABEL_HEADER);
    const char *ctx = rosetta_theme_label(ROSETTA_LABEL_COMMITTED);
    const char *bold = rosetta_theme_bold();
    const char *rst = rosetta_theme_reset();
    int use_color = isatty(STDIN_FILENO) && hdr[0] != '\0';

    char root[PATH_MAX];
    if (rosetta_find_root(root, sizeof(root)) != 0) {
        if (use_color)
            snprintf(buffer, capacity, "\001%s%s\002rosetta\001%s\002> ", bold, hdr, rst);
        else
            snprintf(buffer, capacity, "rosetta> ");
        return;
    }
    const char *slash = strrchr(root, '/');
    const char *project = (slash != NULL && slash[1] != '\0') ? slash + 1 : root;
    char branch[128] = "main";
    if (rosetta_current_branch(root, branch, sizeof(branch)) != 0)
        snprintf(branch, sizeof(branch), "main");
    if (use_color) {
        snprintf(buffer, capacity, "\001%s%s\002rosetta\001%s\002 (\001%s\002%s:%s\001%s\002)> ",
                 bold, hdr, rst, ctx, project, branch, rst);
    } else {
        snprintf(buffer, capacity, "rosetta (%s:%s)> ", project, branch);
    }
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
    if (path[0] != '\0') (void)read_history(path);
}

static void save_history(void)
{
    char path[PATH_MAX];
    history_path(path, sizeof(path));
    if (path[0] != '\0') {
        (void)write_history(path);
        (void)history_truncate_file(path, 1000);
    }
}

static void stage_free(ShellStage *stage)
{
    for (int i = 0; i < stage->argc; ++i) free(stage->argv[i]);
    free(stage->argv);
    free(stage->in_file);
    free(stage->out_file);
    free(stage->err_file);
    free(stage->raw);
    memset(stage, 0, sizeof(*stage));
}

static void pipeline_free(ShellPipeline *pipeline)
{
    for (size_t i = 0; i < pipeline->count; ++i) stage_free(&pipeline->stages[i]);
    free(pipeline->stages);
    memset(pipeline, 0, sizeof(*pipeline));
}

static int stage_push_arg(ShellStage *stage, const char *arg)
{
    if (stage->argc + 2 > stage->cap) {
        int next = stage->cap == 0 ? 8 : stage->cap * 2;
        char **grown = realloc(stage->argv, (size_t)next * sizeof(*grown));
        if (grown == NULL) return -1;
        stage->argv = grown;
        stage->cap = next;
    }
    char *copy = strdup(arg);
    if (copy == NULL) return -1;
    stage->argv[stage->argc++] = copy;
    stage->argv[stage->argc] = NULL;
    return 0;
}

static int pipeline_push_stage(ShellPipeline *pipeline, ShellStage **out)
{
    if (pipeline->count == pipeline->cap) {
        size_t next = pipeline->cap == 0 ? 4 : pipeline->cap * 2;
        ShellStage *grown = realloc(pipeline->stages, next * sizeof(*grown));
        if (grown == NULL) return -1;
        pipeline->stages = grown;
        pipeline->cap = next;
    }
    ShellStage *stage = &pipeline->stages[pipeline->count++];
    memset(stage, 0, sizeof(*stage));
    *out = stage;
    return 0;
}

typedef enum {
    TOK_EOF = 0,
    TOK_WORD,
    TOK_PIPE,
    TOK_AND,
    TOK_OR,
    TOK_SEMI,
    TOK_LT,
    TOK_GT,
    TOK_GTGT,
    TOK_ERR_GT,
    TOK_ERR_GTGT,
    TOK_ERROR
} TokenKind;

static TokenKind next_token(const char **cursor, char **word_out)
{
    const char *p = *cursor;
    *word_out = NULL;
    while (*p != '\0' && isspace((unsigned char)*p)) p++;
    if (*p == '\0') { *cursor = p; return TOK_EOF; }
    if (p[0] == '|' && p[1] == '|') { *cursor = p + 2; return TOK_OR; }
    if (*p == '|') { *cursor = p + 1; return TOK_PIPE; }
    if (p[0] == '&' && p[1] == '&') { *cursor = p + 2; return TOK_AND; }
    if (*p == ';') { *cursor = p + 1; return TOK_SEMI; }
    if (*p == '<') { *cursor = p + 1; return TOK_LT; }
    if (*p == '>') {
        if (p[1] == '>') { *cursor = p + 2; return TOK_GTGT; }
        *cursor = p + 1;
        return TOK_GT;
    }
    if (p[0] == '2' && p[1] == '>') {
        if (p[2] == '>') { *cursor = p + 3; return TOK_ERR_GTGT; }
        *cursor = p + 2;
        return TOK_ERR_GT;
    }

    size_t cap = 64, len = 0;
    char *buf = malloc(cap);
    if (buf == NULL) return TOK_ERROR;
    char quote = '\0';
    while (*p != '\0') {
        if (quote == '\0' && (isspace((unsigned char)*p) || *p == '|' || *p == ';' ||
                              *p == '<' || *p == '>' ||
                              (p[0] == '&' && p[1] == '&') ||
                              (p[0] == '2' && p[1] == '>' && len == 0)))
            break;
        if (*p == '\'' || *p == '"') {
            if (quote == '\0') { quote = *p++; continue; }
            if (quote == *p) { quote = '\0'; p++; continue; }
        }
        if (*p == '\\' && quote != '\'' && p[1] != '\0') p++;
        if (len + 2 > cap) {
            cap *= 2;
            char *grown = realloc(buf, cap);
            if (grown == NULL) { free(buf); return TOK_ERROR; }
            buf = grown;
        }
        buf[len++] = *p++;
    }
    if (quote != '\0') {
        free(buf);
        fprintf(stderr, "Unclosed quote in command.\n");
        return TOK_ERROR;
    }
    buf[len] = '\0';
    *cursor = p;
    *word_out = buf;
    return TOK_WORD;
}

static int parse_pipeline(const char **cursor_in, ShellPipeline *pipeline, TokenKind *sep_out)
{
    memset(pipeline, 0, sizeof(*pipeline));
    *sep_out = TOK_EOF;
    const char *cursor = *cursor_in;
    ShellStage *stage = NULL;
    const char *stage_start = cursor;
    if (pipeline_push_stage(pipeline, &stage) != 0) return -1;

    for (;;) {
        char *word = NULL;
        TokenKind kind = next_token(&cursor, &word);
        if (kind == TOK_ERROR) { pipeline_free(pipeline); *cursor_in = cursor; return -1; }
        if (kind == TOK_EOF || kind == TOK_AND || kind == TOK_OR || kind == TOK_SEMI) {
            size_t sep_len = (kind == TOK_AND || kind == TOK_OR) ? 2 : (kind == TOK_SEMI ? 1 : 0);
            if (stage->argc == 0) {
                if (kind == TOK_EOF && pipeline->count == 1 && stage->in_file == NULL &&
                    stage->out_file == NULL && stage->err_file == NULL) {
                    pipeline_free(pipeline);
                    *cursor_in = cursor;
                    *sep_out = kind;
                    return 1; /* Blank segment. */
                }
                fprintf(stderr, "Syntax error: expected a command.\n");
                pipeline_free(pipeline);
                *cursor_in = cursor;
                return -1;
            }
            size_t raw_len = (size_t)((cursor - sep_len) - stage_start);
            stage->raw = malloc(raw_len + 1);
            if (stage->raw != NULL) {
                memcpy(stage->raw, stage_start, raw_len);
                stage->raw[raw_len] = '\0';
            }
            *cursor_in = cursor;
            *sep_out = kind;
            break;
        }
        if (kind == TOK_PIPE) {
            if (stage->argc == 0) {
                fprintf(stderr, "Syntax error near '|'.\n");
                pipeline_free(pipeline);
                return -1;
            }
            size_t raw_len = (size_t)((cursor - 1) - stage_start);
            stage->raw = malloc(raw_len + 1);
            if (stage->raw != NULL) {
                memcpy(stage->raw, stage_start, raw_len);
                stage->raw[raw_len] = '\0';
            }
            stage_start = cursor;
            if (pipeline_push_stage(pipeline, &stage) != 0) {
                pipeline_free(pipeline);
                return -1;
            }
            continue;
        }
        if (kind == TOK_WORD) {
            if (stage_push_arg(stage, word) != 0) {
                free(word);
                pipeline_free(pipeline);
                return -1;
            }
            free(word);
            continue;
        }
        /* Redirection operator: expect a filename word next. */
        char *target = NULL;
        TokenKind next = next_token(&cursor, &target);
        if (next != TOK_WORD || target == NULL) {
            free(target);
            fprintf(stderr, "Syntax error: expected a file name after redirection.\n");
            pipeline_free(pipeline);
            return -1;
        }
        if (kind == TOK_LT) {
            free(stage->in_file);
            stage->in_file = target;
        } else if (kind == TOK_GT || kind == TOK_GTGT) {
            free(stage->out_file);
            stage->out_file = target;
            stage->out_append = (kind == TOK_GTGT);
        } else {
            free(stage->err_file);
            stage->err_file = target;
            stage->err_append = (kind == TOK_ERR_GTGT);
        }
    }
    return 0;
}

static int is_builtin(const char *name)
{
    return strcmp(name, "cd") == 0 || strcmp(name, "pwd") == 0 ||
           strcmp(name, "exit") == 0 || strcmp(name, "quit") == 0;
}

static int run_builtin(int argc, char **argv, int last_status, int *should_exit, int *exit_code)
{
    if (strcmp(argv[0], "exit") == 0 || strcmp(argv[0], "quit") == 0) {
        if (argc > 2) {
            fprintf(stderr, "%s: too many arguments\n", argv[0]);
            return 1;
        }
        if (argc == 2) {
            char *end;
            errno = 0;
            long value = strtol(argv[1], &end, 10);
            if (errno != 0 || argv[1][0] == '\0' || *end != '\0') {
                fprintf(stderr, "%s: '%s' is not a valid exit code\n", argv[0], argv[1]);
                *exit_code = 2;
                *should_exit = 1;
                return 2;
            }
            *exit_code = (int)(value & 0xff);
        } else {
            *exit_code = last_status;
        }
        *should_exit = 1;
        return *exit_code;
    }
    if (strcmp(argv[0], "cd") == 0) {
        const char *target = argc > 1 ? argv[1] : getenv("HOME");
        if (argc > 2) { fprintf(stderr, "cd: too many arguments\n"); return 1; }
        if (target == NULL || chdir(target) != 0) {
            fprintf(stderr, "cd: cannot change to '%s'\n", target != NULL ? target : "");
            return 1;
        }
        return 0;
    }
    if (strcmp(argv[0], "pwd") == 0) {
        char current[PATH_MAX];
        if (argc != 1) { fprintf(stderr, "pwd: no arguments expected\n"); return 1; }
        if (getcwd(current, sizeof(current)) == NULL) {
            fprintf(stderr, "pwd: cannot read the current directory\n");
            return 1;
        }
        puts(current);
        return 0;
    }
    return 1;
}

static int apply_redirections(const ShellStage *stage)
{
    if (stage->in_file != NULL) {
        int fd = open(stage->in_file, O_RDONLY);
        if (fd < 0) { fprintf(stderr, "Cannot open '%s' for reading: %s\n", stage->in_file, strerror(errno)); return -1; }
        if (dup2(fd, STDIN_FILENO) < 0) { (void)close(fd); return -1; }
        (void)close(fd);
    }
    if (stage->out_file != NULL) {
        int flags = O_WRONLY | O_CREAT | (stage->out_append ? O_APPEND : O_TRUNC);
        int fd = open(stage->out_file, flags, 0666);
        if (fd < 0) { fprintf(stderr, "Cannot open '%s' for writing: %s\n", stage->out_file, strerror(errno)); return -1; }
        if (dup2(fd, STDOUT_FILENO) < 0) { (void)close(fd); return -1; }
        (void)close(fd);
    }
    if (stage->err_file != NULL) {
        int flags = O_WRONLY | O_CREAT | (stage->err_append ? O_APPEND : O_TRUNC);
        int fd = open(stage->err_file, flags, 0666);
        if (fd < 0) { fprintf(stderr, "Cannot open '%s' for errors: %s\n", stage->err_file, strerror(errno)); return -1; }
        if (dup2(fd, STDERR_FILENO) < 0) { (void)close(fd); return -1; }
        (void)close(fd);
    }
    return 0;
}

static void strip_rosetta_prefix(ShellStage *stage, int *argc_out, char ***argv_out, const char **raw_out)
{
    if (stage->argc >= 2 && strcmp(stage->argv[0], "rosetta") == 0) {
        *argc_out = stage->argc - 1;
        *argv_out = &stage->argv[1];
        const char *p = stage->raw != NULL ? stage->raw : "";
        while (*p != '\0' && isspace((unsigned char)*p)) p++;
        if (strncmp(p, "rosetta", 7) == 0 && (p[7] == '\0' || isspace((unsigned char)p[7]))) {
            p += 7;
            while (*p != '\0' && isspace((unsigned char)*p)) p++;
        }
        *raw_out = p;
        return;
    }
    *argc_out = stage->argc;
    *argv_out = stage->argv;
    *raw_out = stage->raw != NULL ? stage->raw : "";
}

static int stage_is_rosetta(const ShellStage *stage, const char *arg0)
{
    if (stage->argc >= 2 && strcmp(stage->argv[0], "rosetta") == 0) return 1;
    if (strcmp(arg0, "help") == 0) return 1;
    return 0;
}

static int run_pipeline(ShellPipeline *pipeline, const RosettaShellCallbacks *callbacks, int last_status)
{
    size_t count = pipeline->count;
    pid_t *pids = calloc(count, sizeof(*pids));
    if (pids == NULL) return 1;

    int prev_read = -1;
    int fork_failed = 0;

    struct sigaction ignore_sa, old_sa;
    memset(&ignore_sa, 0, sizeof(ignore_sa));
    ignore_sa.sa_handler = SIG_IGN;
    (void)sigaction(SIGINT, &ignore_sa, &old_sa);

    for (size_t i = 0; i < count; ++i) {
        int pipe_fds[2] = {-1, -1};
        if (i + 1 < count && pipe(pipe_fds) != 0) {
            fork_failed = 1;
            break;
        }
        pid_t child = fork();
        if (child < 0) {
            if (pipe_fds[0] >= 0) { (void)close(pipe_fds[0]); (void)close(pipe_fds[1]); }
            fork_failed = 1;
            break;
        }
        if (child == 0) {
            struct sigaction dfl;
            memset(&dfl, 0, sizeof(dfl));
            dfl.sa_handler = SIG_DFL;
            (void)sigaction(SIGINT, &dfl, NULL);
            (void)sigaction(SIGPIPE, &dfl, NULL);

            if (prev_read >= 0) {
                (void)dup2(prev_read, STDIN_FILENO);
                (void)close(prev_read);
            }
            if (pipe_fds[1] >= 0) {
                (void)close(pipe_fds[0]);
                (void)dup2(pipe_fds[1], STDOUT_FILENO);
                (void)close(pipe_fds[1]);
            }
            if (apply_redirections(&pipeline->stages[i]) != 0) _exit(1);

            int argc = 0;
            char **argv = NULL;
            const char *raw = "";
            strip_rosetta_prefix(&pipeline->stages[i], &argc, &argv, &raw);

            if (is_builtin(argv[0])) {
                int dummy_exit = 0, dummy_code = 0;
                int rc = run_builtin(argc, argv, last_status, &dummy_exit, &dummy_code);
                fflush(stdout);
                _exit(rc);
            }
            if (stage_is_rosetta(&pipeline->stages[i], argv[0])) {
                int rc = callbacks->run_rosetta(argc, argv, 0, raw);
                fflush(stdout);
                _exit(rc < 0 ? 1 : rc);
            }
            execvp(argv[0], argv);
            fprintf(stderr, "rosetta: %s: %s\n", argv[0],
                    errno == ENOENT ? "command not found" : strerror(errno));
            _exit(errno == ENOENT ? 127 : 126);
        }
        pids[i] = child;
        if (prev_read >= 0) (void)close(prev_read);
        if (pipe_fds[1] >= 0) (void)close(pipe_fds[1]);
        prev_read = pipe_fds[0];
    }
    if (prev_read >= 0) (void)close(prev_read);

    int final_status = fork_failed ? 1 : 0;
    int interrupted = 0;
    for (size_t i = 0; i < count; ++i) {
        if (pids[i] <= 0) continue;
        int status = 0;
        pid_t waited;
        do {
            waited = waitpid(pids[i], &status, 0);
        } while (waited < 0 && errno == EINTR);
        if (waited == pids[i] && WIFSIGNALED(status) && WTERMSIG(status) == SIGINT)
            interrupted = 1;
        if (i + 1 == count && waited == pids[i]) {
            if (WIFEXITED(status)) final_status = WEXITSTATUS(status);
            else if (WIFSIGNALED(status)) final_status = 128 + WTERMSIG(status);
        }
    }
    if (interrupted) putchar('\n');
    (void)sigaction(SIGINT, &old_sa, NULL);
    free(pids);
    return final_status;
}

static char *read_shell_line(const char *prompt, int interactive)
{
    if (interactive) {
        in_readline = 1;
        char *line = readline(prompt);
        in_readline = 0;
        return line;
    }
    char buffer[4096];
    if (fgets(buffer, sizeof(buffer), stdin) == NULL) return NULL;
    size_t len = strlen(buffer);
    while (len > 0 && (buffer[len - 1] == '\n' || buffer[len - 1] == '\r')) buffer[--len] = '\0';
    return strdup(buffer);
}

static void execute_pipeline(ShellPipeline *pipeline, const RosettaShellCallbacks *callbacks,
                             int interactive, int *last_status, int *should_exit, int *exit_code)
{
    ShellStage *first = &pipeline->stages[0];
    int has_redir = first->in_file != NULL || first->out_file != NULL || first->err_file != NULL;
    if (pipeline->count == 1 && !has_redir) {
        if (first->argc == 1 && strcmp(first->argv[0], "rosetta") == 0) {
            puts("Already in Rosetta shell. Type 'rosetta <command>' for VCS commands or 'help' for help.");
            *last_status = 0;
            return;
        }

        int argc = 0;
        char **argv = NULL;
        const char *raw = "";
        strip_rosetta_prefix(first, &argc, &argv, &raw);

        int explicit_rosetta = first->argc >= 2 && strcmp(first->argv[0], "rosetta") == 0;
        if (!explicit_rosetta && is_builtin(argv[0])) {
            *last_status = run_builtin(argc, argv, *last_status, should_exit, exit_code);
            return;
        }

        if (explicit_rosetta || strcmp(argv[0], "help") == 0) {
            int rc = callbacks->run_rosetta(argc, argv, interactive, raw);
            if (rc == -2) {
                *exit_code = 0;
                *should_exit = 1;
            } else {
                *last_status = rc;
            }
            return;
        }
    }

    *last_status = run_pipeline(pipeline, callbacks, *last_status);
}

int rosetta_shell_loop(int quiet, int animate, const RosettaShellCallbacks *callbacks)
{
    /*
     * Inside the shell the terminal is shared with readline. A pager would
     * steal the next typed line as a key press, so keep output on the
     * scrollback here; standalone commands still page.
     */
    (void)setenv("ROSETTA_NO_PAGER", "1", 0);

    int interactive = isatty(STDIN_FILENO);
    const RosettaTheme *applied_theme = NULL;
    if (interactive) {
        char root[PATH_MAX];
        (void)rosetta_theme_init(rosetta_find_root(root, sizeof(root)) == 0 ? root : NULL);
        applied_theme = rosetta_theme_active();
        rosetta_theme_enter_shell();
        rosetta_banner_print(quiet, animate);
        load_history();
    }

    struct sigaction sa, old_sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = shell_sigint_handler;
    sigemptyset(&sa.sa_mask);
    (void)sigaction(SIGINT, &sa, &old_sa);

    volatile int last_status = 0;
    int exit_code = 0;
    int should_exit = 0;

    if (sigsetjmp(prompt_jmp, 1) != 0) {
        rl_free_line_state();
        rl_cleanup_after_signal();
        putchar('\n');
        last_status = 130;
    }

    while (!should_exit) {
        if (interactive) {
            char root[PATH_MAX];
            (void)rosetta_theme_init(rosetta_find_root(root, sizeof(root)) == 0 ? root : NULL);
            if (rosetta_theme_active() != applied_theme) {
                applied_theme = rosetta_theme_active();
                rosetta_theme_enter_shell();
            }
        }
        char prompt[512];
        rosetta_shell_prompt(prompt, sizeof(prompt));
        char *line = read_shell_line(prompt, interactive);
        if (line == NULL) {
            if (interactive) putchar('\n');
            exit_code = last_status;
            break;
        }
        if (interactive && *line != '\0') add_history(line);

        const char *cursor = line;
        TokenKind prev_sep = TOK_EOF;
        while (!should_exit) {
            ShellPipeline pipeline;
            TokenKind next_sep = TOK_EOF;
            int parsed = parse_pipeline(&cursor, &pipeline, &next_sep);
            if (parsed == 1 && prev_sep == TOK_EOF && next_sep == TOK_EOF) break;
            if (parsed != 0) {
                if (parsed == 1) fprintf(stderr, "Syntax error: expected a command.\n");
                last_status = 2;
                break;
            }
            int run_seg = prev_sep == TOK_EOF || prev_sep == TOK_SEMI ||
                          (prev_sep == TOK_AND && last_status == 0) ||
                          (prev_sep == TOK_OR && last_status != 0);
            if (run_seg) {
                int status_tmp = last_status;
                execute_pipeline(&pipeline, callbacks, interactive, &status_tmp, &should_exit, &exit_code);
                last_status = status_tmp;
            }
            pipeline_free(&pipeline);
            if (next_sep == TOK_EOF) break;
            prev_sep = next_sep;
        }
        free(line);
    }

    (void)sigaction(SIGINT, &old_sa, NULL);
    if (interactive) {
        rosetta_theme_leave_shell();
        save_history();
    }
    return exit_code;
}
