#define _POSIX_C_SOURCE 200809L
#include "parser.h"
#include "../core/hash_table.h"

#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

typedef struct {
    const char *phrase;
    const char *command;
    const char *phase;
} Synonym;

/*
 * Ordered plain-English synonym table. The phrase is the normalized form:
 * lower-case words separated by single spaces, with punctuation removed.
 * Lookup goes through the in-house hash table, so the cost is O(1) on average.
 */
static const Synonym synonyms[] = {
    {"save my work", "commit", NULL},
    {"show my history", "log", NULL},
    {"who saved this last", "log", NULL},
    {"show me the project tree", "tree", NULL},
    {"what changed since my last save", "status", NULL},
    {"make a new project", "init", NULL},
    {"show new files i havent saved yet", "find", NULL},
    {"show new files i have not saved yet", "find", NULL},
    {"go back to yesterdays version", "log", NULL},
    {"make it pretty", "theme", "Phase 5"},
    {"delete everything", "delete-everything", NULL},
    {"what is waiting to run", "jobs", NULL},
    {"show my background jobs", "jobs", NULL},
    {"compare my file with the last save", "diff", NULL},
    {"show what changed in my file", "diff", NULL},
    {"undo my last save", "undo", NULL},
    {"undo that", "undo", NULL},
    {"is my project healthy", "doctor", "Phase 5"},
    {"check my project for problems", "doctor", "Phase 5"},
    {"save a backup every 10 minutes", "autosave", "Phase 5"},
    {"turn off auto save", "autosave", "Phase 5"},
    {"how much memory is roseta using", "status-memory", NULL},
    {"how much space is my project using", "size", NULL},
    {"show my biggest folders", "size", NULL},
    {"show my disk usage", "size", NULL},
    {"clean up unused files", "gc", NULL},
    {"who am i", "whoami", NULL},
    {"make the colors easier to read", "theme", "Phase 5"},
    {"turn off colors", "theme", "Phase 5"},
    {"show me the color themes", "theme", "Phase 5"},
};

static RosetaHashTable synonym_table;
static int synonym_table_ready;
static int synonym_table_failed;

static const char *const command_names[] = {
    "init", "add", "remove", "commit", "log", "tree", "status", "find", "help",
    "undo", "jobs", "diff", "size", "branch", "checkout", "merge", "gc", "login", "whoami"
};

/*
 * Commands the PRD assigns to a later phase. These are matched exactly, before
 * any fuzzy matching, so a future command name is reported as such instead of
 * drifting into a real command ("theme" is distance 2 from "tree").
 */
typedef struct {
    const char *name;
    const char *phase;
} ReservedCommand;

static const ReservedCommand reserved_commands[] = {
    {"doctor", "Phase 5"},
    {"autosave", "Phase 5"},
    {"theme", "Phase 5"},
};

const char *roseta_reserved_phase(const char *name)
{
    if (name == NULL) return NULL;
    for (size_t i = 0; i < sizeof(reserved_commands) / sizeof(reserved_commands[0]); ++i)
        if (strcmp(name, reserved_commands[i].name) == 0) return reserved_commands[i].phase;
    return NULL;
}

typedef struct {
    const char *word;
    const char *command;
} Keyword;

/*
 * Only commands that exist today belong here: the fuzzy fallback must never
 * return a name that execute_intent() cannot handle.
 */
static const Keyword keywords[] = {
    {"history", "log"},
    {"save", "commit"},
    {"project", "init"},
    {"tree", "tree"},
    {"files", "find"},
    {"file", "find"},
    {"changed", "status"},
    {"show", "tree"},
};

void roseta_parser_cleanup(void)
{
    if (!synonym_table_ready) return;
    roseta_hash_table_free(&synonym_table);
    synonym_table_ready = 0;
}

static void synonym_table_build(void)
{
    if (synonym_table_ready || synonym_table_failed) return;
    roseta_hash_table_init(&synonym_table);
    for (size_t i = 0; i < sizeof(synonyms) / sizeof(synonyms[0]); ++i) {
        if (roseta_hash_table_insert_value(&synonym_table, synonyms[i].phrase, (int)i) != 0) {
            roseta_hash_table_free(&synonym_table);
            synonym_table_failed = 1;
            return;
        }
    }
    synonym_table_ready = 1;
    atexit(roseta_parser_cleanup);
}

static const Synonym *synonym_lookup(const char *phrase)
{
    synonym_table_build();
    if (!synonym_table_ready) return NULL;
    int index;
    if (!roseta_hash_table_get(&synonym_table, phrase, &index)) return NULL;
    if (index < 0 || (size_t)index >= sizeof(synonyms) / sizeof(synonyms[0])) return NULL;
    return &synonyms[index];
}

int roseta_parse_size(const char *text, unsigned long long *bytes)
{
    if (text == NULL || bytes == NULL) return -1;
    const char *cursor = text;
    while (isspace((unsigned char)*cursor)) cursor++;
    if (*cursor == '\0' || *cursor == '-') return -1;
    errno = 0;
    char *end;
    unsigned long long value = strtoull(cursor, &end, 10);
    if (errno != 0 || end == cursor) return -1;
    while (isspace((unsigned char)*end)) end++;
    size_t unit_length = 0;
    while (end[unit_length] != '\0' && !isspace((unsigned char)end[unit_length])) unit_length++;
    const char *after_unit = end + unit_length;
    while (isspace((unsigned char)*after_unit)) after_unit++;
    if (*after_unit != '\0') return -1;
    unsigned long long multiplier = 1;
    if (unit_length == 1 && strncasecmp(end, "b", 1) == 0) multiplier = 1;
    else if (unit_length == 2 && strncasecmp(end, "kb", 2) == 0) multiplier = 1024ULL;
    else if (unit_length == 2 && strncasecmp(end, "mb", 2) == 0) multiplier = 1024ULL * 1024ULL;
    else if (unit_length == 2 && strncasecmp(end, "gb", 2) == 0) multiplier = 1024ULL * 1024ULL * 1024ULL;
    else if (unit_length != 0) return -1;
    if (value > ULLONG_MAX / multiplier) return -1;
    *bytes = value * multiplier;
    return 0;
}

int roseta_parse_age(const char *text, time_t now, time_t *modified_after)
{
    if (text == NULL || modified_after == NULL) return -1;
    const char *cursor = text;
    while (isspace((unsigned char)*cursor)) cursor++;
    if (*cursor == '\0' || *cursor == '-') return -1;
    errno = 0;
    char *end;
    unsigned long long value = strtoull(cursor, &end, 10);
    if (errno != 0 || end == cursor) return -1;
    while (isspace((unsigned char)*end)) end++;
    size_t unit_length = 0;
    while (end[unit_length] != '\0' && !isspace((unsigned char)end[unit_length])) unit_length++;
    const char *after_unit = end + unit_length;
    while (isspace((unsigned char)*after_unit)) after_unit++;
    if (*after_unit != '\0' || unit_length != 1) return -1;
    unsigned long long multiplier;
    if (end[0] == 'd' || end[0] == 'D') multiplier = 86400ULL;
    else if (end[0] == 'h' || end[0] == 'H') multiplier = 3600ULL;
    else return -1;
    if (value > ULLONG_MAX / multiplier) return -1;
    unsigned long long seconds = value * multiplier;
    if (seconds > (unsigned long long)LLONG_MAX || (long long)now < LLONG_MIN + (long long)seconds) return -1;
    *modified_after = now - (time_t)seconds;
    return 0;
}

int roseta_levenshtein(const char *left, const char *right)
{
    size_t left_length = strlen(left), right_length = strlen(right);
    int *previous = malloc((right_length + 1) * sizeof(*previous));
    int *current = malloc((right_length + 1) * sizeof(*current));
    if (previous == NULL || current == NULL) { free(previous); free(current); return INT_MAX; }
    for (size_t j = 0; j <= right_length; ++j) previous[j] = (int)j;
    for (size_t i = 1; i <= left_length; ++i) {
        current[0] = (int)i;
        for (size_t j = 1; j <= right_length; ++j) {
            int deletion = previous[j] + 1;
            int insertion = current[j - 1] + 1;
            int substitution = previous[j - 1] + (tolower((unsigned char)left[i - 1]) != tolower((unsigned char)right[j - 1]));
            int best = deletion < insertion ? deletion : insertion;
            current[j] = substitution < best ? substitution : best;
        }
        int *swap = previous; previous = current; current = swap;
    }
    int distance = previous[right_length];
    free(previous);
    free(current);
    return distance;
}

static void normalize(const char *input, char *output, size_t capacity)
{
    size_t used = 0;
    int pending_space = 0;
    while (*input != '\0' && used + 1 < capacity) {
        unsigned char value = (unsigned char)*input++;
        if (isalnum(value)) {
            if (pending_space && used > 0 && used + 1 < capacity) output[used++] = ' ';
            output[used++] = (char)tolower(value);
            pending_space = 0;
        } else if (isspace(value) || value == '?' || value == ',' || value == '.') pending_space = 1;
    }
    output[used] = '\0';
}

static void set_command(RosetaIntent *intent, const char *command, const char *phase)
{
    intent->command = command;
    intent->unavailable_phase = phase;
}

static void set_argument(RosetaIntent *intent, const char *text)
{
    while (isspace((unsigned char)*text)) text++;
    size_t length = strlen(text);
    while (length > 0 && isspace((unsigned char)text[length - 1])) length--;
    if (length >= sizeof(intent->argument)) length = sizeof(intent->argument) - 1;
    memcpy(intent->argument, text, length);
    intent->argument[length] = '\0';
    intent->has_argument = length > 0;
}

static int starts_with(const char *text, const char *prefix)
{
    return strncmp(text, prefix, strlen(prefix)) == 0;
}

/*
 * Match a lower-case prefix word by word against the original text, so the
 * remainder keeps its capitalisation and punctuation. Returns the remainder.
 */
static int prefix_remainder(const char *text, const char *prefix, const char **rest)
{
    const char *cursor = text;
    const char *word = prefix;
    while (*word != '\0') {
        while (*word == ' ') word++;
        if (*word == '\0') break;
        const char *word_start = word;
        while (*word != '\0' && *word != ' ') word++;
        size_t word_length = (size_t)(word - word_start);
        while (isspace((unsigned char)*cursor)) cursor++;
        if (strncasecmp(cursor, word_start, word_length) != 0) return 0;
        cursor += word_length;
        if (*cursor != '\0' && !isspace((unsigned char)*cursor)) return 0;
    }
    while (isspace((unsigned char)*cursor)) cursor++;
    *rest = cursor;
    return 1;
}

static unsigned int word_number(const char *word)
{
    static const char *const words[] = {"zero", "one", "two", "three", "four", "five", "six", "seven", "eight", "nine"};
    for (unsigned int i = 0; i < sizeof(words) / sizeof(words[0]); ++i)
        if (strcmp(word, words[i]) == 0) return i;
    return UINT_MAX;
}

static int parse_tree_tail(const char *tail, RosetaIntent *intent)
{
    char copy[256];
    size_t length = strlen(tail);
    if (length >= sizeof(copy)) return 0;
    memcpy(copy, tail, length + 1);
    char *save = NULL;
    int saw_depth_word = 0;
    for (char *word = strtok_r(copy, " ", &save); word != NULL; word = strtok_r(NULL, " ", &save)) {
        if (strcmp(word, "deep") == 0 || strcmp(word, "the") == 0) continue;
        if (strncmp(word, "level", 5) == 0) continue;
        if (strcmp(word, "with") == 0) {
            char *next = strtok_r(NULL, " ", &save);
            if (next != NULL && strncmp(next, "size", 4) == 0) { intent->show_size = 1; continue; }
            return 0;
        }
        unsigned int number = word_number(word);
        if (number == UINT_MAX && isdigit((unsigned char)word[0])) {
            char *end;
            errno = 0;
            unsigned long parsed = strtoul(word, &end, 10);
            if (errno != 0 || *end != '\0' || parsed > 128) return 0;
            number = (unsigned int)parsed;
        }
        if (number != UINT_MAX && !saw_depth_word) {
            intent->depth = number;
            intent->has_depth = 1;
            saw_depth_word = 1;
            continue;
        }
        return 0;
    }
    set_command(intent, "tree", NULL);
    return 1;
}

static int parse_file_query(const char *tail, int larger, RosetaIntent *intent)
{
    unsigned long long bytes;
    if (roseta_parse_size(tail, &bytes) != 0) return 0;
    if (larger) { intent->find.has_larger_than = 1; intent->find.larger_than = bytes; }
    else { intent->find.has_smaller_than = 1; intent->find.smaller_than = bytes; }
    set_command(intent, "find", NULL);
    return 1;
}

int roseta_parse_plain_english(const char *text, RosetaIntent *intent)
{
    if (text == NULL || intent == NULL) return 0;
    memset(intent, 0, sizeof(*intent));

    char normalized[2048];
    normalize(text, normalized, sizeof(normalized));
    if (normalized[0] == '\0') return 0;

    /* Exact phrases that also need a slot or a flag. */
    if (strcmp(normalized, "who saved this last") == 0) {
        set_command(intent, "log", NULL);
        intent->has_limit = 1;
        intent->limit = 1;
        return 1;
    }
    if (strcmp(normalized, "show new files i havent saved yet") == 0 ||
        strcmp(normalized, "show new files i have not saved yet") == 0) {
        intent->find.status = "untracked";
        set_command(intent, "find", NULL);
        return 1;
    }
    if (strcmp(normalized, "show me files i changed today") == 0) {
        if (roseta_parse_age("1d", time(NULL), &intent->find.modified_after) != 0) return 0;
        intent->find.has_modified_after = 1;
        set_command(intent, "find", NULL);
        return 1;
    }
    if (strcmp(normalized, "show files i changed this week") == 0) {
        if (roseta_parse_age("7d", time(NULL), &intent->find.modified_after) != 0) return 0;
        intent->find.has_modified_after = 1;
        set_command(intent, "find", NULL);
        return 1;
    }

    /* Prefixes with a value at the end. */
    static const char *const greater_prefixes[] = {
        "show me files greater than ", "which files are bigger than ",
        "show me files bigger than ", "show files larger than "
    };
    for (size_t i = 0; i < sizeof(greater_prefixes) / sizeof(greater_prefixes[0]); ++i)
        if (starts_with(normalized, greater_prefixes[i]))
            return parse_file_query(normalized + strlen(greater_prefixes[i]), 1, intent);
    static const char *const smaller_prefixes[] = {
        "show files smaller than ", "show me files smaller than ", "which files are smaller than "
    };
    for (size_t i = 0; i < sizeof(smaller_prefixes) / sizeof(smaller_prefixes[0]); ++i)
        if (starts_with(normalized, smaller_prefixes[i]))
            return parse_file_query(normalized + strlen(smaller_prefixes[i]), 0, intent);

    const char *remainder;
    if (prefix_remainder(text, "save my work with the note", &remainder)) {
        set_command(intent, "commit", NULL);
        set_argument(intent, remainder);
        return 1;
    }
    if (prefix_remainder(text, "make a new project called", &remainder)) {
        set_command(intent, "init", NULL);
        set_argument(intent, remainder);
        return 1;
    }
    if (strcmp(normalized, "show the tree") == 0 || starts_with(normalized, "show the tree "))
        return parse_tree_tail(normalized + strlen("show the tree"), intent);

    const Synonym *synonym = synonym_lookup(normalized);
    if (synonym != NULL) {
        set_command(intent, synonym->command, synonym->phase);
        return 1;
    }
    return 0;
}

const char *roseta_fuzzy_command_name(const char *word)
{
    if (word == NULL || *word == '\0') return NULL;
    size_t length = strlen(word);
    int allowed = length >= 3 ? 2 : 1;
    const char *best = NULL;
    int best_distance = allowed + 1;
    for (size_t i = 0; i < sizeof(command_names) / sizeof(command_names[0]); ++i) {
        int distance = roseta_levenshtein(word, command_names[i]);
        if (distance < best_distance) { best_distance = distance; best = command_names[i]; }
    }
    return best;
}

static const char *fuzzy_keyword(const char *text)
{
    char copy[2048];
    size_t length = strlen(text);
    if (length >= sizeof(copy)) return NULL;
    memcpy(copy, text, length + 1);
    char *save = NULL;
    for (char *word = strtok_r(copy, " ", &save); word != NULL; word = strtok_r(NULL, " ", &save)) {
        for (size_t i = 0; i < sizeof(keywords) / sizeof(keywords[0]); ++i) {
            if (strcmp(word, keywords[i].word) == 0) return keywords[i].command;
            if (strlen(word) >= 4 && roseta_levenshtein(word, keywords[i].word) <= 1) return keywords[i].command;
        }
    }
    return NULL;
}

const char *roseta_fuzzy_phrase(const char *text)
{
    if (text == NULL) return NULL;
    char normalized[2048];
    normalize(text, normalized, sizeof(normalized));
    if (normalized[0] == '\0') return NULL;

    /*
     * Match the whole phrase, never a single word. Matching one word at a time
     * turned "blorp the widget" into "tree" (the -> tree, distance 2). A typo
     * in the command position is already handled by roseta_fuzzy_command_name.
     */
    size_t length = strlen(normalized);
    int limit = length <= 8 ? 2 : (length <= 16 ? 4 : 5);
    const char *best = NULL;
    int best_distance = limit + 1;
    for (size_t i = 0; i < sizeof(synonyms) / sizeof(synonyms[0]); ++i) {
        int distance = roseta_levenshtein(normalized, synonyms[i].phrase);
        if (distance < best_distance) { best_distance = distance; best = synonyms[i].command; }
    }
    if (best != NULL) return best;

    return fuzzy_keyword(normalized);
}
