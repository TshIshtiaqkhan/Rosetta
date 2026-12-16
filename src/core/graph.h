#ifndef ROSETTA_GRAPH_H
#define ROSETTA_GRAPH_H

#include <stddef.h>

/* `log --graph`: one line per reachable snapshot with branch labels. */
int rosetta_log_graph(const char *root, size_t limit);

#endif
