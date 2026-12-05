#ifndef ROSETA_DOCTOR_H
#define ROSETA_DOCTOR_H

/*
 * Checks the repository for missing objects, wrong hashes, broken refs,
 * interrupted commits and stale auto-save process files.
 * Returns 0 when everything is healthy, 1 when problems were found.
 */
int roseta_doctor(const char *root);

#endif
