#define _POSIX_C_SOURCE 200809L

#include "pager.h"

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

static const char *pager_command(void)
{
    const char *pager = getenv("PAGER");
    if (pager != NULL && pager[0] != '\0') return pager;
    return "less -FRX";
}

int rosetta_pager_begin(RosettaPager *pager)
{
    if (pager == NULL) return -1;
    memset(pager, 0, sizeof(*pager));
    pager->saved_stdout = -1;
    if (getenv("ROSETTA_NO_PAGER") != NULL) return 1;
    if (!isatty(STDOUT_FILENO)) return 1;

    const char *command = pager_command();
    if (strcmp(command, "less -FRX") == 0 && access("/usr/bin/less", X_OK) != 0 &&
        access("/bin/less", X_OK) != 0)
        return 1;

    int pipe_fds[2];
    if (pipe(pipe_fds) != 0) return -1;
    pid_t child = fork();
    if (child < 0) {
        (void)close(pipe_fds[0]);
        (void)close(pipe_fds[1]);
        return -1;
    }
    if (child == 0) {
        (void)close(pipe_fds[1]);
        if (dup2(pipe_fds[0], STDIN_FILENO) < 0) _exit(127);
        (void)close(pipe_fds[0]);
        execl("/bin/sh", "sh", "-c", command, (char *)NULL);
        _exit(127);
    }
    (void)close(pipe_fds[0]);
    fflush(stdout);
    int saved = dup(STDOUT_FILENO);
    if (saved < 0 || dup2(pipe_fds[1], STDOUT_FILENO) < 0) {
        if (saved >= 0) (void)close(saved);
        (void)close(pipe_fds[1]);
        (void)waitpid(child, NULL, 0);
        return -1;
    }
    (void)close(pipe_fds[1]);
    pager->active = 1;
    pager->saved_stdout = saved;
    pager->child = child;
    pager->old_sigpipe = signal(SIGPIPE, SIG_IGN);
    return 0;
}

int rosetta_pager_end(RosettaPager *pager)
{
    if (pager == NULL || !pager->active) return 0;
    fflush(stdout);
    (void)dup2(pager->saved_stdout, STDOUT_FILENO);
    (void)close(pager->saved_stdout);
    pager->saved_stdout = -1;
    (void)signal(SIGPIPE, pager->old_sigpipe);
    int status = 0;
    pid_t waited;
    do {
        waited = waitpid(pager->child, &status, 0);
    } while (waited < 0 && errno == EINTR);
    pager->active = 0;
    return waited < 0 ? -1 : 0;
}
