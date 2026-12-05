#ifndef ROSETA_GRAPH_H
#define ROSETA_GRAPH_H

#include <stddef.h>

/* `log --graph`: one line per reachable snapshot with branch labels. */
int roseta_log_graph(const char *root, size_t limit);

#endif
