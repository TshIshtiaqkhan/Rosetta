#ifndef ROSETTA_THEME_H
#define ROSETTA_THEME_H

#include <stddef.h>

/*
 * Colour themes. Every status label and UI colour comes from the active
 * palette, so no ANSI colour code is written outside this module.
 */
typedef enum {
    ROSETTA_LABEL_COMMITTED,
    ROSETTA_LABEL_MODIFIED,
    ROSETTA_LABEL_STAGED,
    ROSETTA_LABEL_UNTRACKED,
    ROSETTA_LABEL_HEADER
} RosettaLabel;

typedef struct {
    const char *name;
    const char *description;
    unsigned char committed_rgb[3];
    unsigned char modified_rgb[3];
    unsigned char staged_rgb[3];
    unsigned char untracked_rgb[3];
    unsigned char header_rgb[3];
    unsigned char background_rgb[3];
    unsigned char shell_bg_rgb[3];
    const char *committed;
    const char *modified;
    const char *staged;
    const char *untracked;
    const char *header;
    const char *reset;
} RosettaTheme;

/* Loads the saved theme and decides whether colour is allowed. */
int rosetta_theme_init(const char *root);

const RosettaTheme *rosetta_theme_active(void);
const char *rosetta_theme_label(RosettaLabel label);
const char *rosetta_theme_reset(void);
const char *rosetta_theme_bold(void);
const char *rosetta_theme_clear_screen(void);
const char *rosetta_theme_hide_cursor(void);
const char *rosetta_theme_show_cursor(void);
void rosetta_theme_cursor_up(unsigned int lines);
void rosetta_theme_enter_shell(void);
void rosetta_theme_leave_shell(void);

const char *rosetta_theme_ruby_accent(void);
const char *rosetta_theme_ruby_muted(void);
const char *rosetta_theme_ruby_text(void);
void rosetta_theme_print_pixel_pair(const unsigned char *top_rgb, const unsigned char *bot_rgb);
void rosetta_theme_print_ansi_block(int color_index);
void rosetta_theme_print_badge(const char *text);

const RosettaTheme *rosetta_theme_by_name(const char *name);
size_t rosetta_theme_count(void);
const RosettaTheme *rosetta_theme_at(size_t index);

/* WCAG 2.1 relative-luminance contrast ratio, from 1.0 to 21.0. */
double rosetta_contrast_ratio(const unsigned char fg[3], const unsigned char bg[3]);

/* `theme`, `theme <name>`, `theme preview`, and `theme list`. */
int rosetta_theme_command(const char *root, const char *argument);

#endif
