#ifndef ROSETTA_CLI_PARSER_H
#define ROSETTA_CLI_PARSER_H

#include <stddef.h>
#include <time.h>

#include "../core/repository.h"

#define ROSETTA_INTENT_ARGUMENT 512

typedef struct {
    const char *command;
    char argument[ROSETTA_INTENT_ARGUMENT];
    int has_argument;
    RosettaFindOptions find;
    unsigned int depth;
    int has_depth;
    int show_size;
    size_t limit;
    int has_limit;
    const char *unavailable_phase;
} RosettaIntent;

int rosetta_parse_size(const char *text, unsigned long long *bytes);
int rosetta_parse_age(const char *text, time_t now, time_t *modified_after);
int rosetta_parse_plain_english(const char *text, RosettaIntent *intent);
int rosetta_levenshtein(const char *left, const char *right);
const char *rosetta_fuzzy_command_name(const char *word);
const char *rosetta_fuzzy_phrase(const char *text);
const char *rosetta_reserved_phase(const char *name);
void rosetta_parser_cleanup(void);

#endif
