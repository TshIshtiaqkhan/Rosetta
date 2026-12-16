#define _POSIX_C_SOURCE 200809L
#include "shell_exec.h"

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <glob.h>
#include <limits.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

/* ------------------------------------------------------------------ */
/* Tokenizer                                                          */
/* ------------------------------------------------------------------ */

typedef enum {
    T_WORD, T_PIPE, T_AND, T_OR, T_SEMI,
    T_IN, T_OUT, T_APPEND, T_ERR, T_ERRAPP, T_ERR2OUT
} TokenKind;

typedef struct {
    TokenKind kind;
    char *text;
    int glob; /* word contained an unquoted * ? [ */
} Token;

typedef struct {
    Token *items;
    size_t count;
    size_t capacity;
} TokenList;

typedef struct {
    char *data;
    size_t length;
    size_t capacity;
} Buffer;

static int buffer_add(Buffer *buffer, char c)
{
    if (buffer->length + 2 > buffer->capacity) {
        size_t capacity = buffer->capacity == 0 ? 32 : buffer->capacity * 2;
        char *grown = realloc(buffer->data, capacity);
        if (grown == NULL) return -1;
        buffer->data = grown;
        buffer->capacity = capacity;
    }
    buffer->data[buffer->length++] = c;
    buffer->data[buffer->length] = '\0';
    return 0;
}

static int buffer_add_string(Buffer *buffer, const char *text)
{
    for (; *text != '\0'; ++text)
        if (buffer_add(buffer, *text) != 0) return -1;
    return 0;
}

static int token_push(TokenList *list, TokenKind kind, char *text, int glob)
{
    if (list->count == list->capacity) {
        size_t capacity = list->capacity == 0 ? 16 : list->capacity * 2;
        Token *grown = realloc(list->items, capacity * sizeof(*grown));
        if (grown == NULL) return -1;
        list->items = grown;
        list->capacity = capacity;
    }
    list->items[list->count].kind = kind;
    list->items[list->count].text = text;
    list->items[list->count].glob = glob;
    list->count++;
    return 0;
}

static void tokens_free(TokenList *list)
{
    for (size_t i = 0; i < list->count; ++i) free(list->items[i].text);
    free(list->items);
    list->items = NULL;
    list->count = list->capacity = 0;
}

/* "$?" is stored as this byte and filled in just before each pipeline runs,
 * so "false; echo $?" prints 1. */
#define STATUS_MARK '\001'

static int is_operator_char(char c)
{
    return c == '|' || c == '&' || c == ';' || c == '<' || c == '>';
}

/* p points at '$'. Appends the expansion and moves p past it. */
static int expand_variable(const char **p, Buffer *buffer, int last_status)
{
    const char *cursor = *p + 1;
    char name[256];
    size_t used = 0;
    if (*cursor == '?') {
        (void)last_status;
        *p = cursor + 1;
        return buffer_add(buffer, STATUS_MARK);
    }
    if (*cursor == '{') {
        const char *close = strchr(cursor, '}');
        if (close == NULL || (size_t)(close - cursor - 1) >= sizeof(name) || close == cursor + 1) {
            *p = cursor;
            return buffer_add(buffer, '$');
        }
        used = (size_t)(close - cursor - 1);
        memcpy(name, cursor + 1, used);
        name[used] = '\0';
        *p = close + 1;
    } else if (isalpha((unsigned char)*cursor) || *cursor == '_') {
        while ((isalnum((unsigned char)*cursor) || *cursor == '_') && used + 1 < sizeof(name))
            name[used++] = *cursor++;
        name[used] = '\0';
        *p = cursor;
    } else {
        *p = cursor;
        return buffer_add(buffer, '$');
    }
    const char *value = getenv(name);
    return value != NULL ? buffer_add_string(buffer, value) : 0;
}

#define TOKENIZE_OPEN_QUOTE (-3)

/* Returns 0, -1 after printing a syntax error, or TOKENIZE_OPEN_QUOTE. */
static int tokenize(const char *line, int last_status, TokenList *tokens)
{
    const char *p = line;
    while (*p != '\0') {
        if (isspace((unsigned char)*p)) { p++; continue; }
        if (*p == '|') {
            if (p[1] == '|') { if (token_push(tokens, T_OR, NULL, 0) != 0) return -1; p += 2; }
            else { if (token_push(tokens, T_PIPE, NULL, 0) != 0) return -1; p++; }
            continue;
        }
        if (*p == '&') {
            if (p[1] != '&') {
                fprintf(stderr, "rosetta: a single '&' is not supported. Use '&&' to chain commands.\n");
                return -1;
            }
            if (token_push(tokens, T_AND, NULL, 0) != 0) return -1;
            p += 2;
            continue;
        }
        if (*p == ';') { if (token_push(tokens, T_SEMI, NULL, 0) != 0) return -1; p++; continue; }
        if (*p == '<') { if (token_push(tokens, T_IN, NULL, 0) != 0) return -1; p++; continue; }
        if (*p == '>') {
            if (p[1] == '>') { if (token_push(tokens, T_APPEND, NULL, 0) != 0) return -1; p += 2; }
            else { if (token_push(tokens, T_OUT, NULL, 0) != 0) return -1; p++; }
            continue;
        }
        if (*p == '2' && p[1] == '>') {
            if (p[2] == '&' && p[3] == '1') { if (token_push(tokens, T_ERR2OUT, NULL, 0) != 0) return -1; p += 4; }
            else if (p[2] == '>') { if (token_push(tokens, T_ERRAPP, NULL, 0) != 0) return -1; p += 3; }
            else { if (token_push(tokens, T_ERR, NULL, 0) != 0) return -1; p += 2; }
            continue;
        }

        Buffer word = {0};
        int glob = 0;
        int started = 0;
        if (*p == '~' && (p[1] == '\0' || p[1] == '/' || isspace((unsigned char)p[1]) || is_operator_char(p[1]))) {
            const char *home = getenv("HOME");
            if (home != NULL && buffer_add_string(&word, home) != 0) { free(word.data); return -1; }
            started = 1;
            p++;
        }
        while (*p != '\0' && !isspace((unsigned char)*p) && !is_operator_char(*p)) {
            char c = *p;
            if (c == '\'') {
                started = 1;
                p++;
                while (*p != '\0' && *p != '\'') {
                    if (buffer_add(&word, *p++) != 0) { free(word.data); return -1; }
                }
                if (*p == '\0') {
                    free(word.data);
                    return TOKENIZE_OPEN_QUOTE;
                }
                p++;
            } else if (c == '"') {
                started = 1;
                p++;
                while (*p != '\0' && *p != '"') {
                    if (*p == '\\' && (p[1] == '"' || p[1] == '\\' || p[1] == '$')) {
                        p++;
                        if (buffer_add(&word, *p++) != 0) { free(word.data); return -1; }
                    } else if (*p == '$') {
                        if (expand_variable(&p, &word, last_status) != 0) { free(word.data); return -1; }
                    } else if (buffer_add(&word, *p++) != 0) {
                        free(word.data);
                        return -1;
                    }
                }
                if (*p == '\0') {
                    free(word.data);
                    return TOKENIZE_OPEN_QUOTE;
                }
                p++;
            } else if (c == '\\') {
                started = 1;
                p++;
                if (*p != '\0' && buffer_add(&word, *p++) != 0) { free(word.data); return -1; }
            } else if (c == '$') {
                started = 1;
                if (expand_variable(&p, &word, last_status) != 0) { free(word.data); return -1; }
            } else {
                if (c == '*' || c == '?' || c == '[') glob = 1;
                started = 1;
                if (buffer_add(&word, c) != 0) { free(word.data); return -1; }
                p++;
            }
        }
        if (started) {
            if (word.data == NULL) { word.data = strdup(""); if (word.data == NULL) return -1; }
            if (token_push(tokens, T_WORD, word.data, glob) != 0) { free(word.data); return -1; }
        }
    }
    return 0;
}

/* ------------------------------------------------------------------ */
/* Parser                                                             */
/* ------------------------------------------------------------------ */

typedef enum { OP_NONE, OP_AND, OP_OR, OP_SEQ } Connector;

typedef struct {
    char **argv; /* NULL-terminated */
    int argc;
    int argv_capacity;
    char *in;
    char *out;
    char *err;
    int out_append;
    int err_append;
    int err_to_out;
} Stage;

typedef struct {
    Stage *stages;
    int count;
    int capacity;
    Connector before;
} Pipeline;

typedef struct {
    Pipeline *items;
    int count;
    int capacity;
} Script;

static void stage_free(Stage *stage)
{
    for (int i = 0; i < stage->argc; ++i) free(stage->argv[i]);
    free(stage->argv);
    free(stage->in);
    free(stage->out);
    free(stage->err);
}

static void script_free(Script *script)
{
    for (int i = 0; i < script->count; ++i) {
        for (int j = 0; j < script->items[i].count; ++j) stage_free(&script->items[i].stages[j]);
        free(script->items[i].stages);
    }
    free(script->items);
    script->items = NULL;
    script->count = script->capacity = 0;
}

static int stage_add_word(Stage *stage, const char *text)
{
    if (stage->argc + 2 > stage->argv_capacity) {
        int capacity = stage->argv_capacity == 0 ? 8 : stage->argv_capacity * 2;
        char **grown = realloc(stage->argv, (size_t)capacity * sizeof(*grown));
        if (grown == NULL) return -1;
        stage->argv = grown;
        stage->argv_capacity = capacity;
    }
    char *copy = strdup(text);
    if (copy == NULL) return -1;
    stage->argv[stage->argc++] = copy;
    stage->argv[stage->argc] = NULL;
    return 0;
}

static int stage_add_token(Stage *stage, const Token *token)
{
    if (token->glob) {
        glob_t matches;
        int result = glob(token->text, 0, NULL, &matches);
        if (result == 0) {
            int status = 0;
            for (size_t i = 0; i < matches.gl_pathc && status == 0; ++i)
                status = stage_add_word(stage, matches.gl_pathv[i]);
            globfree(&matches);
            return status;
        }
        if (result != GLOB_NOMATCH) globfree(&matches);
    }
    return stage_add_word(stage, token->text);
}

static int set_redirect(char **slot, const char *name)
{
    char *copy = strdup(name);
    if (copy == NULL) return -1;
    free(*slot);
    *slot = copy;
    return 0;
}

static int pipeline_add_stage(Pipeline *pipeline, const Stage *stage)
{
    if (pipeline->count == pipeline->capacity) {
        int capacity = pipeline->capacity == 0 ? 4 : pipeline->capacity * 2;
        Stage *grown = realloc(pipeline->stages, (size_t)capacity * sizeof(*grown));
        if (grown == NULL) return -1;
        pipeline->stages = grown;
        pipeline->capacity = capacity;
    }
    pipeline->stages[pipeline->count++] = *stage;
    return 0;
}

static int script_add_pipeline(Script *script, const Pipeline *pipeline)
{
    if (script->count == script->capacity) {
        int capacity = script->capacity == 0 ? 4 : script->capacity * 2;
        Pipeline *grown = realloc(script->items, (size_t)capacity * sizeof(*grown));
        if (grown == NULL) return -1;
        script->items = grown;
        script->capacity = capacity;
    }
    script->items[script->count++] = *pipeline;
    return 0;
}

static int syntax_error(const char *what)
{
    fprintf(stderr, "rosetta: syntax error: %s\n", what);
    return -1;
}

static int is_redirect(TokenKind kind)
{
    return kind == T_IN || kind == T_OUT || kind == T_APPEND || kind == T_ERR || kind == T_ERRAPP;
}

/* Parses one command (words and redirections). Returns 0 or -1. */
static int parse_stage(const TokenList *tokens, size_t *index, Stage *stage)
{
    memset(stage, 0, sizeof(*stage));
    while (*index < tokens->count) {
        const Token *token = &tokens->items[*index];
        if (token->kind == T_WORD) {
            if (stage_add_token(stage, token) != 0) return -1;
            (*index)++;
        } else if (token->kind == T_ERR2OUT) {
            stage->err_to_out = 1;
            (*index)++;
        } else if (is_redirect(token->kind)) {
            if (*index + 1 >= tokens->count || tokens->items[*index + 1].kind != T_WORD)
                return syntax_error("a file name must follow a redirection");
            const char *name = tokens->items[*index + 1].text;
            int failed = 0;
            switch (token->kind) {
            case T_IN: failed = set_redirect(&stage->in, name); break;
            case T_OUT: failed = set_redirect(&stage->out, name); stage->out_append = 0; break;
            case T_APPEND: failed = set_redirect(&stage->out, name); stage->out_append = 1; break;
            case T_ERR: failed = set_redirect(&stage->err, name); stage->err_append = 0; break;
            default: failed = set_redirect(&stage->err, name); stage->err_append = 1; break;
            }
            if (failed) return -1;
            *index += 2;
        } else {
            break;
        }
    }
    if (stage->argc == 0) return syntax_error("a command is missing");
    return 0;
}

static int parse_script(const TokenList *tokens, Script *script)
{
    size_t index = 0;
    Connector before = OP_NONE;
    while (index < tokens->count) {
        Pipeline pipeline;
        memset(&pipeline, 0, sizeof(pipeline));
        pipeline.before = before;
        for (;;) {
            Stage stage;
            if (parse_stage(tokens, &index, &stage) != 0) { stage_free(&stage); goto fail; }
            if (pipeline_add_stage(&pipeline, &stage) != 0) { stage_free(&stage); goto fail; }
            if (index < tokens->count && tokens->items[index].kind == T_PIPE) { index++; continue; }
            break;
        }
        if (script_add_pipeline(script, &pipeline) != 0) goto fail;
        if (index >= tokens->count) break;
        TokenKind kind = tokens->items[index].kind;
        if (kind == T_AND) before = OP_AND;
        else if (kind == T_OR) before = OP_OR;
        else if (kind == T_SEMI) before = OP_SEQ;
        else { syntax_error("unexpected symbol"); return -1; }
        index++;
        if (index >= tokens->count && kind != T_SEMI) { syntax_error("a command must follow '&&' or '||'"); return -1; }
        continue;
    fail:
        for (int j = 0; j < pipeline.count; ++j) stage_free(&pipeline.stages[j]);
        free(pipeline.stages);
        return -1;
    }
    return 0;
}


static int substitute_status(char **slot, int status)
{
    if (*slot == NULL || strchr(*slot, STATUS_MARK) == NULL) return 0;
    char digits[16];
    snprintf(digits, sizeof(digits), "%d", status);
    Buffer result = {0};
    for (const char *c = *slot; *c != '\0'; ++c) {
        int failed = *c == STATUS_MARK ? buffer_add_string(&result, digits) : buffer_add(&result, *c);
        if (failed) { free(result.data); return -1; }
    }
    free(*slot);
    *slot = result.data;
    return 0;
}

static void pipeline_expand_status(Pipeline *pipeline, int status)
{
    for (int i = 0; i < pipeline->count; ++i) {
        Stage *stage = &pipeline->stages[i];
        for (int j = 0; j < stage->argc; ++j) (void)substitute_status(&stage->argv[j], status);
        (void)substitute_status(&stage->in, status);
        (void)substitute_status(&stage->out, status);
        (void)substitute_status(&stage->err, status);
    }
}

/* ------------------------------------------------------------------ */
/* Command resolution                                                 */
/* ------------------------------------------------------------------ */

typedef enum { K_BUILTIN, K_VCS_PREFIX, K_VCS_LEGACY, K_EXTERNAL, K_NOT_FOUND } Kind;

static int is_builtin_word(const char *word)
{
    return strcmp(word, "cd") == 0 || strcmp(word, "pwd") == 0 ||
           strcmp(word, "exit") == 0 || strcmp(word, "quit") == 0;
}

static int is_executable_file(const char *path)
{
    struct stat status;
    return stat(path, &status) == 0 && S_ISREG(status.st_mode) && access(path, X_OK) == 0;
}

static int found_in_path(const char *word)
{
    if (strchr(word, '/') != NULL) return is_executable_file(word);
    const char *path = getenv("PATH");
    if (path == NULL) path = "/usr/local/bin:/usr/bin:/bin";
    const char *start = path;
    for (;;) {
        const char *end = strchr(start, ':');
        size_t length = end != NULL ? (size_t)(end - start) : strlen(start);
        char full[PATH_MAX];
        int written = snprintf(full, sizeof(full), "%.*s%s%s", (int)length, start, length > 0 ? "/" : "", word);
        if (written > 0 && (size_t)written < sizeof(full) && is_executable_file(full)) return 1;
        if (end == NULL) break;
        start = end + 1;
    }
    return 0;
}

static Kind classify(const char *word)
{
    if (is_builtin_word(word)) return K_BUILTIN;
    if (strcmp(word, "rosetta") == 0) return K_VCS_PREFIX;
    if (found_in_path(word)) return K_EXTERNAL;
    return K_VCS_LEGACY;
}

/* ------------------------------------------------------------------ */
/* Built-ins                                                          */
/* ------------------------------------------------------------------ */

static int run_builtin(const Stage *stage, int last_status, int *want_exit)
{
    const char *name = stage->argv[0];
    if (strcmp(name, "cd") == 0) {
        if (stage->argc > 2) { fprintf(stderr, "cd: too many arguments\n"); return 1; }
        const char *target = stage->argc == 2 ? stage->argv[1] : getenv("HOME");
        if (target == NULL || chdir(target) != 0) {
            fprintf(stderr, "cd: cannot change to '%s'\n", target != NULL ? target : "");
            return 1;
        }
        char current[PATH_MAX];
        if (getcwd(current, sizeof(current)) != NULL) (void)setenv("PWD", current, 1);
        return 0;
    }
    if (strcmp(name, "pwd") == 0) {
        char current[PATH_MAX];
        if (stage->argc != 1) { fprintf(stderr, "pwd: no arguments expected\n"); return 1; }
        if (getcwd(current, sizeof(current)) == NULL) {
            fprintf(stderr, "pwd: cannot read the current directory\n");
            return 1;
        }
        puts(current);
        return 0;
    }
    /* exit / quit */
    int code = last_status;
    if (stage->argc > 2) { fprintf(stderr, "%s: too many arguments\n", name); return 1; }
    if (stage->argc == 2) {
        char *end;
        long value = strtol(stage->argv[1], &end, 10);
        if (*end != '\0' || stage->argv[1][0] == '\0') {
            fprintf(stderr, "%s: '%s' is not a number\n", name, stage->argv[1]);
            return 2;
        }
        code = (int)(value & 0xff);
    }
    *want_exit = 1;
    return code;
}

/* ------------------------------------------------------------------ */
/* Running a pipeline                                                 */
/* ------------------------------------------------------------------ */

static int clamp_status(int status)
{
    if (status < 0) return 1;
    return status & 0xff;
}

static int run_vcs(const RosettaShellHooks *hooks, Kind kind, const Stage *stage, int *want_exit)
{
    /*
     * Hand the command its own copy of the argument array. Rosetta may swap
     * argv[0] for a corrected command name (a static string), and the stage
     * must still own and free its original words.
     */
    int offset = kind == K_VCS_PREFIX ? 1 : 0;
    int argc = stage->argc - offset;
    char *copy[stage->argc + 2];
    int result;
    if (argc <= 0) {
        copy[0] = "help";
        copy[1] = NULL;
        result = hooks->vcs(1, copy);
    } else {
        for (int i = 0; i < argc; ++i) copy[i] = stage->argv[offset + i];
        copy[argc] = NULL;
        result = hooks->vcs(argc, copy);
    }
    if (result == -2) {
        *want_exit = 1;
        return 0;
    }
    return clamp_status(result);
}

static void open_redirect(const char *path, int flags, int target)
{
    int fd = open(path, flags, 0666);
    if (fd < 0) {
        fprintf(stderr, "rosetta: %s: %s\n", path, strerror(errno));
        _exit(1);
    }
    if (dup2(fd, target) < 0) _exit(1);
    close(fd);
}

static void child_run(const Stage *stage, Kind kind, int in_fd, int out_fd, int (*pipes)[2], int pipe_count,
                      const RosettaShellHooks *hooks, int last_status)
{
    struct sigaction action;
    memset(&action, 0, sizeof(action));
    action.sa_handler = SIG_DFL;
    sigemptyset(&action.sa_mask);
    (void)sigaction(SIGINT, &action, NULL);
    (void)sigaction(SIGQUIT, &action, NULL);
    (void)sigaction(SIGPIPE, &action, NULL);

    if (in_fd >= 0 && dup2(in_fd, STDIN_FILENO) < 0) _exit(1);
    if (out_fd >= 0 && dup2(out_fd, STDOUT_FILENO) < 0) _exit(1);
    for (int i = 0; i < pipe_count; ++i) {
        close(pipes[i][0]);
        close(pipes[i][1]);
    }
    if (stage->in != NULL) open_redirect(stage->in, O_RDONLY, STDIN_FILENO);
    if (stage->out != NULL)
        open_redirect(stage->out, O_WRONLY | O_CREAT | (stage->out_append ? O_APPEND : O_TRUNC), STDOUT_FILENO);
    if (stage->err != NULL)
        open_redirect(stage->err, O_WRONLY | O_CREAT | (stage->err_append ? O_APPEND : O_TRUNC), STDERR_FILENO);
    if (stage->err_to_out && dup2(STDOUT_FILENO, STDERR_FILENO) < 0) _exit(1);

    int status = 0;
    int ignored_exit = 0;
    switch (kind) {
    case K_BUILTIN:
        status = run_builtin(stage, last_status, &ignored_exit);
        break;
    case K_VCS_PREFIX:
    case K_VCS_LEGACY:
        status = run_vcs(hooks, kind, stage, &ignored_exit);
        break;
    case K_NOT_FOUND:
        fprintf(stderr, "rosetta: command not found: %s\n", stage->argv[0]);
        status = 127;
        break;
    case K_EXTERNAL:
        execvp(stage->argv[0], stage->argv);
        fprintf(stderr, "rosetta: %s: %s\n", stage->argv[0], strerror(errno));
        _exit(errno == ENOENT ? 127 : 126);
    }
    fflush(NULL);
    _exit(status);
}

static int wait_status(pid_t pid, int *interrupted)
{
    int raw = 0;
    while (waitpid(pid, &raw, 0) < 0) {
        if (errno != EINTR) return 1;
    }
    if (WIFEXITED(raw)) return WEXITSTATUS(raw);
    if (WIFSIGNALED(raw)) {
        if (WTERMSIG(raw) == SIGINT) *interrupted = 1;
        return 128 + WTERMSIG(raw);
    }
    return 1;
}

static int has_redirects(const Stage *stage)
{
    return stage->in != NULL || stage->out != NULL || stage->err != NULL || stage->err_to_out;
}

static int run_pipeline(const Pipeline *pipeline, const RosettaShellHooks *hooks, int last_status, int *want_exit)
{
    int count = pipeline->count;
    Kind kinds[count];
    for (int i = 0; i < count; ++i) {
        kinds[i] = classify(pipeline->stages[i].argv[0]);
        if (kinds[i] == K_VCS_LEGACY && (count > 1 || has_redirects(&pipeline->stages[i])) &&
            !(hooks->is_command != NULL && hooks->is_command(pipeline->stages[i].argv[0])))
            kinds[i] = K_NOT_FOUND;
    }

    /* A lone command with no redirection runs inside the shell itself, so
     * cd works, prompts can read the terminal, and the TUI keeps its tty. */
    if (count == 1 && !has_redirects(&pipeline->stages[0]) && kinds[0] != K_EXTERNAL && kinds[0] != K_NOT_FOUND) {
        if (kinds[0] == K_BUILTIN) return run_builtin(&pipeline->stages[0], last_status, want_exit);
        fflush(NULL);
        return run_vcs(hooks, kinds[0], &pipeline->stages[0], want_exit);
    }

    int (*pipes)[2] = NULL;
    int pipe_count = count - 1;
    if (pipe_count > 0) {
        pipes = malloc((size_t)pipe_count * sizeof(*pipes));
        if (pipes == NULL) return 1;
        for (int i = 0; i < pipe_count; ++i) {
            if (pipe(pipes[i]) != 0) {
                perror("rosetta: pipe");
                for (int j = 0; j < i; ++j) { close(pipes[j][0]); close(pipes[j][1]); }
                free(pipes);
                return 1;
            }
        }
    }

    pid_t pids[count];
    int started = 0;
    int failed = 0;
    fflush(NULL);
    for (int i = 0; i < count; ++i) {
        pid_t pid = fork();
        if (pid < 0) {
            perror("rosetta: fork");
            failed = 1;
            break;
        }
        if (pid == 0) {
            int in_fd = i > 0 ? pipes[i - 1][0] : -1;
            int out_fd = i < count - 1 ? pipes[i][1] : -1;
            child_run(&pipeline->stages[i], kinds[i], in_fd, out_fd, pipes, pipe_count, hooks, last_status);
        }
        pids[started++] = pid;
    }
    for (int i = 0; i < pipe_count; ++i) {
        close(pipes[i][0]);
        close(pipes[i][1]);
    }
    free(pipes);

    int status = failed ? 1 : 0;
    int interrupted = 0;
    for (int i = 0; i < started; ++i) {
        int code = wait_status(pids[i], &interrupted);
        if (i == count - 1) status = code;
    }
    if (interrupted) {
        fputc('\n', stderr);
    }
    return status;
}

/* ------------------------------------------------------------------ */
/* Public API                                                         */
/* ------------------------------------------------------------------ */

int rosetta_shell_run(const char *line, const RosettaShellHooks *hooks, int last_status, int *want_exit)
{
    int dummy = 0;
    if (want_exit == NULL) want_exit = &dummy;
    *want_exit = 0;

    TokenList tokens = {0};
    Script script = {0};
    int tokenized = tokenize(line, last_status, &tokens);
    if (tokenized == TOKENIZE_OPEN_QUOTE) {
        /*
         * An apostrophe in plain English ("what's changed?") is not a shell
         * error. Unless the line starts with a real command, hand the whole
         * line to Rosetta's own parser.
         */
        tokens_free(&tokens);
        char first[256];
        size_t used = 0;
        const char *cursor = line;
        while (isspace((unsigned char)*cursor)) cursor++;
        while (*cursor != '\0' && !isspace((unsigned char)*cursor) && used + 1 < sizeof(first)) first[used++] = *cursor++;
        first[used] = '\0';
        if (used > 0 && classify(first) == K_VCS_LEGACY) {
            char *phrase = strdup(line);
            if (phrase == NULL) return 1;
            char *phrase_argv[] = {phrase, NULL};
            int result = hooks->vcs(1, phrase_argv);
            free(phrase);
            if (result == -2) { *want_exit = 1; return 0; }
            return clamp_status(result);
        }
        fprintf(stderr, "rosetta: unterminated quote\n");
        return 2;
    }
    if (tokenized != 0) {
        tokens_free(&tokens);
        return 2;
    }
    if (tokens.count == 0) {
        tokens_free(&tokens);
        return last_status;
    }
    if (parse_script(&tokens, &script) != 0) {
        tokens_free(&tokens);
        script_free(&script);
        return 2;
    }

    int status = last_status;
    for (int i = 0; i < script.count && !*want_exit; ++i) {
        Pipeline *pipeline = &script.items[i];
        if (pipeline->before == OP_AND && status != 0) continue;
        if (pipeline->before == OP_OR && status == 0) continue;
        pipeline_expand_status(pipeline, status);
        status = run_pipeline(pipeline, hooks, status, want_exit);
    }
    tokens_free(&tokens);
    script_free(&script);
    return status;
}

void rosetta_shell_install_signals(void)
{
    struct sigaction action;
    memset(&action, 0, sizeof(action));
    action.sa_handler = SIG_IGN;
    sigemptyset(&action.sa_mask);
    (void)sigaction(SIGINT, &action, NULL);
    (void)sigaction(SIGQUIT, &action, NULL);
}

void rosetta_shell_reap_children(void)
{
    while (waitpid(-1, NULL, WNOHANG) > 0) {
    }
}
