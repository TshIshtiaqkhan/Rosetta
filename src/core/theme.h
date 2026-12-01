#ifndef ROSETA_THEME_H
#define ROSETA_THEME_H

#include <stddef.h>

/*
 * Colour themes. Every status label and UI colour comes from the active
 * palette, so no ANSI colour code is written outside this module.
 */
typedef enum {
    ROSETA_LABEL_COMMITTED,
    ROSETA_LABEL_MODIFIED,
    ROSETA_LABEL_STAGED,
    ROSETA_LABEL_UNTRACKED,
    ROSETA_LABEL_HEADER
} RosetaLabel;

typedef struct {
    const char *name;
    const char *description;
    unsigned char committed_rgb[3];
    unsigned char modified_rgb[3];
    unsigned char staged_rgb[3];
    unsigned char untracked_rgb[3];
    unsigned char header_rgb[3];
    unsigned char background_rgb[3];
    const char *committed;
    const char *modified;
    const char *staged;
    const char *untracked;
    const char *header;
    const char *reset;
} RosetaTheme;

/* Loads the saved theme and decides whether colour is allowed. */
int roseta_theme_init(const char *root);

const RosetaTheme *roseta_theme_active(void);
const char *roseta_theme_label(RosetaLabel label);
const char *roseta_theme_reset(void);
const char *roseta_theme_bold(void);
const char *roseta_theme_clear_screen(void);
const char *roseta_theme_hide_cursor(void);
const char *roseta_theme_show_cursor(void);

const RosetaTheme *roseta_theme_by_name(const char *name);
size_t roseta_theme_count(void);
const RosetaTheme *roseta_theme_at(size_t index);

/* WCAG 2.1 relative-luminance contrast ratio, from 1.0 to 21.0. */
double roseta_contrast_ratio(const unsigned char fg[3], const unsigned char bg[3]);

/* `theme`, `theme <name>`, `theme preview`, and `theme list`. */
int roseta_theme_command(const char *root, const char *argument);

#endif
