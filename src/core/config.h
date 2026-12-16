#ifndef ROSETTA_CONFIG_H
#define ROSETTA_CONFIG_H

#include <stddef.h>
#include <sys/types.h>

/*
 * .rosetta/config stores small key/value pairs. Values are hex-encoded so a
 * name or message can contain any byte.
 */
int rosetta_config_get(const char *root, const char *key, char *value, size_t capacity);
int rosetta_config_set(const char *root, const char *key, const char *value);
int rosetta_config_get_id(const char *root, const char *key, unsigned long *value);
int rosetta_config_set_id(const char *root, const char *key, unsigned long value);

int rosetta_config_author(const char *root, char *name, size_t capacity);
int rosetta_config_owner(const char *root, uid_t *owner);
int rosetta_config_set_owner(const char *root, uid_t owner);

#endif
