#ifndef ROSETA_JOBS_H
#define ROSETA_JOBS_H

#include <stddef.h>

/*
 * Background commit queue. Jobs are stored under .roseta/jobs/ and are run
 * in ascending id order, which is the order they were queued (FIFO).
 */
int roseta_jobs_enqueue(const char *root, const char *message, unsigned long *id);
int roseta_jobs_run(const char *root);
int roseta_jobs_list(const char *root);
int roseta_commit_background(const char *root, const char *message);

#endif
