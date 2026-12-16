#define _XOPEN_SOURCE 700
#include "../core/repository.h"
#include "../core/sha256.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static void digest_hex(const unsigned char *data, size_t length, char hash[65])
{
    RosettaSha256 context;
    unsigned char digest[32];
    rosetta_sha256_init(&context);
    rosetta_sha256_update(&context, data, length);
    rosetta_sha256_final(&context, digest);
    rosetta_sha256_hex(digest, hash);
}

int main(void)
{
    char temporary[] = "/tmp/rosetta-object-test.XXXXXX";
    char *root = mkdtemp(temporary);
    assert(root != NULL);
    assert(rosetta_init(root) == 0);
    char object_dir[4096];
    assert(snprintf(object_dir, sizeof(object_dir), "%s/.rosetta/objects", root) > 0);

    const unsigned char binary[] = {0, 1, 2, 0xff, '\n'};
    char hash[65], object_path[4096], directory_path[4096];
    digest_hex(binary, sizeof(binary), hash);
    assert(snprintf(object_path, sizeof(object_path), "%s/%s", object_dir, hash) > 0);
    FILE *object = fopen(object_path, "wb");
    assert(object != NULL);
    assert(fwrite(binary, 1, sizeof(binary), object) == sizeof(binary));
    assert(fclose(object) == 0);

    unsigned char *data = NULL;
    size_t length = 0;
    assert(rosetta_read_object(root, hash, &data, &length) == 0);
    assert(length == sizeof(binary) && memcmp(data, binary, length) == 0);
    free(data);
    assert(rosetta_read_object(root, "bad", &data, &length) != 0);
    assert(rosetta_read_object(root, "0000000000000000000000000000000000000000000000000000000000000000", &data, &length) != 0);
    char directory_hash[65];
    digest_hex((const unsigned char *)"directory", 9, directory_hash);
    assert(snprintf(directory_path, sizeof(directory_path), "%s/%s", object_dir, directory_hash) > 0);
    assert(mkdir(directory_path, 0700) == 0);
    assert(rosetta_read_object(root, directory_hash, &data, &length) != 0);
    assert(rmdir(directory_path) == 0);

    char empty_hash[65], empty_path[4096];
    digest_hex((const unsigned char *)"", 0, empty_hash);
    assert(snprintf(empty_path, sizeof(empty_path), "%s/%s", object_dir, empty_hash) > 0);
    object = fopen(empty_path, "wb");
    assert(object != NULL && fclose(object) == 0);
    assert(rosetta_read_object(root, empty_hash, &data, &length) == 0);
    assert(length == 0);
    free(data);

    object = fopen(object_path, "wb");
    assert(object != NULL);
    assert(fwrite("wrong", 1, 5, object) == 5);
    assert(fclose(object) == 0);
    assert(rosetta_read_object(root, hash, &data, &length) != 0);

    char path[4096];
    assert(snprintf(path, sizeof(path), "%s/%s", object_dir, hash) > 0);
    assert(unlink(path) == 0);
    assert(snprintf(path, sizeof(path), "%s/%s", object_dir, empty_hash) > 0);
    assert(unlink(path) == 0);
    assert(snprintf(path, sizeof(path), "%s/.rosetta/index", root) > 0);
    assert(unlink(path) == 0);
    assert(snprintf(path, sizeof(path), "%s/.rosetta/refs/HEAD", root) > 0);
    assert(unlink(path) == 0);
    assert(snprintf(path, sizeof(path), "%s/.rosetta/refs", root) > 0);
    assert(rmdir(path) == 0);
    assert(snprintf(path, sizeof(path), "%s/.rosetta/commits", root) > 0);
    assert(rmdir(path) == 0);
    assert(rmdir(object_dir) == 0);
    assert(snprintf(path, sizeof(path), "%s/.rosetta/config", root) > 0);
    assert(unlink(path) == 0);
    assert(snprintf(path, sizeof(path), "%s/.rosetta", root) > 0);
    assert(rmdir(path) == 0);
    assert(rmdir(root) == 0);
    return 0;
}
