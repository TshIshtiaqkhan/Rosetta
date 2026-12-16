#ifndef ROSETTA_JOBS_H
#define ROSETTA_JOBS_H

#include <stddef.h>

/*
 * Background commit queue. Jobs are stored under .rosetta/jobs/ and are run
 * in ascending id order, which is the order they were queued (FIFO).
 */
int rosetta_jobs_enqueue(const char *root, const char *message, unsigned long *id);
int rosetta_jobs_run(const char *root);
int rosetta_jobs_list(const char *root);
int rosetta_jobs_summary(const char *root, size_t *queued, size_t *running);
int rosetta_commit_background(const char *root, const char *message);

#endif
