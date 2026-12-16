#define _POSIX_C_SOURCE 200809L

#include "config.h"

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <pwd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

static int config_path(const char *root, char *path, size_t capacity)
{
    int written = snprintf(path, capacity, "%s/.rosetta/config", root);
    return written >= 0 && (size_t)written < capacity ? 0 : -1;
}

static int write_all(int fd, const char *data, size_t length)
{
    while (length > 0) {
        ssize_t written = write(fd, data, length);
        if (written < 0 && errno == EINTR) continue;
        if (written <= 0) return -1;
        data += written;
        length -= (size_t)written;
    }
    return 0;
}

static int atomic_write(const char *path, const char *data, size_t length)
{
    char temporary[PATH_MAX];
    int written = snprintf(temporary, sizeof(temporary), "%s.tmp.XXXXXX", path);
    if (written < 0 || (size_t)written >= sizeof(temporary)) return -1;
    int fd = mkstemp(temporary);
    if (fd < 0) return -1;
    int result = write_all(fd, data, length);
    if (result == 0 && fsync(fd) != 0) result = -1;
    if (close(fd) != 0) result = -1;
    if (result == 0 && rename(temporary, path) != 0) result = -1;
    if (result != 0) (void)unlink(temporary);
    return result;
}

static int read_whole(const char *path, char **data, size_t *length)
{
    FILE *file = fopen(path, "rb");
    if (file == NULL) return -1;
    size_t size = 0, capacity = 256;
    char *buffer = malloc(capacity);
    if (buffer == NULL) { (void)fclose(file); return -1; }
    for (;;) {
        if (size == capacity) {
            capacity *= 2;
            char *grown = realloc(buffer, capacity);
            if (grown == NULL) { free(buffer); (void)fclose(file); return -1; }
            buffer = grown;
        }
        size_t got = fread(buffer + size, 1, capacity - size, file);
        size += got;
        if (got == 0) break;
    }
    if (ferror(file) || fclose(file) != 0) { free(buffer); return -1; }
    *data = buffer;
    *length = size;
    return 0;
}

static int hex_value(char digit)
{
    if (digit >= '0' && digit <= '9') return digit - '0';
    if (digit >= 'a' && digit <= 'f') return digit - 'a' + 10;
    if (digit >= 'A' && digit <= 'F') return digit - 'A' + 10;
    return -1;
}

static int decode_hex(const char *hex, char **text)
{
    size_t length = strlen(hex);
    if (length % 2 != 0) return -1;
    char *decoded = malloc(length / 2 + 1);
    if (decoded == NULL) return -1;
    for (size_t i = 0; i < length; i += 2) {
        int high = hex_value(hex[i]);
        int low = hex_value(hex[i + 1]);
        if (high < 0 || low < 0) { free(decoded); return -1; }
        decoded[i / 2] = (char)((high << 4) | low);
    }
    decoded[length / 2] = '\0';
    *text = decoded;
    return 0;
}

static int append_hex(char **buffer, size_t *length, size_t *capacity, const char *text)
{
    static const char digits[] = "0123456789abcdef";
    size_t needed = strlen(text) * 2;
    while (*length + needed + 1 > *capacity) {
        *capacity *= 2;
        char *grown = realloc(*buffer, *capacity);
        if (grown == NULL) return -1;
        *buffer = grown;
    }
    for (const unsigned char *p = (const unsigned char *)text; *p != '\0'; ++p) {
        (*buffer)[(*length)++] = digits[*p >> 4];
        (*buffer)[(*length)++] = digits[*p & 0xF];
    }
    (*buffer)[*length] = '\0';
    return 0;
}

int rosetta_config_get(const char *root, const char *key, char *value, size_t capacity)
{
    if (root == NULL || key == NULL || value == NULL || capacity == 0) return -1;
    char path[PATH_MAX];
    if (config_path(root, path, sizeof(path)) != 0) return -1;
    char *data;
    size_t length;
    if (read_whole(path, &data, &length) != 0) return -1;
    char *copy = malloc(length + 1);
    if (copy == NULL) { free(data); return -1; }
    memcpy(copy, data, length);
    copy[length] = '\0';
    free(data);
    int found = -1;
    char *line = copy;
    while (line != NULL && *line != '\0') {
        char *newline = strchr(line, '\n');
        if (newline != NULL) *newline = '\0';
        if (strncmp(line, key, strlen(key)) == 0 && line[strlen(key)] == ' ') {
            char *decoded = NULL;
            if (decode_hex(line + strlen(key) + 1, &decoded) == 0) {
                snprintf(value, capacity, "%s", decoded);
                free(decoded);
                found = 0;
            }
        }
        line = newline != NULL ? newline + 1 : NULL;
    }
    free(copy);
    return found;
}

int rosetta_config_set(const char *root, const char *key, const char *value)
{
    if (root == NULL || key == NULL || value == NULL) return -1;
    char path[PATH_MAX];
    if (config_path(root, path, sizeof(path)) != 0) return -1;
    char *existing = NULL;
    size_t length = 0;
    if (read_whole(path, &existing, &length) != 0) {
        existing = malloc(1);
        if (existing == NULL) return -1;
        existing[0] = '\0';
        length = 0;
    }
    size_t value_capacity = strlen(value) * 2 + 1;
    size_t encoded_length = 0;
    char *encoded = malloc(value_capacity);
    if (encoded == NULL) { free(existing); return -1; }
    encoded[0] = '\0';
    if (append_hex(&encoded, &encoded_length, &value_capacity, value) != 0) {
        free(encoded);
        free(existing);
        return -1;
    }
    char prefix[160];
    int prefix_length = snprintf(prefix, sizeof(prefix), "%s ", key);
    if (prefix_length < 0 || (size_t)prefix_length >= sizeof(prefix)) {
        free(encoded);
        free(existing);
        return -1;
    }
    size_t capacity = length + strlen(encoded) + (size_t)prefix_length + 4;
    char *buffer = malloc(capacity);
    if (buffer == NULL) { free(encoded); free(existing); return -1; }
    size_t used = 0;
    char *line = existing;
    char *end = existing + length;
    while (line < end) {
        char *newline = memchr(line, '\n', (size_t)(end - line));
        size_t line_length = newline != NULL ? (size_t)(newline - line) : (size_t)(end - line);
        int matches = line_length >= (size_t)prefix_length &&
                      memcmp(line, prefix, (size_t)prefix_length) == 0;
        if (!matches) {
            memcpy(buffer + used, line, line_length);
            used += line_length;
            buffer[used++] = '\n';
        }
        line = newline != NULL ? newline + 1 : end;
    }
    memcpy(buffer + used, prefix, (size_t)prefix_length);
    used += (size_t)prefix_length;
    memcpy(buffer + used, encoded, encoded_length);
    used += encoded_length;
    buffer[used++] = '\n';
    int result = atomic_write(path, buffer, used);
    free(buffer);
    free(encoded);
    free(existing);
    return result;
}

int rosetta_config_get_id(const char *root, const char *key, unsigned long *value)
{
    char text[64];
    if (rosetta_config_get(root, key, text, sizeof(text)) != 0) return -1;
    char *end;
    errno = 0;
    unsigned long parsed = strtoul(text, &end, 10);
    if (errno != 0 || *end != '\0') return -1;
    *value = parsed;
    return 0;
}

int rosetta_config_set_id(const char *root, const char *key, unsigned long value)
{
    char text[32];
    snprintf(text, sizeof(text), "%lu", value);
    return rosetta_config_set(root, key, text);
}

int rosetta_config_author(const char *root, char *name, size_t capacity)
{
    if (rosetta_config_get(root, "author", name, capacity) == 0) return 0;
    const char *user = getenv("USER");
    if (user == NULL || user[0] == '\0') {
        struct passwd *entry = getpwuid(getuid());
        user = entry != NULL && entry->pw_name != NULL ? entry->pw_name : "unknown";
    }
    snprintf(name, capacity, "%s", user);
    return 0;
}

int rosetta_config_owner(const char *root, uid_t *owner)
{
    unsigned long value;
    if (rosetta_config_get_id(root, "owner", &value) != 0) return -1;
    *owner = (uid_t)value;
    return 0;
}

int rosetta_config_set_owner(const char *root, uid_t owner)
{
    return rosetta_config_set_id(root, "owner", (unsigned long)owner);
}
