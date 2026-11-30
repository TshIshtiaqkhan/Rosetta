#ifndef ROSETA_CONFIG_H
#define ROSETA_CONFIG_H

#include <stddef.h>
#include <sys/types.h>

/*
 * .roseta/config stores small key/value pairs. Values are hex-encoded so a
 * name or message can contain any byte.
 */
int roseta_config_get(const char *root, const char *key, char *value, size_t capacity);
int roseta_config_set(const char *root, const char *key, const char *value);
int roseta_config_get_id(const char *root, const char *key, unsigned long *value);
int roseta_config_set_id(const char *root, const char *key, unsigned long value);

int roseta_config_author(const char *root, char *name, size_t capacity);
int roseta_config_owner(const char *root, uid_t *owner);
int roseta_config_set_owner(const char *root, uid_t owner);

#endif
