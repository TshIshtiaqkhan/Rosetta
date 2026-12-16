#define _POSIX_C_SOURCE 200809L

#include "theme.h"
#include "config.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define FG(r, g, b) "\033[38;2;" #r ";" #g ";" #b "m"
#define RESET "\033[0m"

static const RosettaTheme themes[] = {
    {
        "ocean", "Cool blues and teals",
        {95, 215, 175}, {255, 175, 95}, {95, 175, 255}, {175, 135, 215}, {135, 206, 235}, {0, 0, 0}, {28, 5, 5},
        FG(95, 215, 175), FG(255, 175, 95), FG(95, 175, 255), FG(175, 135, 215), FG(135, 206, 235), RESET,
    },
    {
        "forest", "Greens and earth tones",
        {127, 191, 95}, {215, 175, 95}, {95, 159, 127}, {192, 192, 128}, {168, 208, 141}, {0, 0, 0}, {10, 24, 14},
        FG(127, 191, 95), FG(215, 175, 95), FG(95, 159, 127), FG(192, 192, 128), FG(168, 208, 141), RESET,
    },
    {
        "sunset", "Warm oranges and purples",
        {255, 184, 108}, {255, 121, 198}, {189, 147, 249}, {241, 250, 140}, {255, 149, 128}, {0, 0, 0}, {28, 14, 24},
        FG(255, 184, 108), FG(255, 121, 198), FG(189, 147, 249), FG(241, 250, 140), FG(255, 149, 128), RESET,
    },
    {
        "mono", "Grays only, for printing and plain terminals",
        {255, 255, 255}, {204, 204, 204}, {170, 170, 170}, {136, 136, 136}, {255, 255, 255}, {0, 0, 0}, {22, 22, 22},
        FG(255, 255, 255), FG(204, 204, 204), FG(170, 170, 170), FG(136, 136, 136), FG(255, 255, 255), RESET,
    },
    {
        "high-contrast", "Bold colours on black for low vision and projectors (default)",
        {0, 255, 102}, {255, 215, 0}, {0, 191, 255}, {255, 110, 199}, {255, 255, 255}, {0, 0, 0}, {0, 0, 18},
        FG(0, 255, 102), FG(255, 215, 0), FG(0, 191, 255), FG(255, 110, 199), FG(255, 255, 255), RESET,
    },
};

#define DEFAULT_THEME (&themes[4])

static const RosettaTheme *active_theme;
static int session_theme_pinned;
static int colors_enabled;
static int colors_decided;

static int color_allowed(void)
{
    if (getenv("NO_COLOR") != NULL) return 0;
    if (getenv("ROSETTA_NO_COLOR") != NULL) return 0;
    const char *term = getenv("TERM");
    if (term != NULL && strcmp(term, "dumb") == 0) return 0;
    return isatty(STDOUT_FILENO) ? 1 : 0;
}

const RosettaTheme *rosetta_theme_by_name(const char *name)
{
    if (name == NULL) return NULL;
    for (size_t i = 0; i < sizeof(themes) / sizeof(themes[0]); ++i)
        if (strcmp(themes[i].name, name) == 0) return &themes[i];
    return NULL;
}

size_t rosetta_theme_count(void)
{
    return sizeof(themes) / sizeof(themes[0]);
}

const RosettaTheme *rosetta_theme_at(size_t index)
{
    return index < rosetta_theme_count() ? &themes[index] : NULL;
}

int rosetta_theme_init(const char *root)
{
    if (root != NULL || active_theme == NULL || !session_theme_pinned) {
        active_theme = DEFAULT_THEME;
        session_theme_pinned = 0;
    }
    /*
     * Decide once, against the real terminal. The pager and the TUI
     * temporarily redirect stdout, and that must not turn colours off.
     */
    if (!colors_decided) {
        colors_enabled = color_allowed();
        colors_decided = 1;
    }
    if (root != NULL) {
        char saved[64];
        if (rosetta_config_get(root, "theme", saved, sizeof(saved)) == 0) {
            const RosettaTheme *chosen = rosetta_theme_by_name(saved);
            if (chosen != NULL) active_theme = chosen;
        }
    }
    return 0;
}

const RosettaTheme *rosetta_theme_active(void)
{
    return active_theme != NULL ? active_theme : DEFAULT_THEME;
}

const char *rosetta_theme_label(RosettaLabel label)
{
    if (!colors_enabled) return "";
    const RosettaTheme *theme = rosetta_theme_active();
    switch (label) {
        case ROSETTA_LABEL_COMMITTED: return theme->committed;
        case ROSETTA_LABEL_MODIFIED: return theme->modified;
        case ROSETTA_LABEL_STAGED: return theme->staged;
        case ROSETTA_LABEL_UNTRACKED: return theme->untracked;
        case ROSETTA_LABEL_HEADER: return theme->header;
    }
    return "";
}

const char *rosetta_theme_reset(void)
{
    return colors_enabled ? RESET : "";
}

const char *rosetta_theme_bold(void)
{
    return colors_enabled ? "\033[1m" : "";
}

const char *rosetta_theme_clear_screen(void)
{
    return "\033[2J\033[H";
}

const char *rosetta_theme_hide_cursor(void)
{
    return "\033[?25l";
}

const char *rosetta_theme_show_cursor(void)
{
    return "\033[?25h";
}

void rosetta_theme_cursor_up(unsigned int lines)
{
    if (lines > 0 && colors_enabled) printf("\033[%uA", lines);
}

void rosetta_theme_enter_shell(void)
{
    if (!colors_enabled) return;
    const RosettaTheme *theme = rosetta_theme_active();
    printf("\033]11;#%02x%02x%02x\007",
           theme->shell_bg_rgb[0], theme->shell_bg_rgb[1], theme->shell_bg_rgb[2]);
    fflush(stdout);
}

void rosetta_theme_leave_shell(void)
{
    if (!colors_enabled) return;
    fputs("\033]111\007", stdout);
    fflush(stdout);
}

const char *rosetta_theme_ruby_accent(void)
{
    return colors_enabled ? "\033[38;2;224;78;78m" : "";
}

const char *rosetta_theme_ruby_muted(void)
{
    return colors_enabled ? "\033[38;2;140;46;46m" : "";
}

const char *rosetta_theme_ruby_text(void)
{
    return colors_enabled ? "\033[38;2;244;232;232m" : "";
}

void rosetta_theme_print_pixel_pair(const unsigned char *top_rgb, const unsigned char *bot_rgb)
{
    if (top_rgb == NULL && bot_rgb == NULL) {
        putchar(' ');
        return;
    }
    if (!colors_enabled) {
        putchar('#');
        return;
    }
    if (top_rgb != NULL && bot_rgb == NULL) {
        printf("\033[38;2;%u;%u;%um▀\033[0m", top_rgb[0], top_rgb[1], top_rgb[2]);
    } else if (top_rgb == NULL) {
        printf("\033[38;2;%u;%u;%um▄\033[0m", bot_rgb[0], bot_rgb[1], bot_rgb[2]);
    } else {
        printf("\033[38;2;%u;%u;%um\033[48;2;%u;%u;%um▀\033[0m",
               top_rgb[0], top_rgb[1], top_rgb[2],
               bot_rgb[0], bot_rgb[1], bot_rgb[2]);
    }
}

void rosetta_theme_print_ansi_block(int color_index)
{
    if (!colors_enabled) {
        fputs("[]", stdout);
        return;
    }
    int code = (color_index >= 0 && color_index < 8)
                   ? (40 + color_index)
                   : (100 + (color_index - 8));
    printf("\033[%dm  \033[0m", code);
}

void rosetta_theme_print_badge(const char *text)
{
    if (text == NULL) return;
    if (!colors_enabled) {
        printf("[%s]", text);
        return;
    }
    printf("\033[48;2;185;34;34m\033[38;2;255;242;242m %s \033[0m", text);
}

static double linear_channel(unsigned char value)
{
    double channel = (double)value / 255.0;
    return channel <= 0.03928 ? channel / 12.92 : pow((channel + 0.055) / 1.055, 2.4);
}

static double luminance(const unsigned char rgb[3])
{
    return 0.2126 * linear_channel(rgb[0]) + 0.7152 * linear_channel(rgb[1]) +
           0.0722 * linear_channel(rgb[2]);
}

double rosetta_contrast_ratio(const unsigned char fg[3], const unsigned char bg[3])
{
    double first = luminance(fg);
    double second = luminance(bg);
    if (first < second) { double swap = first; first = second; second = swap; }
    return (first + 0.05) / (second + 0.05);
}

static int list_themes(void)
{
    const RosettaTheme *active = rosetta_theme_active();
    puts("Available themes:");
    for (size_t i = 0; i < rosetta_theme_count(); ++i) {
        const RosettaTheme *theme = &themes[i];
        printf("%c %-14s %s\n", theme == active ? '*' : ' ', theme->name, theme->description);
    }
    if (!colors_enabled)
        puts("Colours are off for this output (NO_COLOR is set or output is not a terminal).");
    return 0;
}

static int preview_theme(void)
{
    const RosettaTheme *theme = rosetta_theme_active();
    printf("Theme: %s\n", theme->name);
    const RosettaLabel labels[] = {ROSETTA_LABEL_COMMITTED, ROSETTA_LABEL_MODIFIED,
                                  ROSETTA_LABEL_STAGED, ROSETTA_LABEL_UNTRACKED};
    const char *names[] = {"committed", "modified", "staged", "untracked"};
    for (size_t i = 0; i < sizeof(labels) / sizeof(labels[0]); ++i)
        printf("  %s[%s]%s example.txt\n", rosetta_theme_label(labels[i]), names[i], rosetta_theme_reset());
    if (!colors_enabled)
        puts("Colours are off for this output (NO_COLOR is set or output is not a terminal).");
    return 0;
}

int rosetta_theme_command(const char *root, const char *argument)
{
    (void)rosetta_theme_init(root);
    if (argument == NULL || strcmp(argument, "list") == 0) return list_themes();
    if (strcmp(argument, "preview") == 0) return preview_theme();
    const RosettaTheme *theme = rosetta_theme_by_name(argument);
    if (theme == NULL) {
        printf("I don't know a theme called '%s'. Choose one of these:\n", argument);
        (void)list_themes();
        return 1;
    }
    if (root == NULL) {
        active_theme = theme;
        session_theme_pinned = 1;
        printf("Theme set to '%s' for this session.\n", theme->name);
        return 0;
    }
    if (rosetta_config_set(root, "theme", theme->name) != 0) {
        fprintf(stderr, "Could not save the theme choice. Check that .rosetta/config is writable.\n");
        return 1;
    }
    (void)rosetta_theme_init(root);
    printf("Theme set to '%s'.\n", theme->name);
    return 0;
}
