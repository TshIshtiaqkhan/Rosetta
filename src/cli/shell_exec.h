#ifndef ROSETTA_SHELL_EXEC_H
#define ROSETTA_SHELL_EXEC_H

/*
 * Command-line engine for the interactive Rosetta shell.
 *
 * One input line may contain:
 *   quoting        'single'  "double"  \escape
 *   expansion      ~  $VAR  ${VAR}  $?  and globs (*.c, ?, [a-z])
 *   pipes          a | b | c
 *   redirection    < in   > out   >> out   2> err   2>> err   2>&1
 *   chaining       a && b    a || b    a ; b
 *
 * Every command word is resolved in this order:
 *   1. built-ins        cd, pwd, exit, quit
 *   2. "rosetta ..."    a Rosetta command (the words after "rosetta")
 *   3. a program found in PATH (or given with a '/')  -> fork + execvp
 *   4. anything else    handed to Rosetta's own parser (plain English,
 *                       typo matching, guided mode) when it is alone on the
 *                       line, otherwise "command not found" (status 127)
 *
 * Limits (kept simple on purpose): no background '&', no here-documents,
 * no word splitting of $VAR, and $? is read once per input line.
 */

typedef struct {
    /* Run a Rosetta command. Returns its exit status, or -2 to request exit. */
    int (*vcs)(int argc, char **argv);
    /* Returns non-zero when the word names a Rosetta command. */
    int (*is_command)(const char *word);
} RosettaShellHooks;

/*
 * Parse and run one line. last_status is the previous command's status (for
 * $? and a bare "exit"). Returns the status of the last command that ran.
 * Sets *want_exit to 1 when the shell should stop; the return value is then
 * the exit code.
 */
int rosetta_shell_run(const char *line, const RosettaShellHooks *hooks, int last_status, int *want_exit);

/* Ignore Ctrl-C and Ctrl-\ in the shell itself. Child commands get the defaults back. */
void rosetta_shell_install_signals(void);

/* Collect finished background children (for example the autosave daemon). */
void rosetta_shell_reap_children(void);

#endif
