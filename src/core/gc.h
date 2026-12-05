#ifndef ROSETA_GC_H
#define ROSETA_GC_H

/*
 * Mark-and-sweep garbage collection. Reachable commits are marked from HEAD,
 * branch refs, undo snapshots and the recovery journal; objects referenced by
 * reachable commits, the index and undo snapshots are then kept.
 */
int roseta_gc(const char *root);

#endif
