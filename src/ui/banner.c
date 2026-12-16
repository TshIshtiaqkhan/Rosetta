#define _DEFAULT_SOURCE
#define _POSIX_C_SOURCE 200809L

#include "banner.h"
#include "banner_art.h"
#include "../core/autosave.h"
#include "../core/doctor.h"
#include "../core/jobs.h"
#include "../core/repository.h"
#include "../core/theme.h"

#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

typedef struct {
    const char *label;
    const char *value;
} InfoLine;

static const InfoLine info_lines[] = {
    {"01:", "Rosetta"},
    {"Built by:", "Ishtiaq aka monster X umair"},
    {"Languages:", "C · Python"},
    {"Toolchain:", "git · rosetta-core · bash · cargo"},
    {NULL, NULL},
    {"Kernel Core:", "Rosetta-X-Core"},
    {"Processor:", "Shell-X"},
    {"Compute Class:", "Version control / shell agent"},
    {NULL, NULL},
    {"Security Suite:", "RO-SAFE Shield"},
    {"Countermeasures:", "Active · Branch lock · Doctor"},
    {"Encryption:", "SSH · RSA"},
    {NULL, NULL},
    {"Intelligence Mode:", "Shell Agent / History / Diff"},
    {"Operational Status:", "Active"},
    {"Command Layer:", "Rosetta"},
    {"Theme:", "Deep Blue & Ruby"},
};

#define INFO_LINE_COUNT (sizeof(info_lines) / sizeof(info_lines[0]))

static unsigned int terminal_columns(void)
{
    struct winsize ws;
    if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &ws) == 0 && ws.ws_col > 0) return ws.ws_col;
    const char *env = getenv("COLUMNS");
    if (env != NULL && env[0] != '\0') {
        char *end;
        unsigned long value = strtoul(env, &end, 10);
        if (*end == '\0' && value > 0) return (unsigned int)value;
    }
    return 80;
}

static const unsigned char *pixel_rgb(char ch)
{
    static const unsigned char col_k[3] = {11, 22, 52};
    static const unsigned char col_e[3] = {2, 8, 36};
    static const unsigned char col_t[3] = {44, 101, 188};
    static const unsigned char col_d[3] = {20, 95, 195};
    static const unsigned char col_b[3] = {24, 147, 252};
    static const unsigned char col_s[3] = {111, 207, 247};
    static const unsigned char col_h[3] = {177, 250, 240};
    static const unsigned char col_w[3] = {252, 244, 228};
    static const unsigned char col_o[3] = {245, 115, 62};
    static const unsigned char col_l[3] = {253, 175, 118};
    static const unsigned char col_r[3] = {175, 55, 22};

    switch (ch) {
        case 'K': return col_k;
        case 'E': return col_e;
        case 'T': return col_t;
        case 'D': return col_d;
        case 'B': return col_b;
        case 'S': return col_s;
        case 'H': return col_h;
        case 'W': return col_w;
        case 'O': return col_o;
        case 'L': return col_l;
        case 'R': return col_r;
        default: return NULL;
    }
}

static void print_mascot_row(size_t frame, size_t term_row, int compact)
{
    const char *top = compact ? banner_mascot_compact_frames[frame][term_row * 2]
                              : banner_mascot_frames[frame][term_row * 2];
    const char *bot = compact ? banner_mascot_compact_frames[frame][term_row * 2 + 1]
                              : banner_mascot_frames[frame][term_row * 2 + 1];
    size_t width = compact ? MASCOT_COMPACT_WIDTH : MASCOT_WIDTH;
    for (size_t col = 0; col < width; ++col)
        rosetta_theme_print_pixel_pair(pixel_rgb(top[col]), pixel_rgb(bot[col]));
}

static int utf8_prefix_bytes_for_cols(const char *s, int max_cols)
{
    int bytes = 0;
    int cols = 0;
    while (s[bytes] != '\0') {
        unsigned char c = (unsigned char)s[bytes];
        int char_len = 1;
        if ((c & 0x80u) == 0x00u) {
            char_len = 1;
        } else if ((c & 0xE0u) == 0xC0u) {
            char_len = 2;
        } else if ((c & 0xF0u) == 0xE0u) {
            char_len = 3;
        } else if ((c & 0xF8u) == 0xF0u) {
            char_len = 4;
        }
        /* Guard against truncated trailing sequences at NUL. */
        int k = 1;
        while (k < char_len && s[bytes + k] != '\0') {
            k++;
        }
        if (cols + 1 > max_cols) {
            break;
        }
        bytes += k;
        cols++;
    }
    return bytes;
}

static void print_info_line_fit(size_t index, int max_chars)
{
    if (index >= INFO_LINE_COUNT || max_chars <= 0) return;
    const InfoLine *line = &info_lines[index];
    if (line->label == NULL) return;
    int label_len = (int)strlen(line->label);
    if (label_len >= max_chars) {
        int fit_bytes = utf8_prefix_bytes_for_cols(line->label, max_chars);
        printf("%s%.*s%s", rosetta_theme_ruby_accent(), fit_bytes, line->label, rosetta_theme_reset());
        return;
    }
    int avail = max_chars - label_len - 1;
    if (avail < 0) avail = 0;
    int val_bytes = utf8_prefix_bytes_for_cols(line->value, avail);
    printf("%s%s%s %s%.*s%s",
           rosetta_theme_ruby_accent(), line->label, rosetta_theme_reset(),
           rosetta_theme_ruby_text(), val_bytes, line->value, rosetta_theme_reset());
}

static int run_doctor_quiet(const char *root)
{
    int devnull = open("/dev/null", O_WRONLY);
    if (devnull < 0) return -1;
    fflush(stdout);
    int saved = dup(STDOUT_FILENO);
    if (saved < 0) { (void)close(devnull); return -1; }
    if (dup2(devnull, STDOUT_FILENO) < 0) {
        (void)close(saved);
        (void)close(devnull);
        return -1;
    }
    (void)close(devnull);
    int healthy = rosetta_doctor(root);
    fflush(stdout);
    (void)dup2(saved, STDOUT_FILENO);
    (void)close(saved);
    return healthy;
}

static void gather_badges(char *left_badge, size_t left_cap, char *right_badge, size_t right_cap)
{
    char root[PATH_MAX];
    if (rosetta_find_root(root, sizeof(root)) != 0) {
        snprintf(left_badge, left_cap, "~");
        snprintf(right_badge, right_cap, "active");
        return;
    }
    const char *slash = strrchr(root, '/');
    const char *name = (slash != NULL && slash[1] != '\0') ? slash + 1 : root;
    char branch[64] = "main";
    if (rosetta_current_branch(root, branch, sizeof(branch)) != 0)
        snprintf(branch, sizeof(branch), "main");
    snprintf(left_badge, left_cap, "%.32s:%.32s", name, branch);

    int healthy = run_doctor_quiet(root) == 0;
    size_t queued = 0, running = 0;
    (void)rosetta_jobs_summary(root, &queued, &running);
    int auto_on = 0;
    unsigned long interval = 600;
    (void)rosetta_autosave_info(root, &auto_on, &interval);

    if (!healthy) snprintf(right_badge, right_cap, "! check doctor");
    else if (running > 0 || queued > 0) snprintf(right_badge, right_cap, "%zu queued", queued);
    else if (auto_on) snprintf(right_badge, right_cap, "autosave on");
    else snprintf(right_badge, right_cap, "clean");
}

static void print_palette_rows(size_t indent, unsigned int cols)
{
    if (indent + 16 > cols) indent = cols > 16 ? (size_t)(cols - 16) : 0;
    for (int row = 0; row < 2; ++row) {
        for (size_t s = 0; s < indent; ++s) putchar(' ');
        for (int c = 0; c < 8; ++c) rosetta_theme_print_ansi_block(row * 8 + c);
        putchar('\n');
    }
}

static void draw_body(size_t frame, int compact, size_t left_pad, size_t gap, int right_max)
{
    const size_t mascot_width = compact ? MASCOT_COMPACT_WIDTH : MASCOT_WIDTH;
    const size_t mascot_rows = compact ? MASCOT_COMPACT_TERM_ROWS : MASCOT_TERM_ROWS;
    const size_t mascot_start = compact ? 2 : 0;
    for (size_t row = 0; row < INFO_LINE_COUNT; ++row) {
        for (size_t s = 0; s < left_pad; ++s) putchar(' ');
        if (row >= mascot_start && row < mascot_start + mascot_rows)
            print_mascot_row(frame, row - mascot_start, compact);
        else
            for (size_t s = 0; s < mascot_width; ++s) putchar(' ');
        for (size_t s = 0; s < gap; ++s) putchar(' ');
        print_info_line_fit(row, right_max);
        putchar('\n');
    }
}

static void print_bottom_bar(unsigned int cols)
{
    char left_badge[96], right_badge[64];
    gather_badges(left_badge, sizeof(left_badge), right_badge, sizeof(right_badge));

    int left_len = (int)strlen(left_badge) + 2;
    int right_len = (int)strlen(right_badge) + 2;
    int width = (int)cols;
    if (width > 78) width = 78;
    int dots = width - left_len - right_len - 2;
    if (dots < 2) dots = 2;

    rosetta_theme_print_badge(left_badge);
    fputs(rosetta_theme_ruby_muted(), stdout);
    putchar(' ');
    for (int i = 0; i < dots; ++i) fputs("·", stdout);
    putchar(' ');
    fputs(rosetta_theme_reset(), stdout);
    rosetta_theme_print_badge(right_badge);
    putchar('\n');
}

void rosetta_banner_print(int quiet, int animate)
{
    if (quiet) return;
    if (getenv("NO_COLOR") != NULL) return;
    if (!isatty(STDOUT_FILENO)) return;

    unsigned int cols = terminal_columns();
    if (cols < 34) cols = 34;

    const char *acc = rosetta_theme_ruby_accent();
    const char *mut = rosetta_theme_ruby_muted();
    const char *txt = rosetta_theme_ruby_text();
    const char *rst = rosetta_theme_reset();

    for (size_t row = 0; row < BANNER_ART_ROWS; ++row)
        printf("%s%.*s%s\n", acc, (int)cols, banner_logo_lines[row], rst);

    int compact = cols < 94;
    size_t mascot_width = compact ? MASCOT_COMPACT_WIDTH : MASCOT_WIDTH;
    size_t left_pad = cols >= 94 ? 2 : 1;
    size_t gap = cols >= 94 ? 3 : 2;
    size_t right_col = left_pad + mascot_width + gap;
    int right_max = (int)cols - (int)right_col;
    if (right_max < 10) right_max = 10;

    for (size_t s = 0; s < right_col; ++s) putchar(' ');
    printf("%s%.*s%s\n", txt, right_max, "   | ROSETTA |   ", rst);
    for (size_t s = 0; s < right_col; ++s) putchar(' ');
    printf("%s%.*s%s\n", mut, right_max, "-----------------", rst);

    if (animate && acc[0] != '\0') {
        fputs(rosetta_theme_hide_cursor(), stdout);
        for (size_t step = 0; step < BANNER_COBRA_FRAMES * 2; ++step) {
            if (step > 0) rosetta_theme_cursor_up((unsigned int)INFO_LINE_COUNT);
            draw_body(step % BANNER_COBRA_FRAMES, compact, left_pad, gap, right_max);
            fflush(stdout);
            usleep(180000);
        }
        rosetta_theme_cursor_up((unsigned int)INFO_LINE_COUNT);
        draw_body(0, compact, left_pad, gap, right_max);
        fputs(rosetta_theme_show_cursor(), stdout);
    } else {
        draw_body(0, compact, left_pad, gap, right_max);
    }

    putchar('\n');
    print_palette_rows(right_col, cols);
    putchar('\n');
    print_bottom_bar(cols);
    fflush(stdout);
}
