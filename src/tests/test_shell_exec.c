#define _POSIX_C_SOURCE 200809L
#include "../cli/shell_exec.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static char last_vcs[256];

static int fake_vcs(int argc, char **argv)
{
    last_vcs[0] = '\0';
    for (int i = 0; i < argc; ++i) {
        strncat(last_vcs, argv[i], sizeof(last_vcs) - strlen(last_vcs) - 1);
        if (i + 1 < argc) strncat(last_vcs, " ", sizeof(last_vcs) - strlen(last_vcs) - 1);
    }
    if (strcmp(argv[0], "fail") == 0) return 7;
    return 0;
}

static int fake_is_command(const char *word)
{
    return strcmp(word, "log") == 0 || strcmp(word, "fail") == 0;
}

static const RosettaShellHooks hooks = {fake_vcs, fake_is_command};

static int run(const char *line, int last)
{
    int want_exit = 0;
    return rosetta_shell_run(line, &hooks, last, &want_exit);
}

static void read_file(const char *path, char *buffer, size_t capacity)
{
    FILE *file = fopen(path, "r");
    assert(file != NULL);
    size_t used = fread(buffer, 1, capacity - 1, file);
    buffer[used] = '\0';
    fclose(file);
}

int main(void)
{
    char directory[] = "/tmp/rosetta-shell-test.XXXXXX";
    assert(mkdtemp(directory) != NULL);
    assert(chdir(directory) == 0);
    char text[512];

    /* redirection and append */
    assert(run("echo one > out.txt", 0) == 0);
    assert(run("echo two >> out.txt", 0) == 0);
    read_file("out.txt", text, sizeof(text));
    assert(strcmp(text, "one\ntwo\n") == 0);

    /* input redirection and a pipe */
    assert(run("cat < out.txt | tr a-z A-Z > upper.txt", 0) == 0);
    read_file("upper.txt", text, sizeof(text));
    assert(strcmp(text, "ONE\nTWO\n") == 0);

    /* three-stage pipeline */
    assert(run("printf 'a\\nb\\na\\n' | grep a | wc -l > count.txt", 0) == 0);
    read_file("count.txt", text, sizeof(text));
    assert(atoi(text) == 2);

    /* stderr redirection */
    assert(run("ls no-such-file 2> err.txt", 0) != 0);
    read_file("err.txt", text, sizeof(text));
    assert(strstr(text, "no-such-file") != NULL);
    assert(run("ls no-such-file > both.txt 2>&1", 0) != 0);
    read_file("both.txt", text, sizeof(text));
    assert(strstr(text, "no-such-file") != NULL);

    /* exit status of the last stage, &&, ||, ; */
    assert(run("true", 5) == 0);
    assert(run("false", 0) == 1);
    assert(run("false && echo no > skipped.txt", 0) == 1);
    assert(access("skipped.txt", F_OK) != 0);
    assert(run("false || echo yes > ran.txt", 0) == 0);
    assert(access("ran.txt", F_OK) == 0);
    assert(run("true && false || true", 0) == 0);
    assert(run("false ; true", 0) == 0);
    assert(run("false ; echo $? > code.txt", 0) == 0);
    read_file("code.txt", text, sizeof(text));
    assert(atoi(text) == 1);

    /* quoting, variables, globs */
    assert(setenv("ROSETTA_TEST_VAR", "value", 1) == 0);
    assert(run("echo \"a   b\" 'c $ROSETTA_TEST_VAR' $ROSETTA_TEST_VAR ${ROSETTA_TEST_VAR}x > q.txt", 0) == 0);
    read_file("q.txt", text, sizeof(text));
    assert(strcmp(text, "a   b c $ROSETTA_TEST_VAR value valuex\n") == 0);
    assert(run("touch g1.dat g2.dat", 0) == 0);
    assert(run("ls g*.dat | wc -l > g.txt", 0) == 0);
    read_file("g.txt", text, sizeof(text));
    assert(atoi(text) == 2);
    assert(run("echo 'g*.dat' > lit.txt", 0) == 0);
    read_file("lit.txt", text, sizeof(text));
    assert(strcmp(text, "g*.dat\n") == 0);

    /* built-ins run in the shell itself */
    assert(run("cd /tmp", 0) == 0);
    char here[256];
    assert(getcwd(here, sizeof(here)) != NULL && strcmp(here, "/tmp") == 0);
    assert(run("cd /definitely/not/here", 0) == 1);
    assert(chdir(directory) == 0);
    int want_exit = 0;
    assert(rosetta_shell_run("exit 4", &hooks, 0, &want_exit) == 4 && want_exit == 1);
    want_exit = 0;
    assert(rosetta_shell_run("quit", &hooks, 9, &want_exit) == 9 && want_exit == 1);
    want_exit = 0;
    assert(rosetta_shell_run("true && exit 2 ; echo no > after-exit.txt", &hooks, 0, &want_exit) == 2 && want_exit == 1);
    assert(access("after-exit.txt", F_OK) != 0);

    /* Rosetta commands: prefix, legacy words, pipelines */
    assert(run("rosetta log --limit 3", 0) == 0);
    assert(strcmp(last_vcs, "log --limit 3") == 0);
    assert(run("rosetta", 0) == 0);
    assert(strcmp(last_vcs, "help") == 0);
    assert(run("rosetta fail", 0) == 7);
    assert(run("some plain english words", 0) == 0);
    assert(strcmp(last_vcs, "some plain english words") == 0);
    assert(run("rosetta log | cat > vcs.txt", 0) == 0);
    assert(run("log > vcs2.txt", 0) == 0);
    assert(run("what's changed here", 0) == 0);
    assert(strcmp(last_vcs, "what's changed here") == 0);

    /* errors */
    assert(run("nosuchprogram | cat", 0) == 0); /* last stage decides */
    assert(run("cat | nosuchprogram", 0) == 127);
    assert(run("echo hi >", 0) == 2);
    assert(run("| cat", 0) == 2);
    assert(run("echo a &&", 0) == 2);
    assert(run("echo a & echo b", 0) == 2);
    assert(run("echo \"open", 0) == 2);
    assert(run("   ", 3) == 3);

    printf("shell_exec tests passed\n");
    return 0;
}
