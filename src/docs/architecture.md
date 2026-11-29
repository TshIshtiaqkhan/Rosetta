# Roseta Architecture

## Overview

Roseta is a CLI-first version-control system. The CLI parses commands and calls a shared C core engine. Future interfaces, including the optional TypeScript GUI, use the same engine through the CLI's JSON interface; they do not access `.roseta/` directly.

## Source modules

- `src/core/` contains repository storage, SHA-256 hashing, staging, commits, filesystem status/tree traversal, `find` filtering, and commit history reads.
- `src/cli/parser.c` normalizes input, parses sizes and ages, applies ordered plain-English rules, looks up synonyms in an in-house hash table, and performs Levenshtein fuzzy matching.
- `src/cli/main.c` owns the command table, argument parsing, dispatch, guided mode, and the Readline shell. Direct command invocation and plain-English input share the same execution functions.
- `src/ui/` is reserved for later terminal UI and theme work.
- `src/tests/` contains unit and end-to-end tests.
- `gui/` is reserved for the optional TypeScript client.

## Repository data

A project stores Roseta metadata in `.roseta/`:

- `objects/` stores file content addressed by SHA-256 digest, so identical content is stored once. An in-house hash table tracks duplicate digests during one multi-file `add`; the filesystem objects remain the durable store.
- `commits/` stores immutable snapshots containing commit metadata and path-to-object mappings.
- `refs/HEAD` identifies the current commit.
- `index` stores staged path-to-object mappings and deletion tombstones in FIFO order; the in-memory staging representation is an in-house circular queue.
- `commit.txn` temporarily stores the prior index and old/new HEAD IDs while a commit is published; startup commands use it to restore or finish the commit transition.
- `history` stores Readline history for interactive sessions.

Metadata records use newline-delimited records with path, author, and message text encoded as hexadecimal, avoiding delimiter ambiguity for supported filenames and messages. Updates to mutable metadata are written to a temporary file in the same directory and published with `rename()`.

## Phase 1 data flow

1. `init` creates `.roseta/` and its storage directories.
2. `add <path>` validates a repository-relative path, hashes the exact bytes copied into a temporary object, validates existing objects before reuse, then enqueues or updates its path in the FIFO staging index. Multi-file `add` uses an in-house SHA-256-keyed hash table for per-invocation object deduplication.
3. `remove <path>` stages a deletion tombstone for a committed path or cancels a staged addition that has never been committed.
4. `commit -m <message>` overlays staged files and applies deletion tombstones, records author and timestamp, derives a SHA-256 commit ID from the serialized record, and publishes the commit with a temporary transaction marker around the index/`HEAD` updates.
5. `log` follows commit parent IDs from `HEAD` to list newest first; `log --limit N` stops after N commits.
6. `tree` traverses worktree files while excluding `.roseta/`, compares staged and committed content, and reports staged changes, modified working copies, missing tracked paths, committed, or untracked status. `--depth`, `--size`, `--status`, and `--json` control the output.

Object files are immutable after creation. The commit marker only resolves the commit/index transition; general locking and crash-recovery journaling remain later-phase work.

## Phase 2 command flow

1. Direct input is matched against the command table. `init`, `add`, `remove`, `commit`, `log`, `tree`, `status`, `find`, and `help` keep their explicit argument parsers.
2. Unknown input is joined into one phrase, normalized to lower-case words, and passed through ordered rules: exact flag-bearing phrases first, then size/age/status prefixes, then slot-bearing prefixes (`save my work with the note ...`, `make a new project called ...`), then the synonym hash table.
3. If no rule matches, fuzzy matching tries command names and known phrases with Levenshtein distance. A match is confirmed in interactive mode and announced in direct mode.
4. Guided mode handles remaining unknown interactive input with yes/no questions; destructive requests are refused.
5. Every path ultimately calls the Phase 1 core functions (`roseta_init`, `roseta_add_many`, `roseta_commit`, `roseta_commit_preview`, `roseta_log_limit`, `roseta_tree_with_options`, `roseta_find`, `roseta_remove`).
6. `status` is `tree --status`: staged, modified, deleted, and untracked entries, with a friendly message when nothing changed.

## Later phases

The current implementation does not include locking, recovery journals, background jobs, diff/merge, garbage collection, compression, custom allocation, access control, themes, TUI, or GUI. Those capabilities remain governed by the corresponding PRD phases.
