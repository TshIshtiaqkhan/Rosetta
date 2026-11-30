#ifndef ROSETA_COMPRESS_H
#define ROSETA_COMPRESS_H

#include <stddef.h>

/*
 * Run-length encoding for stored objects. roseta_pack() only compresses when
 * the encoded form is smaller, so incompressible data is stored verbatim.
 * roseta_unpack() accepts both packed and legacy raw object files.
 */
int roseta_pack(const unsigned char *data, size_t length, unsigned char **out, size_t *out_length);
int roseta_unpack(const unsigned char *data, size_t length, unsigned char **out, size_t *out_length);

#endif
