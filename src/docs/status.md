# Project Status

## Current

Phases 1 (Foundation), 2 (Usability), 3 (Reliability), and 4 (Advanced Version Control) are complete. The CLI keeps the Phase 1 core as the single execution path: `init`, `add`, `remove`, `commit -m`, `log`, and `tree` behave as before, and every later interface maps onto those same operations.

Phase 2 adds:

- `help` with a plain-English explanation and example for every command, plus `help <command>`.
- Plain-English command phrases with ordered rules, slot extraction, an in-house hash-table synonym table, and Levenshtein fuzzy matching (distance 2).
- Guided mode: unknown interactive input asks yes/no questions; destructive requests such as "delete everything" are refused with an explanation.
- `find` with `--larger-than`, `--smaller-than`, `--modified-within`, and `--status`.
- `tree --depth N`, `--size`, `--status`, and `--json`.
- `status`, `log --limit N`, and `commit --dry-run` in either option order.
- Readline interactive mode with persistent history (`.roseta/history`), command/option/file completion, quoted arguments, and fuzzy confirmation.
- Plain-English success explanations for every command.

Phase 3 adds:

- `lock.c` — `flock`-based repository lock with a bounded wait; concurrent commits serialize and time out with `EBUSY` instead of corrupting state.
- `undo.c` / `undo --dry-run` — snapshot stack of `.roseta/index` and `.roseta/refs/HEAD`, pushed after every successful `add`, `remove`, `commit`, `checkout`, and `merge`; restores the last one with a plain-English label.
- `jobs.c` / `commit --background` — queued commit records drained by a detached runner in ascending ID order (FIFO), with queued/running/done/failed status.
- `jobs` — lists background jobs in the order they will run.
- Checksum verification on every object read; corrupted objects are rejected rather than used.

Phase 4 adds:

- `diff [file] [--staged]` — LCS line diff against the last save or the index, with binary detection and whole-tree mode.
- `size [--sort]` — per-snapshot bytes with deduplicated totals across snapshots.
- `branch`, `checkout`, `merge` — named refs under `refs/heads/`, current-branch tracking, merge-base walk, and a three-way merge that refuses conflicts without writing.
- `gc` — mark-and-sweep over HEAD, branch refs, undo snapshots and the journal; only unreferenced objects and commits are removed.
- `compress.c` — RLE packing with a magic header and raw fallback, so legacy objects stay readable.
- `mmap()` reads for large objects.
- `login` / `whoami` and an author recorded on each commit.
- Read-only (`0400`) commit files.
- `allocator.c`, `lru.c` — first-fit free-list allocator over a 1 MiB arena and an LRU raw-commit cache backed by it.
- `status --memory` — arena size, in-use/free blocks, fragmentation, cache hits/misses, and allocator error count.
- `config.c` — hex key/value settings storing `author` and `owner`.
- Ownership check — commits fail with `EPERM` when the configured owner differs from the current UID (root is exempt).

Phrases for later phases (`doctor`, `autosave`, `theme`) are recognized and answered with the phase that will provide them, so no input ends in a bare "command not found".

## Verification

- `make clean all test` — passed with `-Wall -Wextra -Werror`, all C unit tests and Phases 1–4 integration tests.
- `make SANITIZE=1 clean all test` — passed with AddressSanitizer and UndefinedBehaviorSanitizer, including the interactive pseudo-terminal test.
- Valgrind — zero errors and no definite leaks for `log`, `size --sort`, `status --memory`, `gc`, `branch`, `whoami`, and `merge`.
- `test_phase1.py` covers SHA-256 vectors, FIFO queue order, hash-table collisions/resizing, object read-back, deduplication, staging/status transitions, deletions, transaction recovery, newest-first history, unsafe paths, help, dry-run, and tree flags.
- `test_phase2.py` covers help, every `find` filter, tree flags, status, plain-English size/age/status queries, named init, note extraction, fuzzy command and phrase matching, `log --limit`, both dry-run orders, later-phase explanations, destructive refusal, nested paths in JSON and status output, depth-limited status reporting, reserved command names, nonsense input, `init` flag rejection, and an interactive pseudo-terminal session with history persistence.
- `test_parser.c` covers size/age parsing (including spaced units), Levenshtein distance, ordered phrase rules, synonyms, slots, whole-phrase fuzzy matching, and the reserved-command phase table.
- `test_phase3.py` covers dry-run undo, undo of staging and commits, background commit child process, FIFO `jobs` ordering and history order, lock contention without corruption, and corrupted-object rejection.
- `test_phase4.py` covers authors, diff (working and staged, then clean), RLE shrinking, large binary read-back, `size` totals and sorting, read-only commits, memory report and its plain-English phrase, ownership refusal, GC reachability and orphan removal, branch create/list/switch, clean three-way merge, conflict refusal with no change, and missing-branch errors.
- `test_allocator.c`, `test_lru.c`, and `test_compress.c` cover free-list split/coalesce, double-free detection, `calloc`/`realloc` semantics, LRU eviction/hit/miss counting, RLE round-trips, raw fallback, and truncated-input rejection.

## Review fixes

Two review passes on Phase 2 found six correctness bugs. All are fixed, and each fix is covered by a test that was confirmed to fail against the unfixed code.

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

- `roseta_commit_preview` duplicates the parent-plus-queue overlay from `roseta_commit`. CLI dispatch recovers before either path, so this does not change current behavior. Consider extracting shared snapshot-building logic when the commit write path is revisited.

Phase 2 edge checks now reject empty `--depth=` values and report directory sizes as `null` in JSON / omit byte totals in text; only regular-file sizes are displayed.

## Phase 1 PRD audit

- F1.1–F1.7 workflows are implemented and covered: init, add, commit metadata/ID, newest-first log, status tree, SHA-256 content hashing, and deduplication.
- The full `init → edit → add → commit → log → tree` cycle is tested; object bytes can be read back and hash-verified.
- The OS/DSA mapping includes all Phase 1 features: `log` maps to persistent commit metadata and parent-pointer traversal; staging uses the in-house FIFO queue; multi-file object dedup uses the in-house hash table over the durable SHA-256 object store.

## Phase 2 PRD audit

- F2.1 plain-English commands: ordered rules plus synonyms, exercised from the CLI and interactive mode.
- F2.2 fuzzy matching: Levenshtein distance 2 for command names and phrases; short words require distance 1 to avoid false matches.
- F2.3 help: one-line explanation and example per command.
- F2.4 `--dry-run`: `commit` shows added/changed/removed counts and leaves index and HEAD untouched. `undo --dry-run` previews the top undo label and changes nothing.
- F2.5 tree flags: `--depth`, `--size`, `--status`, and `--json`, with consistent text/JSON status filtering.
- F2.6 Readline: persistent history, command/option/file completion, quoting, Ctrl-D.
- F2.7 explanations: every successful command prints a plain-English result.
- F2.8 guided mode: yes/no decision tree, destructive refusal, and fuzzy confirmation.
- F2.9 synonym table: in-house hash map storing a command index, built once and freed at exit.
- F2.10 plain-English file queries: size, age, and status queries map to `find`; later-phase intents return a phase message.
- F2.11 `find`: all four filters, size and status output, and a clear "no matches" message.
- Appendix A: every Phase 2 phrase maps to its listed command; later-phase phrases produce an explicit deferral instead of a wrong command.

## Phase 3 PRD audit

- F3.1 lock file: every mutating command takes `flock` on `.roseta/lock` with a bounded wait; a blocked commit returns an error and leaves `HEAD`/index unchanged.
- F3.2 crash-recovery journal: `.roseta/commit.txn` records the old index and old/new `HEAD`; `roseta_recover` finishes or rolls back on the next command.
- F3.3 background commit: `commit --background` forks a detached runner that executes the normal locked commit path; progress is recorded in the job record.
- F3.4 job queue / `jobs`: jobs are numbered and drained in ascending ID order, and `jobs` lists queued, running, and finished entries in that order.
- F3.5 checksums on read-back: object reads decompress, recompute SHA-256, and reject mismatches.
- F3.6 undo: index and `HEAD` snapshots are pushed after successful mutations; `undo` restores the top snapshot and prints what it undid, and `undo --dry-run` previews it.

## Phase 4 PRD audit

- F4.1 `diff`: added and removed lines are shown against the last save, or against the index with `--staged`; binary files are reported without dumping bytes.
- F4.2 `branch` and `merge`: branches are named refs, `checkout` switches `HEAD`, and `merge` performs a three-way merge from the common ancestor, refusing conflicts without writing.
- F4.3 LRU cache: recent raw commit records live in a capacity-8 LRU backed by the in-house allocator; hits and misses appear in `status --memory`.
- F4.4 garbage collection: mark-and-sweep from `HEAD`, branch refs, undo snapshots and the journal removes only unreferenced objects and commits.
- F4.5 compression: objects are RLE-packed when smaller; raw files without the magic header remain readable.
- F4.6 `mmap()` reads: objects at or above 64 KiB are read through `mmap()`, with a buffered fallback.
- F4.7 users and authors: `login` sets the author, `whoami` reads it, and every commit records it.
- F4.8 read-only commits: commit files are written atomically and then `chmod 0400`.
- F4.9 custom allocator: first-fit free-list allocator with split/coalesce, `calloc`, `realloc`, and double-free detection.
- F4.10 `status --memory`: reports arena bytes, in-use/free bytes and blocks, largest free block, fragmentation, cache stats, and allocator errors.
- F4.11 `size`: reports per-snapshot bytes and a deduplicated total, with `--sort`.
- F4.12 ownership check: `.roseta/config` stores the owner UID; a different non-root user cannot commit.

## Next

Phase 5 (Polish and Interface): terminal UI and themes, `doctor`, scheduled snapshots (`autosave --every`), `bench`, accessible color contrast and `NO_COLOR`, the mini shell (F5.14), and the optional TypeScript GUI. Keep the Phase 1–4 core and command layer as the shared execution path.
