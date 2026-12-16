#define _POSIX_C_SOURCE 200809L

#include "compress.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

static const char magic[] = "ROSETTARLE1\n";
#define MAGIC_LENGTH (sizeof(magic) - 1)
#define HEADER_LENGTH (MAGIC_LENGTH + 8)
#define MAX_RUN 255

static void write_length(unsigned char *header, size_t length)
{
    for (size_t i = 0; i < 8; ++i) header[MAGIC_LENGTH + i] = (unsigned char)(length >> (56 - i * 8));
}

static size_t read_length(const unsigned char *header)
{
    size_t value = 0;
    for (size_t i = 0; i < 8; ++i) value = (value << 8) | header[MAGIC_LENGTH + i];
    return value;
}

static int pack_copy(const unsigned char *data, size_t length, unsigned char **out, size_t *out_length)
{
    unsigned char *copy = malloc(length == 0 ? 1 : length);
    if (copy == NULL) return -1;
    if (length > 0) memcpy(copy, data, length);
    *out = copy;
    *out_length = length;
    return 0;
}

int rosetta_pack(const unsigned char *data, size_t length, unsigned char **out, size_t *out_length)
{
    if (out == NULL || out_length == NULL || (data == NULL && length != 0)) return -1;
    size_t runs = 0;
    for (size_t i = 0; i < length;) {
        size_t run = 1;
        while (i + run < length && data[i + run] == data[i] && run < MAX_RUN) run++;
        runs++;
        i += run;
    }
    if (length == 0 || runs > (SIZE_MAX - HEADER_LENGTH) / 2 ||
        HEADER_LENGTH + runs * 2 >= length) {
        return pack_copy(data, length, out, out_length);
    }
    unsigned char *packed = malloc(HEADER_LENGTH + runs * 2);
    if (packed == NULL) return -1;
    memcpy(packed, magic, MAGIC_LENGTH);
    write_length(packed, length);
    size_t at = HEADER_LENGTH;
    for (size_t i = 0; i < length;) {
        size_t run = 1;
        while (i + run < length && data[i + run] == data[i] && run < MAX_RUN) run++;
        packed[at++] = (unsigned char)run;
        packed[at++] = data[i];
        i += run;
    }
    *out = packed;
    *out_length = at;
    return 0;
}

int rosetta_unpack(const unsigned char *data, size_t length, unsigned char **out, size_t *out_length)
{
    if (out == NULL || out_length == NULL || (data == NULL && length != 0)) return -1;
    if (length < HEADER_LENGTH || memcmp(data, magic, MAGIC_LENGTH) != 0)
        return pack_copy(data, length, out, out_length);
    size_t original = read_length(data);
    unsigned char *plain = malloc(original == 0 ? 1 : original);
    if (plain == NULL) return -1;
    size_t at = HEADER_LENGTH, produced = 0;
    while (at < length) {
        if (at + 1 >= length) { free(plain); return -1; }
        size_t run = data[at++];
        unsigned char value = data[at++];
        if (run == 0 || produced + run > original) { free(plain); return -1; }
        memset(plain + produced, value, run);
        produced += run;
    }
    if (produced != original) { free(plain); return -1; }
    *out = plain;
    *out_length = original;
    return 0;
}
