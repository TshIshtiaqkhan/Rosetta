# Project Status

## Current

Phase 1 (Foundation) and Phase 2 (Usability) are complete. The CLI keeps the Phase 1 core as the single execution path: `init`, `add`, `remove`, `commit -m`, `log`, and `tree` behave as before, and every Phase 2 interface maps onto those same operations.

Phase 2 adds:

- `help` with a plain-English explanation and example for every command, plus `help <command>`.
- Plain-English command phrases with ordered rules, slot extraction, an in-house hash-table synonym table, and Levenshtein fuzzy matching (distance 2).
- Guided mode: unknown interactive input asks yes/no questions; destructive requests such as "delete everything" are refused with an explanation.
- `find` with `--larger-than`, `--smaller-than`, `--modified-within`, and `--status`.
- `tree --depth N`, `--size`, `--status`, and `--json`.
- `status`, `log --limit N`, and `commit --dry-run` in either option order.
- Readline interactive mode with persistent history (`.roseta/history`), command/option/file completion, quoted arguments, and fuzzy confirmation.
- Plain-English success explanations for every command.

Phrases for later phases (`size`, `jobs`, `diff`, `undo`, `doctor`, `autosave`, `theme`, memory reports) are recognized and answered with the phase that will provide them, so no input ends in a bare "command not found". `undo --dry-run` remains deferred until Phase 3 introduces `undo` (F3.6).

## Verification

- `make clean all test` — passed with `-Wall -Wextra -Werror`.
- `make SANITIZE=1 clean all test` — passed with AddressSanitizer and UndefinedBehaviorSanitizer, including the interactive pseudo-terminal test.
- Valgrind — zero errors and no lost blocks for all five C unit tests and the Phase 2 Python integration test; Python retained reachable runtime allocations at exit.
- `test_phase1.py` covers SHA-256 vectors, FIFO queue order, hash-table collisions/resizing, object read-back, deduplication, staging/status transitions, deletions, transaction recovery, newest-first history, unsafe paths, help, dry-run, and tree flags.
- `test_phase2.py` covers help, every `find` filter, tree flags, status, plain-English size/age/status queries, named init, note extraction, fuzzy command and phrase matching, `log --limit`, both dry-run orders, later-phase explanations, destructive refusal, nested paths in JSON and status output, depth-limited status reporting, reserved command names, nonsense input, `init` flag rejection, and an interactive pseudo-terminal session with history persistence.
- `test_parser.c` covers size/age parsing (including spaced units), Levenshtein distance, ordered phrase rules, synonyms, slots, whole-phrase fuzzy matching, and the reserved-command phase table.

## Review fixes

Two review passes found six correctness bugs. All are fixed, and each fix is covered by a test that was confirmed to fail against the unfixed code.

Pass 1:

- `tree --json` and `tree --status` printed bare file names, so `a/notes.txt` and `b/notes.txt` both appeared as `notes.txt`. Both now print the repository-relative path; the indented text tree still shows the short name under its parent.
- `tree --status --depth N` printed "No changes since your last save." when the only change sat below the depth limit. It now prints "No changes within depth N." when a depth limit is active.

Pass 2:

- Commands that belong to a later phase (`undo`, `jobs`, `diff`, `size`, `doctor`, `autosave`, `theme`) exited 2 with no output. They now print the phase that will provide them and exit 0.
- `theme` ran `tree`: fuzzy matching accepted a distance-2 match without checking that the name was reserved.
- A nonsense phrase ran a command: `roseta_fuzzy_phrase` matched one word at a time, so "blorp the widget" became `tree` ("the" → "tree"). It now matches the whole phrase only; a typo in the command position is still handled by `roseta_fuzzy_command_name`.
- A near-miss synonym for a later phase (`make it preti` → `theme`) lost its phase because `roseta_fuzzy_phrase` returns only a command name. `execute_intent` now recovers the phase from the name instead of exiting silently.
- `init --help` created a directory named `--help`. `init` now rejects a flag where a project name belongs.

Known limitation:

- `roseta_commit_preview` duplicates the parent-plus-queue overlay from `roseta_commit`. CLI dispatch recovers before either path, so this does not change current behavior. Consider extracting shared snapshot-building logic when the commit write path is revisited for Phase 3 journaling.

Phase 2 edge checks now reject empty `--depth=` values and report directory sizes as `null` in JSON / omit byte totals in text; only regular-file sizes are displayed.


## Phase 1 PRD audit

- F1.1–F1.7 workflows are implemented and covered: init, add, commit metadata/ID, newest-first log, status tree, SHA-256 content hashing, and deduplication.
- The full `init → edit → add → commit → log → tree` cycle is tested; object bytes can be read back and hash-verified.
- The OS/DSA mapping includes all Phase 1 features: `log` maps to persistent commit metadata and parent-pointer traversal; staging uses the in-house FIFO queue; multi-file object dedup uses the in-house hash table over the durable SHA-256 object store.

## Phase 2 PRD audit

- F2.1 plain-English commands: ordered rules plus synonyms, exercised from the CLI and interactive mode.
- F2.2 fuzzy matching: Levenshtein distance 2 for command names and phrases; short words require distance 1 to avoid false matches.
- F2.3 help: one-line explanation and example per command.
- F2.4 `--dry-run`: `commit` shows added/changed/removed counts and leaves index and HEAD untouched. `undo --dry-run` is deferred with `undo` to Phase 3.
- F2.5 tree flags: `--depth`, `--size`, `--status`, and `--json`, with consistent text/JSON status filtering.
- F2.6 Readline: persistent history, command/option/file completion, quoting, Ctrl-D.
- F2.7 explanations: every successful command prints a plain-English result.
- F2.8 guided mode: yes/no decision tree, destructive refusal, and fuzzy confirmation.
- F2.9 synonym table: in-house hash map storing a command index, built once and freed at exit.
- F2.10 plain-English file queries: size, age, and status queries map to `find`; later-phase intents return a phase message.
- F2.11 `find`: all four filters, size and status output, and a clear "no matches" message.
- Appendix A: every Phase 2 phrase maps to its listed command; later-phase phrases produce an explicit deferral instead of a wrong command.

## Next

Phase 3 (Reliability): commit lock file, write-ahead recovery journal, FIFO background jobs and `jobs`, checksum verification on read, and `undo`. Keep the Phase 1/2 core and command layer as the shared execution path.
