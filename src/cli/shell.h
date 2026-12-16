#ifndef ROSETTA_SHELL_H
#define ROSETTA_SHELL_H

#include <stddef.h>

typedef struct {
    int (*is_rosetta_command)(const char *word);
    int (*is_plain_english)(const char *raw_line);
    int (*run_rosetta)(int argc, char **argv, int interactive, const char *raw_line);
} RosettaShellCallbacks;

/* Formats the interactive prompt, e.g. "rosetta (shop:main)> " or "rosetta> ". */
void rosetta_shell_prompt(char *buffer, size_t capacity);

/*
 * Runs the interactive shell loop until 'exit', 'quit', or EOF (Ctrl-D).
 * Returns the shell exit status (from `exit [code]` or the last command).
 */
int rosetta_shell_loop(int quiet, int animate, const RosettaShellCallbacks *callbacks);

#endif
