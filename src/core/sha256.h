#ifndef ROSETA_SHA256_H
#define ROSETA_SHA256_H

#include <stddef.h>
#include <stdint.h>

typedef struct {
    uint32_t state[8];
    uint64_t bit_count;
    unsigned char block[64];
    size_t block_length;
} RosetaSha256;

void roseta_sha256_init(RosetaSha256 *ctx);
void roseta_sha256_update(RosetaSha256 *ctx, const void *data, size_t length);
void roseta_sha256_final(RosetaSha256 *ctx, unsigned char digest[32]);
void roseta_sha256_hex(const unsigned char digest[32], char hex[65]);

#endif
