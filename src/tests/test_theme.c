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

static void expect_contrast(const RosettaTheme *theme)
{
    const unsigned char *labels[] = {
        theme->committed_rgb, theme->modified_rgb, theme->staged_rgb,
        theme->untracked_rgb, theme->header_rgb,
    };
    for (size_t i = 0; i < sizeof(labels) / sizeof(labels[0]); ++i) {
        double ratio = rosetta_contrast_ratio(labels[i], theme->background_rgb);
        double shell_ratio = rosetta_contrast_ratio(labels[i], theme->shell_bg_rgb);
        if (ratio < 4.5 || shell_ratio < 4.5) {
            fprintf(stderr, "theme %s label %zu has contrast %.2f / %.2f\n",
                    theme->name, i, ratio, shell_ratio);
            assert(0);
        }
    }
}

int main(void)
{
    assert(rosetta_theme_count() == 5);
    const char *const names[] = {"ocean", "forest", "sunset", "mono", "high-contrast"};
    for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); ++i) {
        const RosettaTheme *theme = rosetta_theme_by_name(names[i]);
        assert(theme != NULL);
        assert(strcmp(theme->name, names[i]) == 0);
        assert(theme->committed[0] == '\033');
        assert(theme->reset[0] == '\033');
        expect_contrast(theme);
    }
    assert(rosetta_theme_by_name("neon") == NULL);
    assert(rosetta_theme_at(0) != NULL);
    assert(rosetta_theme_at(rosetta_theme_count()) == NULL);

    /* WCAG landmarks: identical colours are 1:1, black on white is 21:1. */
    unsigned char black[3] = {0, 0, 0};
    unsigned char white[3] = {255, 255, 255};
    assert(fabs(rosetta_contrast_ratio(black, black) - 1.0) < 0.001);
    assert(fabs(rosetta_contrast_ratio(black, white) - 21.0) < 0.01);
    assert(fabs(rosetta_contrast_ratio(white, black) - 21.0) < 0.01);

    /* The chosen theme is stored in .rosetta/config and read back. */
    char directory[] = "/tmp/rosetta-theme-test.XXXXXX";
    char *root = mkdtemp(directory);
    assert(root != NULL);
    char meta[512];
    snprintf(meta, sizeof(meta), "%s/.rosetta", root);
    assert(mkdir(meta, 0700) == 0);

    /* A repository without a saved theme starts on the default. */
    assert(rosetta_theme_init(root) == 0);
    assert(strcmp(rosetta_theme_active()->name, "high-contrast") == 0);

    assert(rosetta_config_set(root, "theme", "sunset") == 0);
    char saved[64];
    assert(rosetta_config_get(root, "theme", saved, sizeof(saved)) == 0);
    assert(strcmp(saved, "sunset") == 0);

    assert(rosetta_theme_init(root) == 0);
    assert(strcmp(rosetta_theme_active()->name, "sunset") == 0);

    assert(rosetta_config_set(root, "theme", "neon") == 0);
    assert(rosetta_theme_init(root) == 0);
    assert(strcmp(rosetta_theme_active()->name, "high-contrast") == 0);

    /* Outside any repository, listing and session theme switching work without failing. */
    assert(rosetta_theme_command(NULL, "list") == 0);
    assert(rosetta_theme_command(NULL, "forest") == 0);
    assert(strcmp(rosetta_theme_active()->name, "forest") == 0);
    assert(rosetta_theme_init(NULL) == 0);
    assert(strcmp(rosetta_theme_active()->name, "forest") == 0);

    char config[600];
    snprintf(config, sizeof(config), "%s/config", meta);
    (void)unlink(config);
    assert(rmdir(meta) == 0);
    assert(rmdir(root) == 0);
    return 0;
}
