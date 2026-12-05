#define _XOPEN_SOURCE 700
#include "../core/config.h"
#include "../core/theme.h"

#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static void expect_contrast(const RosetaTheme *theme)
{
    const unsigned char *labels[] = {
        theme->committed_rgb, theme->modified_rgb, theme->staged_rgb,
        theme->untracked_rgb, theme->header_rgb,
    };
    for (size_t i = 0; i < sizeof(labels) / sizeof(labels[0]); ++i) {
        double ratio = roseta_contrast_ratio(labels[i], theme->background_rgb);
        if (ratio < 4.5) {
            fprintf(stderr, "theme %s label %zu has contrast %.2f\n", theme->name, i, ratio);
            assert(0);
        }
    }
}

int main(void)
{
    assert(roseta_theme_count() == 5);
    const char *const names[] = {"ocean", "forest", "sunset", "mono", "high-contrast"};
    for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); ++i) {
        const RosetaTheme *theme = roseta_theme_by_name(names[i]);
        assert(theme != NULL);
        assert(strcmp(theme->name, names[i]) == 0);
        assert(theme->committed[0] == '\033');
        assert(theme->reset[0] == '\033');
        expect_contrast(theme);
    }
    assert(roseta_theme_by_name("neon") == NULL);
    assert(roseta_theme_at(0) != NULL);
    assert(roseta_theme_at(roseta_theme_count()) == NULL);

    /* WCAG landmarks: identical colours are 1:1, black on white is 21:1. */
    unsigned char black[3] = {0, 0, 0};
    unsigned char white[3] = {255, 255, 255};
    assert(fabs(roseta_contrast_ratio(black, black) - 1.0) < 0.001);
    assert(fabs(roseta_contrast_ratio(black, white) - 21.0) < 0.01);
    assert(fabs(roseta_contrast_ratio(white, black) - 21.0) < 0.01);

    /* The chosen theme is stored in .roseta/config and read back. */
    char directory[] = "/tmp/roseta-theme-test.XXXXXX";
    char *root = mkdtemp(directory);
    assert(root != NULL);
    char meta[512];
    snprintf(meta, sizeof(meta), "%s/.roseta", root);
    assert(mkdir(meta, 0700) == 0);

    assert(roseta_config_set(root, "theme", "sunset") == 0);
    char saved[64];
    assert(roseta_config_get(root, "theme", saved, sizeof(saved)) == 0);
    assert(strcmp(saved, "sunset") == 0);

    assert(roseta_theme_init(root) == 0);
    assert(strcmp(roseta_theme_active()->name, "sunset") == 0);

    assert(roseta_config_set(root, "theme", "neon") == 0);
    assert(roseta_theme_init(root) == 0);
    assert(strcmp(roseta_theme_active()->name, "ocean") == 0);

    char config[600];
    snprintf(config, sizeof(config), "%s/config", meta);
    (void)unlink(config);
    assert(rmdir(meta) == 0);
    assert(rmdir(root) == 0);
    return 0;
}
