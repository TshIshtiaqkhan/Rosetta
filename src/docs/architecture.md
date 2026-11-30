# Roseta Architecture

## Overview

Roseta is a CLI-first version-control system. The CLI parses commands and calls a shared C core engine. Future interfaces, including the optional TypeScript GUI, use the same engine through the CLI's JSON interface; they do not access `.roseta/` directly.

## Source modules

- `src/core/` contains repository storage, SHA-256 hashing, staging, commits, filesystem status/tree traversal, `find` filtering, and commit history reads.
  - `lock.c` — `flock`-based repository lock with a bounded wait (`ROSETA_LOCK_TIMEOUT_MS`).
  - `undo.c` — snapshot stack of the index and `HEAD`, pushed by every mutating command.
  - `jobs.c` — FIFO background-commit queue and detached runner.
  - `diff.c` — LCS line diff, binary detection, staged and whole-tree modes.
  - `size.c` — per-snapshot deduplicated byte accounting.
  - `config.c` — hex-encoded key/value settings (`author`, `owner`).
  - `allocator.c` — first-fit free-list allocator over a 1 MiB arena.
  - `lru.c` — LRU cache of raw commit records.
  - `compress.c` — run-length encoding with a magic header and raw fallback.
  - `gc.c` — mark-and-sweep over commits, refs, undo snapshots and the index.
- `src/cli/parser.c` normalizes input, parses sizes and ages, applies ordered plain-English rules, looks up synonyms in an in-house hash table, and performs Levenshtein fuzzy matching.
- `src/cli/main.c` owns the command table, argument parsing, dispatch, guided mode, and the Readline shell. Direct command invocation and plain-English input share the same execution functions.
- `src/ui/` is reserved for later terminal UI and theme work.
- `src/tests/` contains unit and end-to-end tests.
- `gui/` is reserved for the optional TypeScript client.

## Repository data

A project stores Roseta metadata in `.roseta/`:

- `objects/` stores file content addressed by SHA-256 digest, so identical content is stored once. Content is RLE-packed when that is smaller; readers detect the magic header and fall back to raw legacy objects. Reads of large objects use `mmap()`. An in-house hash table tracks duplicate digests during one multi-file `add`.
- `commits/` stores immutable, read-only (`0400`) snapshots containing commit metadata and path-to-object mappings. Merge commits also record a second `merge` parent.
- `refs/HEAD` identifies the current commit. `refs/heads/<name>` stores branch heads, and `refs/current` names the checked-out branch (`main` is created on the first commit).
- `index` stores staged path-to-object mappings and deletion tombstones in FIFO order; the in-memory staging representation is an in-house circular queue.
- `commit.txn` temporarily stores the prior index and old/new HEAD IDs while a commit is published; startup commands use it to restore or finish the commit transition.
- `lock` is the advisory lock file used by every mutating command.
- `undo/` stores numbered index/HEAD snapshots and the stack top pointer.
- `jobs/` stores FIFO background job records, the next ID, and a runner lock.
- `config` stores the author name and repository owner UID.
- `history` stores Readline history for interactive sessions.

Metadata records use newline-delimited records with path, author, and message text encoded as hexadecimal, avoiding delimiter ambiguity for supported filenames and messages. Updates to mutable metadata are written to a temporary file in the same directory and published with `rename()`.

## Phase 1 data flow

1. `init` creates `.roseta/` and its storage directories.
2. `add <path>` validates a repository-relative path, hashes the exact bytes copied into a temporary object, validates existing objects before reuse, then enqueues or updates its path in the FIFO staging index. Multi-file `add` uses an in-house SHA-256-keyed hash table for per-invocation object deduplication.
3. `remove <path>` stages a deletion tombstone for a committed path or cancels a staged addition that has never been committed.
4. `commit -m <message>` overlays staged files and applies deletion tombstones, records author and timestamp, derives a SHA-256 commit ID from the serialized record, and publishes the commit with a temporary transaction marker around the index/`HEAD` updates.
5. `log` follows commit parent IDs from `HEAD` to list newest first; `log --limit N` stops after N commits.
6. `tree` traverses worktree files while excluding `.roseta/`, compares staged and committed content, and reports staged changes, modified working copies, missing tracked paths, committed, or untracked status. `--depth`, `--size`, `--status`, and `--json` control the output.

Object files are immutable after creation. The commit marker resolves the commit/index transition; `flock` on `.roseta/lock` serializes mutating commands.

## Phase 3 reliability flow

1. Every mutating operation acquires `.roseta/lock`; on timeout it returns `EBUSY` without writing.
2. `undo` restores the index and `HEAD` from the top snapshot on `.roseta/undo/`; `--dry-run` previews the label only. `add`, `remove`, `commit`, `checkout` and `merge` push a snapshot after they succeed.
3. `commit --background` writes a job record under `.roseta/jobs/` and forks a detached runner. The runner drains queued jobs in ascending ID order (FIFO), marks each running/done/failed, and calls the normal locked commit path.
4. `jobs` lists queued, running and finished jobs in the order they run.
5. Object and commit reads verify SHA-256 before returning data, so corruption is rejected rather than silently used.

## Phase 4 advanced flow

1. `diff` loads the `HEAD` snapshot and compares it with the working file or, with `--staged`, with the index using an in-house LCS line diff; binary content is reported without printing bytes.
2. `branch` creates `refs/heads/<name>`; `checkout` moves `HEAD`/`refs/current` and clears the index; a successful commit or merge advances the current branch pointer.
3. `merge` finds a common ancestor, compares base/ours/theirs per path, takes non-conflicting changes, refuses conflicts without writing, and publishes a commit whose `parent` is ours and whose `merge` parent is theirs.
4. `gc` marks commits reachable from HEAD, branch refs, undo snapshots and the journal, then marks objects referenced by those commits, the index and undo snapshots. It unlinks only unmarked objects and commits.
5. `size` deduplicates object digests across snapshots and reports per-snapshot and total bytes.
6. Commit records enter the process-local LRU (backed by the in-house allocator); `status --memory` reports allocator blocks/fragmentation and cache hits/misses.
7. `login`/`whoami` read and write the configured author; `owner` in `.roseta/config` gates commits to the owner (or root).

## Later phases

The current implementation does not include the terminal UI, themes, scheduled snapshots, `doctor`, `bench`, or the optional GUI. Those capabilities remain governed by Phase 5 of the PRD.

## Phase 2 command flow

1. Direct input is matched against the command table. `init`, `add`, `remove`, `commit`, `log`, `tree`, `status`, `find`, and `help` keep their explicit argument parsers.
2. Unknown input is joined into one phrase, normalized to lower-case words, and passed through ordered rules: exact flag-bearing phrases first, then size/age/status prefixes, then slot-bearing prefixes (`save my work with the note ...`, `make a new project called ...`), then the synonym hash table.
3. If no rule matches, fuzzy matching tries command names and known phrases with Levenshtein distance. A match is confirmed in interactive mode and announced in direct mode.
4. Guided mode handles remaining unknown interactive input with yes/no questions; destructive requests are refused.
5. Every path ultimately calls the Phase 1 core functions (`roseta_init`, `roseta_add_many`, `roseta_commit`, `roseta_commit_preview`, `roseta_log_limit`, `roseta_tree_with_options`, `roseta_find`, `roseta_remove`).
6. `status` is `tree --status`: staged, modified, deleted, and untracked entries, with a friendly message when nothing changed.

## Later phases

The current implementation does not include locking, recovery journals, background jobs, diff/merge, garbage collection, compression, custom allocation, access control, themes, TUI, or GUI. Those capabilities remain governed by the corresponding PRD phases.
