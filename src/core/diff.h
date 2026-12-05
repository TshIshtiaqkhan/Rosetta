#ifndef ROSETA_DIFF_H
#define ROSETA_DIFF_H

/*
 * Line diff between the last saved snapshot and the working copy (or the
 * staging area with staged != 0). A NULL path diffs every tracked file.
 */
int roseta_diff(const char *root, const char *path, int staged);

#endif
