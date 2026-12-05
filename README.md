# Roseta

Roseta is a CLI-first mini version-control system for learning operating systems and data structures. Phase 1 (the core workflow) and Phase 2 (the friendly command layer) are implemented. Phase 3 (locking, recovery journal, background jobs, undo) is next.

## Build and test

Requirements: gcc, make, python3, and libreadline-dev. The CLI uses C11 and POSIX APIs.

```sh
make
make test
make SANITIZE=1 clean all test
```

## Commands

```sh
roseta init [directory]              # Initialize here or in a new directory
roseta add <file>...                  # Stage repository-relative files
roseta remove <file>...               # Stage tracked-file removal
roseta commit -m "message"            # Save the staged snapshot
roseta commit --dry-run -m "message"  # Show what would be saved
roseta log                            # Show commits newest first
roseta log --limit 1                  # Show only the latest commit
roseta tree                           # Show files and their current status
roseta tree --depth 2 --size          # Limit depth and show sizes
roseta tree --status                  # Show only changed, staged, or new files
roseta tree --json                    # Machine-readable tree for the GUI
roseta status                         # Plain summary of changes since the last save
roseta find --larger-than 10MB        # Find files by size, age, or status
roseta find --smaller-than 1KB
roseta find --modified-within 7d
roseta find --status untracked
roseta help                           # Plain-English help with examples
roseta help commit                    # Help for one command
```

Run commands from inside the initialized project. `add` and `remove` accept repository-relative paths and reject absolute paths, parent traversal, repository metadata paths, and symbolic-link escapes. `remove` stages removal of a committed file; removing an uncommitted staged addition cancels it. Staged records are kept in FIFO order in an in-house circular queue. File objects are named by the SHA-256 digest of the exact bytes stored, and an in-house hash table avoids repeated object storage within a multi-file `add` invocation; the filesystem remains the durable object store. Existing objects are checked before reuse. Commit records include the current POSIX user, message, timestamp, a parent ID, and the complete snapshot mapping. The core also exposes a read-back API that verifies object bytes against their SHA-256 names.

Tree labels are `[staged]`, `[staged (working copy modified)]`, `[staged] path (deleted)`, `[modified]`, `[modified] path (deleted)`, `[committed]`, and `[untracked]`. The internal `.roseta/` directory is excluded. Metadata files use temporary files and atomic rename. A small commit transaction marker repairs an interrupted index/HEAD update; general locking and crash-recovery journaling remain Phase 3 work.

## Plain-English commands

Roseta accepts friendly phrases from the command line or the interactive prompt. Ordered rules are matched first, then exact synonyms through an in-house hash table, then fuzzy matching with Levenshtein distance (typos within distance 2).

```sh
roseta "show me files greater than 10 MB"       # find --larger-than 10MB
roseta "show files smaller than 1 KB"           # find --smaller-than 1KB
roseta "show me files I changed today"          # find --modified-within 1d
roseta "show new files I haven't saved yet"     # find --status untracked
roseta "save my work with the note fixed login" # commit -m "fixed login"
roseta "make a new project called shop"         # init shop
roseta "show my history"                        # log
roseta "who saved this last?"                   # log --limit 1
roseta "what changed since my last save?"       # status
roseta "show me the project tree"               # tree
roseta "show the tree two levels deep with sizes" # tree --depth 2 --size
roseta comit -m "typo still works"              # commit (fuzzy match)
roseta shwo my hsitory                          # log (fuzzy phrase match)
```

Phrases that belong to later phases are recognized and explained instead of failing with a bare "command not found": `size`, `jobs`, `diff`, `undo`, `doctor`, `autosave`, `theme`, and the memory report. Destructive requests such as "delete everything" are refused with an explanation. Unknown input in an interactive session asks a yes/no question instead of guessing.

## Interactive mode

Running `roseta` with no arguments in a terminal opens a `roseta>` prompt with:

- Arrow-key history, persisted in `.roseta/history`.
- Tab completion for command names, command options, and file paths.
- Quoted arguments, so `commit -m "two words"` works.
- Plain-English phrases and fuzzy matching, with a yes/no confirmation before running a guessed command.
- `exit`, `quit`, or Ctrl-D to leave.

## Phase 1 OS and DSA map

| Feature | OS topic | DSA |
| --- | --- | --- |
| `init` | Directories, inodes, `mkdir()` | Tree |
| `add` | `open()`, `read()`, `write()` | Queue (staging list) |
| `commit` | Persistent storage | Hash table (object store) |
| `log` | Persistent commit metadata and history reads | Parent-pointer traversal |
| `tree` | `opendir()`, `readdir()`, `stat()` | Depth-first traversal |
| SHA-256 and deduplication | Data integrity, storage efficiency | Hashing |

## Phase 2 OS and DSA map

| Feature | OS topic | DSA |
| --- | --- | --- |
| Plain-English commands and fuzzy matching | Shell and command interpreter | Hash map, Levenshtein distance |
| `tree` flags | Filesystem traversal, I/O formatting | Tree |
| Readline history and completion | Terminal and I/O handling | Hash map (completion) |
| Guided mode | Command interpretation, user input handling | Decision tree |
| Synonym table | Command dispatch | Hash map |
| Plain-English file queries | Command interpretation, pattern matching | Ordered rule list |
| `find` | File metadata, `stat()`, directory traversal | Tree traversal, filter pipeline |

## Next phase

Phase 3 adds the lock file, crash-recovery journal, FIFO background jobs and `jobs`, checksum verification on read, and `undo`. Phase 4 adds diff, branches, the LRU cache, garbage collection, compression, memory mapping, users, permissions, the custom allocator, and size reports. Phase 5 adds the TUI, themes, `doctor`, `bench`, auto-save, and the optional TypeScript GUI.
