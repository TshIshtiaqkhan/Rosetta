#ifndef ROSETA_CLI_PARSER_H
#define ROSETA_CLI_PARSER_H

#include <stddef.h>
#include <time.h>

#include "../core/repository.h"

#define ROSETA_INTENT_ARGUMENT 512

typedef struct {
    const char *command;
    char argument[ROSETA_INTENT_ARGUMENT];
    int has_argument;
    RosetaFindOptions find;
    unsigned int depth;
    int has_depth;
    int show_size;
    size_t limit;
    int has_limit;
    const char *unavailable_phase;
} RosetaIntent;

int roseta_parse_size(const char *text, unsigned long long *bytes);
int roseta_parse_age(const char *text, time_t now, time_t *modified_after);
int roseta_parse_plain_english(const char *text, RosetaIntent *intent);
int roseta_levenshtein(const char *left, const char *right);
const char *roseta_fuzzy_command_name(const char *word);
const char *roseta_fuzzy_phrase(const char *text);
const char *roseta_reserved_phase(const char *name);
void roseta_parser_cleanup(void);

#endif
