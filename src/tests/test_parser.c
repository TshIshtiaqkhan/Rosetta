#include "../cli/parser.h"

#include <assert.h>
#include <limits.h>
#include <string.h>

static void expect_command(const char *phrase, const char *command)
{
    RosetaIntent intent;
    assert(roseta_parse_plain_english(phrase, &intent) == 1);
    assert(intent.command != NULL && strcmp(intent.command, command) == 0);
}

int main(void)
{
    unsigned long long size;
    assert(roseta_parse_size("10MB", &size) == 0 && size == 10ULL * 1024ULL * 1024ULL);
    assert(roseta_parse_size("10 MB", &size) == 0 && size == 10ULL * 1024ULL * 1024ULL);
    assert(roseta_parse_size("1KB", &size) == 0 && size == 1024ULL);
    assert(roseta_parse_size(" 2 gb ", &size) == 0 && size == 2ULL * 1024ULL * 1024ULL * 1024ULL);
    assert(roseta_parse_size("-1MB", &size) != 0);
    assert(roseta_parse_size("10XB", &size) != 0);
    assert(roseta_parse_size("999999999999999999999999GB", &size) != 0);

    time_t modified_after;
    assert(roseta_parse_age("7d", 1000000, &modified_after) == 0);
    assert(modified_after == 1000000 - (time_t)(7 * 86400));
    assert(roseta_parse_age("7 d", 1000000, &modified_after) == 0);
    assert(roseta_parse_age("7 D ", 1000000, &modified_after) == 0);
    assert(roseta_parse_age("3w", 1000000, &modified_after) != 0);

    assert(roseta_levenshtein("commit", "comit") == 1);
    assert(roseta_levenshtein("history", "hsitory") == 2);
    assert(roseta_levenshtein("commit", "xyzabc") > 2);

    RosetaIntent intent;

    assert(roseta_parse_plain_english("Show me files greater than 10 MB", &intent) == 1);
    assert(strcmp(intent.command, "find") == 0 && intent.find.has_larger_than &&
           intent.find.larger_than == 10ULL * 1024ULL * 1024ULL);

    assert(roseta_parse_plain_english("Show files smaller than 1 KB", &intent) == 1);
    assert(intent.find.has_smaller_than && intent.find.smaller_than == 1024ULL);

    assert(roseta_parse_plain_english("Which files are bigger than 500 KB?", &intent) == 1);
    assert(intent.find.has_larger_than && intent.find.larger_than == 500ULL * 1024ULL);

    assert(roseta_parse_plain_english("Show me files I changed today", &intent) == 1);
    assert(intent.find.has_modified_after);

    assert(roseta_parse_plain_english("Show files I changed this week", &intent) == 1);
    assert(intent.find.has_modified_after);

    assert(roseta_parse_plain_english("Show new files I haven't saved yet", &intent) == 1);
    assert(intent.find.status != NULL && strcmp(intent.find.status, "untracked") == 0);

    expect_command("Save my work", "commit");
    assert(roseta_parse_plain_english("Save my work with the note fixed login", &intent) == 1);
    assert(strcmp(intent.command, "commit") == 0 && intent.has_argument &&
           strcmp(intent.argument, "fixed login") == 0);
    assert(roseta_parse_plain_english("Save my work with the note Fixed Login!", &intent) == 1);
    assert(strcmp(intent.argument, "Fixed Login!") == 0);
    assert(roseta_parse_plain_english("Make a new project called shop", &intent) == 1);
    assert(strcmp(intent.command, "init") == 0 && intent.has_argument &&
           strcmp(intent.argument, "shop") == 0);
    assert(roseta_parse_plain_english("Make a new project called Shop", &intent) == 1);
    assert(strcmp(intent.argument, "Shop") == 0);
    expect_command("Show my history", "log");
    assert(roseta_parse_plain_english("Who saved this last?", &intent) == 1);
    assert(strcmp(intent.command, "log") == 0 && intent.has_limit && intent.limit == 1);
    expect_command("What changed since my last save?", "status");
    expect_command("Show me the project tree", "tree");

    assert(roseta_parse_plain_english("Show the tree two levels deep with sizes", &intent) == 1);
    assert(strcmp(intent.command, "tree") == 0 && intent.has_depth && intent.depth == 2 && intent.show_size);

    assert(roseta_parse_plain_english("make it pretty", &intent) == 1);
    assert(strcmp(intent.command, "theme") == 0 && intent.unavailable_phase == NULL);

    assert(roseta_parse_plain_english("delete everything", &intent) == 1);
    assert(strcmp(intent.command, "delete-everything") == 0);

    assert(roseta_parse_plain_english("What is waiting to run?", &intent) == 1);
    assert(strcmp(intent.command, "jobs") == 0 && intent.unavailable_phase == NULL);
    assert(roseta_parse_plain_english("Undo my last save", &intent) == 1);
    assert(strcmp(intent.command, "undo") == 0 && intent.unavailable_phase == NULL);

    assert(roseta_fuzzy_command_name("comit") != NULL &&
           strcmp(roseta_fuzzy_command_name("comit"), "commit") == 0);
    assert(roseta_fuzzy_command_name("ad") != NULL &&
           strcmp(roseta_fuzzy_command_name("ad"), "add") == 0);
    assert(roseta_fuzzy_command_name("it") == NULL);
    /* A typo in the command position is handled by roseta_fuzzy_command_name. */
    assert(roseta_fuzzy_phrase("comit my stuff") == NULL);
    assert(roseta_fuzzy_phrase("shwo my hsitory") != NULL &&
           strcmp(roseta_fuzzy_phrase("shwo my hsitory"), "log") == 0);
    assert(roseta_fuzzy_phrase("make it pretty") != NULL &&
           strcmp(roseta_fuzzy_phrase("make it pretty"), "theme") == 0);
    assert(roseta_fuzzy_phrase("make it preti") != NULL &&
           strcmp(roseta_fuzzy_phrase("make it preti"), "theme") == 0);
    assert(roseta_fuzzy_phrase("xyzabc qwerty") == NULL);
    /* Matching one word at a time turned this into "tree" ("the" -> "tree"). */
    assert(roseta_fuzzy_phrase("blorp the widget") == NULL);

    assert(roseta_reserved_phase("theme") == NULL);
    assert(roseta_reserved_phase("doctor") == NULL);
    assert(roseta_reserved_phase("autosave") == NULL);
    assert(roseta_reserved_phase("undo") == NULL);
    assert(roseta_reserved_phase("jobs") == NULL);
    assert(roseta_reserved_phase("diff") == NULL);
    assert(roseta_reserved_phase("size") == NULL);
    expect_command("compare my file with the last save", "diff");
    expect_command("how much space is my project using", "size");
    expect_command("clean up unused files", "gc");
    expect_command("who am i", "whoami");
    expect_command("how much memory is roseta using", "status-memory");
    assert(roseta_reserved_phase("commit") == NULL);
    assert(roseta_reserved_phase("tree") == NULL);

    roseta_parser_cleanup();
    return 0;
}
