#define _POSIX_C_SOURCE 200809L

#include "tui.h"
#include "../core/repository.h"
#include "../core/theme.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <termios.h>
#include <unistd.h>

#define TUI_HISTORY 8

typedef struct {
    char *data;
    size_t length;
} Captured;

static int capture(int (*render)(const char *root, void *context), const char *root, void *context,
                   Captured *captured)
{
    captured->data = NULL;
    captured->length = 0;
    FILE *temporary = tmpfile();
    if (temporary == NULL) return -1;
    fflush(stdout);
    int saved = dup(STDOUT_FILENO);
    if (saved < 0) { (void)fclose(temporary); return -1; }
    if (dup2(fileno(temporary), STDOUT_FILENO) < 0) {
        (void)close(saved);
        (void)fclose(temporary);
        return -1;
    }
    int result = render(root, context);
    fflush(stdout);
    (void)dup2(saved, STDOUT_FILENO);
    (void)close(saved);
    if (result != 0) {
        (void)fclose(temporary);
        return result;
    }
    if (fseek(temporary, 0, SEEK_END) != 0) { (void)fclose(temporary); return -1; }
    long size = ftell(temporary);
    if (size < 0 || fseek(temporary, 0, SEEK_SET) != 0) { (void)fclose(temporary); return -1; }
    captured->data = malloc((size_t)size + 1);
    if (captured->data == NULL) { (void)fclose(temporary); return -1; }
    captured->length = fread(captured->data, 1, (size_t)size, temporary);
    captured->data[captured->length] = '\0';
    (void)fclose(temporary);
    return 0;
}

static int render_tree(const char *root, void *context)
{
    (void)context;
    RosettaTreeOptions options;
    memset(&options, 0, sizeof(options));
    options.show_size = 1;
    return rosetta_tree_with_options(root, &options);
}

static int render_status(const char *root, void *context)
{
    (void)context;
    RosettaTreeOptions options;
    memset(&options, 0, sizeof(options));
    options.status_only = 1;
    return rosetta_tree_with_options(root, &options);
}

static int render_history(const char *root, void *context)
{
    (void)context;
    return rosetta_log_limit(root, TUI_HISTORY);
}

static unsigned int panel_lines(int rows)
{
    if (rows <= 14) return 4;
    return (unsigned int)(rows - 6) / 3;
}

/* Prints at most max_lines complete lines of text. */
static unsigned int print_panel(const char *title, const char *text, unsigned int max_lines)
{
    printf("%s%s%s\n", rosetta_theme_bold(), title, rosetta_theme_reset());
    if (text == NULL || text[0] == '\0') {
        puts("  (empty)");
        return 1;
    }
    unsigned int printed = 0, lines = 0;
    const char *cursor = text;
    while (*cursor != '\0' && printed < max_lines) {
        const char *newline = strchr(cursor, '\n');
        size_t length = newline == NULL ? strlen(cursor) : (size_t)(newline - cursor);
        fwrite(cursor, 1, length, stdout);
        putchar('\n');
        printed++;
        lines++;
        if (newline == NULL) break;
        cursor = newline + 1;
    }
    if (*cursor != '\0' && printed == max_lines) puts("  ... (more)");
    return printed + 1;
}

static void draw(const char *root, unsigned int rows, unsigned int columns)
{
    (void)columns;
    Captured tree = {0}, status = {0}, history = {0};
    (void)rosetta_theme_init(root);
    unsigned int height = panel_lines((int)rows);

    fputs(rosetta_theme_clear_screen(), stdout);
    fputs(rosetta_theme_hide_cursor(), stdout);
    printf("%sRosetta%s  %s\n", rosetta_theme_bold(), rosetta_theme_reset(), root);
    puts("Panels: files | status | history.   r refresh   q quit");
    putchar('\n');

    if (capture(render_tree, root, NULL, &tree) == 0) {
        (void)print_panel("Files", tree.data, height);
        putchar('\n');
    }
    if (capture(render_status, root, NULL, &status) == 0) {
        (void)print_panel("Status", status.data, height);
        putchar('\n');
    }
    if (capture(render_history, root, NULL, &history) == 0) {
        (void)print_panel("History", history.data, height);
    }
    fputs(rosetta_theme_show_cursor(), stdout);
    fflush(stdout);
    free(tree.data);
    free(status.data);
    free(history.data);
}

int rosetta_tui(const char *root)
{
    if (root == NULL) return -1;
    if (!isatty(STDIN_FILENO) || !isatty(STDOUT_FILENO)) {
        fputs("The terminal view needs an interactive terminal. Try 'rosetta tree' or 'rosetta status'.\n", stderr);
        return 1;
    }

    struct termios original, raw;
    if (tcgetattr(STDIN_FILENO, &original) != 0) return 1;
    raw = original;
    raw.c_lflag &= ~(tcflag_t)(ECHO | ICANON | ISIG | IEXTEN);
    raw.c_iflag &= ~(tcflag_t)(IXON | ICRNL);
    raw.c_cc[VMIN] = 1;
    raw.c_cc[VTIME] = 0;
    if (tcsetattr(STDIN_FILENO, TCSANOW, &raw) != 0) return 1;

    struct winsize size;
    unsigned int rows = 24, columns = 80;
    if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &size) == 0) {
        if (size.ws_row > 0) rows = size.ws_row;
        if (size.ws_col > 0) columns = size.ws_col;
    }

    int result = 0;
    for (;;) {
        draw(root, rows, columns);
        char key = 0;
        ssize_t got;
        do {
            got = read(STDIN_FILENO, &key, 1);
        } while (got < 0 && errno == EINTR);
        if (got != 1) { result = 1; break; }
        if (key == 'q' || key == 'Q' || key == 3) break;
        if (key == 'r' || key == 'R') continue;
    }

    (void)tcsetattr(STDIN_FILENO, TCSANOW, &original);
    fputs(rosetta_theme_clear_screen(), stdout);
    fputs(rosetta_theme_show_cursor(), stdout);
    fflush(stdout);
    return result;
}
