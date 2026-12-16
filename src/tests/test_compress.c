#include "../core/compress.h"

#include <assert.h>
#include <stdlib.h>
#include <string.h>

static void expect_roundtrip(const unsigned char *data, size_t length)
{
    unsigned char *packed = NULL;
    size_t packed_length = 0;
    assert(rosetta_pack(data, length, &packed, &packed_length) == 0);
    assert(packed != NULL);

    unsigned char *plain = NULL;
    size_t plain_length = 0;
    assert(rosetta_unpack(packed, packed_length, &plain, &plain_length) == 0);
    assert(plain_length == length);
    assert(length == 0 || memcmp(plain, data, length) == 0);

    free(packed);
    free(plain);
}

int main(void)
{
    /* A long run must actually shrink. */
    unsigned char runs[10000];
    memset(runs, 'x', sizeof(runs));
    unsigned char *packed = NULL;
    size_t packed_length = 0;
    assert(rosetta_pack(runs, sizeof(runs), &packed, &packed_length) == 0);
    assert(packed_length < sizeof(runs) / 4);
    free(packed);
    expect_roundtrip(runs, sizeof(runs));

    /* Incompressible data is stored raw and still round-trips. */
    unsigned char noisy[256];
    for (size_t i = 0; i < sizeof(noisy); ++i) noisy[i] = (unsigned char)(i * 37 + i / 3);
    assert(rosetta_pack(noisy, sizeof(noisy), &packed, &packed_length) == 0);
    assert(packed_length == sizeof(noisy));
    assert(memcmp(packed, noisy, sizeof(noisy)) == 0);
    free(packed);
    expect_roundtrip(noisy, sizeof(noisy));

    /* Legacy raw objects (no magic header) are accepted by unpack. */
    unsigned char *plain = NULL;
    size_t plain_length = 0;
    assert(rosetta_unpack(noisy, sizeof(noisy), &plain, &plain_length) == 0);
    assert(plain_length == sizeof(noisy) && memcmp(plain, noisy, sizeof(noisy)) == 0);
    free(plain);

    /* Empty content is legal. */
    expect_roundtrip((const unsigned char *)"", 0);

    /* Truncated packed data is rejected rather than read out of bounds. */
    assert(rosetta_pack(runs, sizeof(runs), &packed, &packed_length) == 0);
    assert(rosetta_unpack(packed, packed_length - 1, &plain, &plain_length) != 0);
    free(packed);

    return 0;
}
