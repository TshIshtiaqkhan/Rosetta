# Roseta

Roseta is a CLI-first mini version-control system for learning operating systems and data structures. The current implementation targets Phase 1 of the PRD.

## Build and test

Requirements: gcc, make, and python3. The CLI uses C11 and POSIX APIs.

```sh
make
make test
make SANITIZE=1 clean all test
```

## Phase 1 commands

```sh
roseta init [directory]       # Initialize here or in a new directory
roseta add <file>...           # Stage repository-relative files
roseta remove <file>...        # Stage tracked-file removal
roseta commit -m "message"     # Save the staged snapshot
roseta log                     # Show commits newest first
roseta tree                    # Show files and their current status
```

Run commands from inside the initialized project. `add` and `remove` accept repository-relative paths and reject absolute paths, parent traversal, repository metadata paths, and symbolic-link escapes. `remove` stages removal of a committed file; removing an uncommitted staged addition cancels it. Staged records are kept in FIFO order in an in-house circular queue. File objects are named by the SHA-256 digest of the exact bytes stored, and an in-house hash table avoids repeated object storage within a multi-file `add` invocation; the filesystem remains the durable object store. Existing objects are checked before reuse. Commit records include the current POSIX user, message, timestamp, a parent ID, and the complete snapshot mapping. The core also exposes a read-back API that verifies object bytes against their SHA-256 names.

Tree labels are `[staged]`, `[staged (working copy modified)]`, `[staged] path (deleted)`, `[modified]`, `[committed]`, and `[untracked]`. The internal `.roseta/` directory is excluded. Metadata files use temporary files and atomic rename. A small commit transaction marker repairs an interrupted index/HEAD update; the general locking and crash-recovery journal remain Phase 3 work.

## Phase 1 OS and DSA map

| Feature | OS topic | DSA |
| --- | --- | --- |
| `init` | Directories, inodes, `mkdir()` | Tree |
| `add` | `open()`, `read()`, `write()` | Queue (staging list) |
| `commit` | Persistent storage | Hash table (object store) |
| `log` | Persistent commit metadata and history reads | Parent-pointer traversal |
| `tree` | `opendir()`, `readdir()`, `stat()` | Depth-first traversal |
| SHA-256 and deduplication | Data integrity, storage efficiency | Hashing |

This README describes only Phase 1; later PRD features are not yet implemented.