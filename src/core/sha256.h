#ifndef ROSETTA_SHA256_H
#define ROSETTA_SHA256_H

#include <stddef.h>
#include <stdint.h>

typedef struct {
    uint32_t state[8];
    uint64_t bit_count;
    unsigned char block[64];
    size_t block_length;
} RosettaSha256;

void rosetta_sha256_init(RosettaSha256 *ctx);
void rosetta_sha256_update(RosettaSha256 *ctx, const void *data, size_t length);
void rosetta_sha256_final(RosettaSha256 *ctx, unsigned char digest[32]);
void rosetta_sha256_hex(const unsigned char digest[32], char hex[65]);

#endif
