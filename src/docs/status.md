# Project Status

## Current

Phases 1 (Foundation), 2 (Usability), 3 (Reliability), 4 (Advanced Version Control), 5 (Interface and Polish), and 6 (Own the Terminal) are complete. The CLI keeps the Phase 1 core as the single execution path: `init`, `add`, `remove`, `commit -m`, `log`, and `tree` behave as before, and every later interface maps onto those same operations.

Phase 2 adds:

- `help` with a plain-English explanation and example for every command, plus `help <command>`.
- Plain-English command phrases with ordered rules, slot extraction, an in-house hash-table synonym table, and Levenshtein fuzzy matching (distance 2).
- Guided mode: unknown interactive input asks yes/no questions; destructive requests such as "delete everything" are refused with an explanation.
- `find` with `--larger-than`, `--smaller-than`, `--modified-within`, and `--status`.
- `tree --depth N`, `--size`, `--status`, and `--json`.
- `status`, `log --limit N`, and `commit --dry-run` in either option order.
- Readline interactive mode with persistent history (`.rosetta/history`), command/option/file completion, quoted arguments, and fuzzy confirmation.
- Plain-English success explanations for every command.

Phase 3 adds:

- `lock.c` — `flock`-based repository lock with a bounded wait; concurrent commits serialize and time out with `EBUSY` instead of corrupting state.
- `undo.c` / `undo --dry-run` — snapshot stack of `.rosetta/index` and `.rosetta/refs/HEAD`, pushed after every successful `add`, `remove`, `commit`, `checkout`, and `merge`; restores the last one with a plain-English label.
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

Phase 5 adds:

- `theme`, `theme <name>`, `theme preview`, and `theme list` — five palettes (`high-contrast` [default], `ocean`, `forest`, `sunset`, `mono`), persisted as the `theme` key in `.rosetta/config` inside repositories and available for listing, previewing, and session switching outside repositories as well.
- Accessible colour policy — labels are truecolor escapes only on a TTY; `NO_COLOR`, `ROSETTA_NO_COLOR`, `TERM=dumb`, and non-TTY output are plain. Every palette entry is unit-tested at WCAG AA contrast (4.5:1) against its background.
- `doctor` — checks required layout, every stored object's hash, snapshot readability and parents, HEAD and branch refs, the index, undo snapshots, an interrupted commit journal, lock ownership, a stale auto-save PID, and the author setting; reports all problems and exits 1 without changing anything.
- `bench` — times add-plus-commit at 1 KB, 10 KB, 100 KB, and 1 MB in a throwaway repository and prints size, time, and throughput.
- `log --graph` — lane-based ASCII history with `HEAD -> branch` and branch labels; works with `--limit`.
- `tree --watch [--interval ms]` — polling worktree fingerprint and redraw; SIGINT/SIGTERM stop cleanly.
- Paged output — `log`, `tree`, `status`, `find`, `diff`, `size`, and `jobs` use `$PAGER` or `less -FRX` only on a TTY; `ROSETTA_NO_PAGER` and non-TTY output pass through. The interactive shell always bypasses the pager.
- `autosave on|off|status [--every <duration>]` — a detached watcher saves a snapshot after changes, using the same staging and FIFO job queue as a manual commit. Durations accept `30s`, `10m`, `2h`, or `1d`.
- Three-panel `tui` — files, status, and history, built by capturing existing core output; `r` refreshes, `q` or Ctrl-C quits.
- `shell` and shell built-ins — `cd`, `pwd`, and `ls` alongside all existing commands.

Phrases for the former later-phase commands now run their real commands: `doctor`, `autosave on/off`, and the theme commands.

Phase 6 adds:

- `src/ui/banner_art.h` and `src/ui/banner.c` — neofetch/pfetch-style terminal splash screen with stylized ASCII `ROSETTA` banner, zero-blur 8-bit Unicode half-block pixel mascot from `icon.png` (`40x34` / `30x26`, static by default, waving animation with `--animate`), system info panel, 16-color ANSI palette blocks, and bottom repo/doctor status badge bar. Skipped by `--quiet`, `NO_COLOR`, or non-TTY stdout; keeps side-by-side two-column layout even on narrow screens.
- `src/cli/shell.c` — single POSIX interactive shell (`rosetta (<project>:<branch>)>`) with themed prompt colors and `OSC 11`/`OSC 111` terminal background tinting (`src/core/theme.c`), where `cd`/`pwd`/`exit [code]` and `$PATH` commands (`whoami`, `ls`, `mkdir`, etc.) execute directly without VCS shadowing, while `rosetta <cmd>` (standalone or in pipes/redirections) dispatches Rosetta VCS commands, plus multi-stage pipes (`|`), redirection (`<`, `>`, `>>`, `2>`), and `SIGINT` handling.
- `Makefile` `install` target (`NFR17`) installing `rosetta` into `$(DESTDIR)$(PREFIX)/bin` (default `/usr/local/bin`) without changing the user's login shell.

## Verification

- `make clean test` — passed with `-Wall -Wextra -Werror`, all C unit tests and Phases 1–5 integration tests.
- `make SANITIZE=1 clean test` — passed with AddressSanitizer and UndefinedBehaviorSanitizer, including the interactive pseudo-terminal, TUI, watch, and auto-save tests.
- Valgrind — zero errors and no definite leaks for `log`, `size --sort`, `status --memory`, `gc`, `branch`, `whoami`, `merge`, `doctor`, `bench`, `theme`, `theme preview`, `log --graph`, `size`, and `autosave status`.
- `test_phase1.py` covers SHA-256 vectors, FIFO queue order, hash-table collisions/resizing, object read-back, deduplication, staging/status transitions, deletions, transaction recovery, newest-first history, unsafe paths, help, dry-run, and tree flags.
- `test_phase2.py` covers help, every `find` filter, tree flags, status, plain-English size/age/status queries, named init, note extraction, fuzzy command and phrase matching, `log --limit`, both dry-run orders, destructive refusal, nested paths in JSON and status output, depth-limited status reporting, Phase 5 commands from plain English, nonsense input, `init` flag rejection, and an interactive pseudo-terminal session with history persistence.
- `test_parser.c` covers size/age parsing (including spaced units), Levenshtein distance, ordered phrase rules, synonyms, slots, and whole-phrase fuzzy matching.
- `test_phase3.py` covers dry-run undo, undo of staging and commits, background commit child process, FIFO `jobs` ordering and history order, lock contention without corruption, and corrupted-object rejection.
- `test_phase4.py` covers authors, diff (working and staged, then clean), RLE shrinking, large binary read-back, `size` totals and sorting, read-only commits, memory report and its plain-English phrase, ownership refusal, GC reachability and orphan removal, branch create/list/switch, clean three-way merge, conflict refusal with no change, and missing-branch errors.
- `test_allocator.c`, `test_lru.c`, and `test_compress.c` cover free-list split/coalesce, double-free detection, `calloc`/`realloc` semantics, LRU eviction/hit/miss counting, RLE round-trips, raw fallback, and truncated-input rejection.
- `test_theme.c` covers the five palettes, WCAG contrast for every label, the black/white extremes, the `high-contrast` default when no theme is saved, and theme persistence through `.rosetta/config`.
- `test_phase5.py` covers theme list/set/preview/persistence, colour on a TTY and `NO_COLOR`, healthy and corrupted `doctor`, stale auto-save PID reporting, `bench` sizes, `log --graph` labels and limits, non-TTY pager bypass, `tree --watch` startup and clean stop, auto-save on/change/snapshot/off, the TUI panels on a pseudo-terminal, `cd`/`pwd`/`ls` in the shell, and help for the new commands.

## Review fixes

Two review passes on Phase 2 found six correctness bugs. All are fixed, and each fix is covered by a test that was confirmed to fail against the unfixed code.

Pass 1:

- `tree --json` and `tree --status` printed bare file names, so `a/notes.txt` and `b/notes.txt` both appeared as `notes.txt`. Both now print the repository-relative path; the indented text tree still shows the short name under its parent.
- `tree --status --depth N` printed "No changes since your last save." when the only change sat below the depth limit. It now prints "No changes within depth N." when a depth limit is active.

Pass 2:

- Commands that belong to a later phase (`undo`, `jobs`, `diff`, `size`, `doctor`, `autosave`, `theme`) exited 2 with no output. They now print the phase that will provide them and exit 0.
- `theme` ran `tree`: fuzzy matching accepted a distance-2 match without checking that the name was reserved.
- A nonsense phrase ran a command: `rosetta_fuzzy_phrase` matched one word at a time, so "blorp the widget" became `tree` ("the" → "tree"). It now matches the whole phrase only; a typo in the command position is still handled by `rosetta_fuzzy_command_name`.
- A near-miss synonym for a later phase (`make it preti` → `theme`) lost its phase because `rosetta_fuzzy_phrase` returns only a command name. `execute_intent` now recovers the phase from the name instead of exiting silently.
- `init --help` created a directory named `--help`. `init` now rejects a flag where a project name belongs.

Known limitation:

- `rosetta_commit_preview` duplicates the parent-plus-queue overlay from `rosetta_commit`. CLI dispatch recovers before either path, so this does not change current behavior. Consider extracting shared snapshot-building logic when the commit write path is revisited.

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

- F3.1 lock file: every mutating command takes `flock` on `.rosetta/lock` with a bounded wait; a blocked commit returns an error and leaves `HEAD`/index unchanged.
- F3.2 crash-recovery journal: `.rosetta/commit.txn` records the old index and old/new `HEAD`; `rosetta_recover` finishes or rolls back on the next command.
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
- F4.12 ownership check: `.rosetta/config` stores the owner UID; a different non-root user cannot commit.

## Phase 5 PRD audit

- F5.1 terminal UI: `tui` shows files, status, and history panels and refreshes on `r`.
- F5.2 `tree --watch`: a sorted fingerprint of paths, modes, sizes, and modification times is polled; changes redraw the tree. Polling is used because `inotify` headers are not available in this environment.
- F5.3 `doctor`: reports missing objects, hash mismatches, broken snapshot parents, bad refs, unreadable index/undo files, an interrupted journal, a held lock, a stale auto-save PID, and a missing author.
- F5.4 `bench`: add-plus-commit timings at four file sizes in a table.
- F5.5 ASCII commit graph: `log --graph` uses lanes and labels `HEAD`/branches.
- F5.6 paged output: long commands page through `$PAGER` or `less -FRX` on a TTY only.
- F5.7 GUI: optional and not built; `tree --json` remains the machine-readable path.
- F5.8 auto-save watcher: `autosave on|off|status --every <duration>` runs detached and snapshots changed files through the FIFO job queue.
- F5.9 colour themes: `ocean`, `forest`, `sunset`, `mono`, and `high-contrast`.
- F5.10 theme persistence: the chosen name is stored in `.rosetta/config` and reloaded each command.
- F5.11 theme preview: `theme preview` shows a sample of each label.
- F5.12 accessibility: every palette meets WCAG AA contrast, and `NO_COLOR`/non-TTY output is plain.
- F5.13 scheduled snapshots: `autosave on --every <duration>` stores the interval and the detached watcher checks on that cadence through the FIFO job queue; a snapshot is created only when the worktree changed.
- Session extension: `shell` adds `cd`, `pwd`, and `ls` on top of the existing interactive prompt.

## Phase 6 PRD audit

- F6.1–F6.2 launch & exit: `rosetta` opens the interactive shell; `exit [code]` returns the specified or last command exit status.
- F6.3–F6.4 startup banner & quiet mode: top-left ASCII `ROSETTA` banner, centered `| ROSETTA |` header, two-column `icon.png` half-block mascot + system info panel, 16-color ANSI palette bar, and repository status bar print on TTY startup with the active theme's terminal background tint (`#000012` for default `high-contrast`, `#1c0505` for `ocean`, via OSC 11 and restored via OSC 111 on exit); `--quiet`, `NO_COLOR`, and non-TTY stdout skip the banner and escapes.
- F6.5 prompt context: `rosetta (<project>:<branch>)>` updates dynamically across `checkout` and `cd`.
- F6.6–F6.11 banner components: `src/ui/banner_art.h` holds the `ROSETTA` ASCII header and 3-frame zero-blur 11-color `icon.png` half-block mascot grids (`40x34` for terminals `>= 94` cols and `30x26` compact for `< 94` cols, static by default with optional `--animate`), and `src/ui/banner.c` always renders the two-column mascot + UTF-8 column-trimmed info layout side by side even on narrow terminals without collapsing into a single stacked column.
- F6.12–F6.15 shell loop, pipes, built-ins, signals: `src/cli/shell.c` supports command chaining (`&&`, `||`, `;`), multi-stage `|`, `<`, `>`, `>>`, `2>`, external `$PATH` programs (`fork`/`execvp`/`waitpid`), `cd`/`pwd`/`ls`/`exit`/`help`, and `SIGINT` cancellation (`NFR15`).
- NFR17 installation: `make install` copies `rosetta` to `$(DESTDIR)$(PREFIX)/bin/rosetta` (default `/usr/local/bin`) without changing the login shell.

The optional TypeScript GUI is the only unimplemented item; everything else in the PRD (Phases 1–6) is covered, and Phases 1–5 keep their original behaviour. `README.md` and `useit.md` document all Phases 1–6 commands, flags, shell features, plain-English examples, and OS/DSA mappings.

## Naming

- Product, binary, and on-disk metadata use the two-`t` spelling everywhere:
  `Rosetta`, `rosetta`, `.rosetta/`, and `/usr/local/bin/rosetta`. The earlier
  `Roseta` / `roseta` (one `t`) spelling is retired in code and docs; `PRD.md`
  was updated to match so the source of truth no longer disagrees with the
  implementation. Old-name build artifacts were deleted.

## Demo material

- `src/docs/demo-script.md` — a 12-minute live scenario that demonstrates five OS topics
  end to end: filesystem (inodes, `stat`, content-addressed objects, deduplication),
  processes (`fork`/`execvp`/`waitpid`, PID/PPID, `SIGINT`), IPC pipes (`pipe`/`dup2`,
  pipelines, redirection), FIFO scheduling (`commit --background` + `jobs`), and
  synchronization (`flock`, bounded wait, unchanged `HEAD`). It includes captured
  output, the four "shock" beats, Q&A answers, and a failure playbook.

## Next

- Optional: build the TypeScript GUI (F5.7) in `gui/` against `rosetta --json` and `tree --json`.
- Showcase: `Show-off/plan.md` holds the analyzed plan for a Claudex-style (SAMPLE-1) pixel-art landing page for Rosetta, with captured UI references (SAMPLE-1 screenshots and Rosetta banner/TUI/graph/theme shots via `Show-off/tools/termcap.py`); awaiting stack decision (static vs Next.js) before building.
- Maintenance: consider extracting the duplicated parent-plus-queue overlay in `rosetta_commit`/`rosetta_commit_preview`.
- Keep the Phase 1–6 core and command layer as the shared execution path for any new interface.
