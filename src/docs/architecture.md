# Rosetta Architecture

## Overview

Rosetta is a CLI-first version-control system. The CLI parses commands and calls a shared C core engine. Future interfaces, including the optional TypeScript GUI, use the same engine through the CLI's JSON interface; they do not access `.rosetta/` directly.

## Source modules

- `src/core/` contains repository storage, SHA-256 hashing, staging, commits, filesystem status/tree traversal, `find` filtering, and commit history reads.
  - `lock.c` — `flock`-based repository lock with a bounded wait (`ROSETTA_LOCK_TIMEOUT_MS`).
  - `undo.c` — snapshot stack of the index and `HEAD`, pushed by every mutating command.
  - `jobs.c` — FIFO background-commit queue and detached runner.
  - `diff.c` — LCS line diff, binary detection, staged and whole-tree modes.
  - `size.c` — per-snapshot deduplicated byte accounting.
  - `config.c` — hex-encoded key/value settings (`author`, `owner`, `theme`, `autosave`, `autosave_interval`).
  - `allocator.c` — first-fit free-list allocator over a 1 MiB arena.
  - `lru.c` — LRU cache of raw commit records.
  - `compress.c` — run-length encoding with a magic header and raw fallback.
  - `gc.c` — mark-and-sweep over commits, refs, undo snapshots and the index.
  - `theme.c` — five built-in palettes, WCAG contrast helper, `NO_COLOR`/TTY policy, and persistence in `.rosetta/config`. Every ANSI colour escape outside cursor control is defined here.
  - `doctor.c` — repository integrity checks: layout, object hash/missing-object checks, commit parents, refs, index, undo snapshots, journal, lock, stale auto-save PID, and author config.
  - `bench.c` — timed add-and-commit trials in a throwaway repository.
  - `graph.c` — lane-based ASCII `log --graph` with `HEAD`/branch labels.
  - `watch.c` — sorted worktree fingerprint (paths, modes, sizes, mtimes) used by `tree --watch` and auto-save; polling, because `inotify` headers are not available.
  - `autosave.c` — detached auto-save process, PID file, change detection, staging, and FIFO job submission.
- `src/cli/parser.c` normalizes input, parses sizes and ages, applies ordered plain-English rules, looks up synonyms in an in-house hash table, and performs Levenshtein fuzzy matching.
- `src/cli/shell.c` owns the interactive REPL, contextual `rosetta (<project>:<branch>)>` prompt, Readline history, command lists/chaining (`&&`, `||`, `;`), pipeline/redirection parsing (`|`, `<`, `>`, `>>`, `2>`), `fork()`/`execvp()`/`waitpid()` execution, shell built-ins (`cd`, `pwd`, `ls`, `exit`), and `SIGINT` handling.
- `src/cli/main.c` owns the command table, argument parsing, dispatch, guided mode, and Tab completion callbacks. Direct command invocation and plain-English input share the same execution functions.
- `src/ui/` contains `pager.c` (TTY-only `PAGER`/`less -FRX` wrapper), `tui.c` (three-panel terminal view built from captured core output, no ncurses), `banner.c` (startup banner with project panel, theme swatches, and status bar), and `banner_art.h` (ASCII logo and cobra frames).
- `src/tests/` contains unit and end-to-end tests.
- `gui/` is reserved for the optional TypeScript client.

## Repository data

A project stores Rosetta metadata in `.rosetta/`:

- `objects/` stores file content addressed by SHA-256 digest, so identical content is stored once. Content is RLE-packed when that is smaller; readers detect the magic header and fall back to raw legacy objects. Reads of large objects use `mmap()`. An in-house hash table tracks duplicate digests during one multi-file `add`.
- `commits/` stores immutable, read-only (`0400`) snapshots containing commit metadata and path-to-object mappings. Merge commits also record a second `merge` parent.
- `refs/HEAD` identifies the current commit. `refs/heads/<name>` stores branch heads, and `refs/current` names the checked-out branch (`main` is created on the first commit).
- `index` stores staged path-to-object mappings and deletion tombstones in FIFO order; the in-memory staging representation is an in-house circular queue.
- `commit.txn` temporarily stores the prior index and old/new HEAD IDs while a commit is published; startup commands use it to restore or finish the commit transition.
- `lock` is the advisory lock file used by every mutating command.
- `undo/` stores numbered index/HEAD snapshots and the stack top pointer.
- `jobs/` stores FIFO background job records, the next ID, and a runner lock.
- `config` stores the author name, repository owner UID, chosen theme, and auto-save settings.
- `autosave.pid` names the running auto-save process; `autosave.log` records its snapshot decisions.
- `history` stores Readline history for interactive sessions.

Metadata records use newline-delimited records with path, author, and message text encoded as hexadecimal, avoiding delimiter ambiguity for supported filenames and messages. Updates to mutable metadata are written to a temporary file in the same directory and published with `rename()`.

## Phase 1 data flow

1. `init` creates `.rosetta/` and its storage directories.
2. `add <path>` validates a repository-relative path, hashes the exact bytes copied into a temporary object, validates existing objects before reuse, then enqueues or updates its path in the FIFO staging index. Multi-file `add` uses an in-house SHA-256-keyed hash table for per-invocation object deduplication.
3. `remove <path>` stages a deletion tombstone for a committed path or cancels a staged addition that has never been committed.
4. `commit -m <message>` overlays staged files and applies deletion tombstones, records author and timestamp, derives a SHA-256 commit ID from the serialized record, and publishes the commit with a temporary transaction marker around the index/`HEAD` updates.
5. `log` follows commit parent IDs from `HEAD` to list newest first; `log --limit N` stops after N commits.
6. `tree` traverses worktree files while excluding `.rosetta/`, compares staged and committed content, and reports staged changes, modified working copies, missing tracked paths, committed, or untracked status. `--depth`, `--size`, `--status`, and `--json` control the output.

Object files are immutable after creation. The commit marker resolves the commit/index transition; `flock` on `.rosetta/lock` serializes mutating commands.

## Phase 3 reliability flow

1. Every mutating operation acquires `.rosetta/lock`; on timeout it returns `EBUSY` without writing.
2. `undo` restores the index and `HEAD` from the top snapshot on `.rosetta/undo/`; `--dry-run` previews the label only. `add`, `remove`, `commit`, `checkout` and `merge` push a snapshot after they succeed.
3. `commit --background` writes a job record under `.rosetta/jobs/` and forks a detached runner. The runner drains queued jobs in ascending ID order (FIFO), marks each running/done/failed, and calls the normal locked commit path.
4. `jobs` lists queued, running and finished jobs in the order they run.
5. Object and commit reads verify SHA-256 before returning data, so corruption is rejected rather than silently used.

## Phase 4 advanced flow

1. `diff` loads the `HEAD` snapshot and compares it with the working file or, with `--staged`, with the index using an in-house LCS line diff; binary content is reported without printing bytes.
2. `branch` creates `refs/heads/<name>`; `checkout` moves `HEAD`/`refs/current` and clears the index; a successful commit or merge advances the current branch pointer.
3. `merge` finds a common ancestor, compares base/ours/theirs per path, takes non-conflicting changes, refuses conflicts without writing, and publishes a commit whose `parent` is ours and whose `merge` parent is theirs.
4. `gc` marks commits reachable from HEAD, branch refs, undo snapshots and the journal, then marks objects referenced by those commits, the index and undo snapshots. It unlinks only unmarked objects and commits.
5. `size` deduplicates object digests across snapshots and reports per-snapshot and total bytes.
6. Commit records enter the process-local LRU (backed by the in-house allocator); `status --memory` reports allocator blocks/fragmentation and cache hits/misses.
7. `login`/`whoami` read and write the configured author; `owner` in `.rosetta/config` gates commits to the owner (or root).

## Phase 5 interface and polish flow

1. `theme [name|preview|list]` reads and writes the `theme` key in `.rosetta/config`; palettes are fixed in `theme.c`, and colour is emitted only when stdout is a TTY, `TERM` is not `dumb`, and `NO_COLOR`/`ROSETTA_NO_COLOR` are unset. The colour decision is made once against the real terminal so pager and TUI redirection do not disable it.
2. `doctor` checks the repository read-only, reports every problem it finds, and exits 1 when any problem exists. It never repairs or deletes anything.
3. `bench` creates a temporary repository, times add-plus-commit at 1 KB, 10 KB, 100 KB and 1 MB, prints a table, and removes the temporary tree.
4. `log --graph` walks parents from `HEAD`, keeps a lane array, prints one line per snapshot, and labels `HEAD` and branch refs at matching IDs.
5. `tree --watch [--interval ms]` polls a sorted worktree fingerprint and redraws when it changes; SIGINT/SIGTERM stop cleanly.
6. `autosave on --every <duration>` stores the setting and starts a detached process that observes the fingerprint, stages changed files (including tracked deletions), enqueues a normal FIFO job, and drains it. `autosave off` signals and reaps the process; `autosave status` reports the PID and interval.
7. Long output (`log`, `tree`, `status`, `find`, `diff`, `size`, `jobs`) goes through `$PAGER` or `less -FRX` only when stdout is a terminal; `ROSETTA_NO_PAGER` or non-TTY output bypasses it. The interactive shell always bypasses the pager so readline and the pager do not compete for input.
8. `tui` opens a raw-terminal three-panel view by capturing the existing tree, status and log output into temporary files and redrawing them; keys are `r` to refresh and `q`/Ctrl-C to quit.
9. `shell` starts the existing interactive shell, which adds `cd`, `pwd` and `ls` built-ins on top of command dispatch.

## Phase 6 shell and banner flow

1. Launching `rosetta` with no arguments on a TTY (or `rosetta shell`, `rosetta --quiet`, `rosetta --animate`) opens the single interactive shell via `rosetta_shell_loop()`.
2. On a TTY when `NO_COLOR`/`ROSETTA_NO_COLOR`/`TERM=dumb` are unset, `rosetta_theme_enter_shell()` applies the dark burgundy/themed `OSC 11` terminal background tint (restored via `OSC 111` in `rosetta_theme_leave_shell()` on exit) and colors the prompt. When `--quiet` and `NO_COLOR` are unset, `rosetta_banner_print()` draws the neofetch-style `ROSETTA` ASCII title, compact zero-blur Unicode half-block mascot (`banner_art.h`, `40x34` or `30x26` for narrow terminals, waving when `--animate` is passed), system info column (always kept side by side without collapsing), 16-color ANSI palette rows, and bottom repo/health badge bar (`rosetta_doctor()`, `rosetta_jobs_summary()`, `rosetta_autosave_info()`).
3. The prompt dynamically displays `rosetta (<project>:<branch>)>` using `rosetta_current_branch()`, or `rosetta>` outside a repository.
4. Built-ins (`cd`, `pwd`, `exit [code]`) run in-process when unpiped, `help` / `rosetta <command>` run Rosetta VCS commands (including plain English and fuzzy matching), and all other commands run directly via `fork()`/`execvp()`/`waitpid()` without VCS shadowing or fuzzy-match interception.
5. `SIGINT` cancels only the active foreground child or current Readline line and returns to the prompt; `exit` returns the specified or last command exit code.

## Remaining work

The optional TypeScript GUI (F5.7) is not built. The core already exposes `tree --json`; a future client can call `rosetta --json` commands without touching `.rosetta/` directly. Everything else in Phases 1–6 is implemented.

## Phase 2 command flow

1. Direct input is matched against the command table. `init`, `add`, `remove`, `commit`, `log`, `tree`, `status`, `find`, and `help` keep their explicit argument parsers.
2. Unknown input is joined into one phrase, normalized to lower-case words, and passed through ordered rules: exact flag-bearing phrases first, then size/age/status prefixes, then slot-bearing prefixes (`save my work with the note ...`, `make a new project called ...`), then the synonym hash table.
3. If no rule matches, fuzzy matching tries command names and known phrases with Levenshtein distance. A match is confirmed in interactive mode and announced in direct mode.
4. Guided mode handles remaining unknown interactive input with yes/no questions; destructive requests are refused.
5. Every path ultimately calls the Phase 1 core functions (`rosetta_init`, `rosetta_add_many`, `rosetta_commit`, `rosetta_commit_preview`, `rosetta_log_limit`, `rosetta_tree_with_options`, `rosetta_find`, `rosetta_remove`).
6. `status` is `tree --status`: staged, modified, deleted, and untracked entries, with a friendly message when nothing changed.
