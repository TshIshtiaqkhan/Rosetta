# Roseta Architecture

## Overview

Roseta is a CLI-first version-control system. The CLI parses commands and calls a shared C core engine. Future interfaces, including the optional TypeScript GUI, use the same engine through the CLI's JSON interface; they do not access `.roseta/` directly.

## Source modules

- `src/core/` contains repository storage, SHA-256 hashing, staging, commits, and filesystem status/tree traversal.
- `src/cli/` contains command-line parsing, command dispatch, and user-facing output.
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

Metadata records use newline-delimited records with path, author, and message text encoded as hexadecimal, avoiding delimiter ambiguity for supported filenames and messages. Updates to mutable metadata are written to a temporary file in the same directory and published with `rename()`.

## Phase 1 data flow

1. `init` creates `.roseta/` and its storage directories.
2. `add <path>` validates a repository-relative path, hashes the exact bytes copied into a temporary object, validates existing objects before reuse, then enqueues or updates its path in the FIFO staging index. Multi-file `add` uses an in-house SHA-256-keyed hash table for per-invocation object deduplication.
3. `remove <path>` stages a deletion tombstone for a committed path or cancels a staged addition that has never been committed.
4. `commit -m <message>` overlays staged files and applies deletion tombstones, records author and timestamp, derives a SHA-256 commit ID from the serialized record, and publishes the commit with a temporary transaction marker around the index/`HEAD` updates.
5. `log` follows commit parent IDs from `HEAD` to list newest first.
6. `tree` traverses worktree files while excluding `.roseta/`, compares staged and committed content, and reports staged changes, modified working copies, missing tracked paths, committed, or untracked status.

Object files are immutable after creation. The commit marker only resolves the Phase 1 commit/index transition; general locking and crash-recovery journaling remain later-phase work.

## Later phases

The Phase 1 implementation does not include locking, recovery journals, background jobs, diff/merge, garbage collection, compression, custom allocation, access control, themes, TUI, or GUI. Those capabilities remain governed by the corresponding PRD phases.