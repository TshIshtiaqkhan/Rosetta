#ifndef ROSETTA_COMPRESS_H
#define ROSETTA_COMPRESS_H

#include <stddef.h>

/*
 * Run-length encoding for stored objects. rosetta_pack() only compresses when
 * the encoded form is smaller, so incompressible data is stored verbatim.
 * rosetta_unpack() accepts both packed and legacy raw object files.
 */
int rosetta_pack(const unsigned char *data, size_t length, unsigned char **out, size_t *out_length);
int rosetta_unpack(const unsigned char *data, size_t length, unsigned char **out, size_t *out_length);

#endif
