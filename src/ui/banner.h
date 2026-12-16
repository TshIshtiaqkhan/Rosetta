#ifndef ROSETTA_BANNER_H
#define ROSETTA_BANNER_H

/*
 * Prints the startup banner (logo, cobra art, project panel, color swatches,
 * and status bar) when stdout is a terminal, quiet is 0, and NO_COLOR is unset.
 * Below 80 columns, only the compact project info panel is shown.
 */
void rosetta_banner_print(int quiet, int animate);

#endif
