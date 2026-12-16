# What Phase 1 Teaches

Phase 1 builds Rosetta’s basic version-control workflow: initialize a repository, stage files, commit a snapshot, inspect history, and view file status. It uses real operating-system interfaces and data structures so each part of the workflow has an explainable implementation.

## Files, directories, and inodes

**Where it appears:** `init`, repository layout, and `tree`.

**What the concept is:** A filesystem organizes names into directories. A name refers to a filesystem object whose metadata is represented by an inode on Unix-like systems. POSIX calls such as `mkdir()`, `opendir()`, `readdir()`, and `stat()` let a program create and inspect this structure.

**Why it matters:** A version-control tool must distinguish the project’s files from its private metadata and must inspect the working directory safely. Directory traversal also illustrates how a tree-shaped namespace is visited recursively.

**Why Rosetta needs it:** `init` creates `.rosetta/` and its storage directories. `tree` walks the working directory, excludes `.rosetta/`, and displays paths with their status.

## File I/O and staging queue

**Where it appears:** `add`, `remove`, and `.rosetta/index`.

**What the concept is:** Programs use file descriptors and calls such as `open()`, `read()`, and `write()` to move bytes between files and memory. A FIFO queue processes entries in the order they were added: first in, first out.

**Why it matters:** File I/O is the boundary between an application and persistent data. A queue demonstrates ordered work and how updates can preserve the place an item already occupies.

**Why Rosetta needs it:** `add` copies file bytes into the content store and enqueues the path-to-object mapping for the next commit. The in-house circular queue retains staging order in the index; restaging updates a path without moving it, and deletion is represented by a tombstone. `remove` can cancel an uncommitted staged addition.

The Phase 1 staging queue is separate from the background-job scheduler planned for Phase 3. Phase 1 does not claim to implement background scheduling.

## Persistent storage and commits

**Where it appears:** `commit`, `.rosetta/commits/`, and `.rosetta/refs/HEAD`.

**What the concept is:** Persistent storage keeps data after a process exits. Rosetta writes immutable commit records containing metadata and a snapshot manifest, then updates `HEAD` to identify the latest commit. Each commit points to its parent so history can be followed backward.

**Why it matters:** This demonstrates the difference between in-memory state and durable state, and shows how a small set of files can represent a history of snapshots.

**Why Rosetta needs it:** Commits must survive restarts and `log` must list them newest-first. A commit records its ID, author, message, timestamp, parent, and file-to-object mappings.

Phase 1 uses a narrow transaction marker around index and `HEAD` publication so an interrupted commit can restore staging or finish cleanup. General locking and crash-recovery journaling remain Phase 3 work.

## SHA-256, data integrity, and deduplication

**Where it appears:** `add`, `.rosetta/objects/`, commit manifests, and the object read-back API.

**What the concept is:** A cryptographic hash maps input bytes to a fixed-size digest. The same bytes produce the same SHA-256 digest; a change in bytes produces a different digest with overwhelming probability. This allows content-addressed storage: the digest is also the object’s name.

**Why it matters:** Hashes provide a practical way to detect unexpected changes and identify identical content without comparing every stored file byte-for-byte first.

**Why Rosetta needs it:** `add` hashes the exact bytes it stores. Identical content shares one object, and the read-back API hashes retrieved bytes again to reject missing or corrupted content. A multi-file `add` uses an in-house hash table keyed by SHA-256 digest to avoid repeating object-storage work during that command. The filesystem remains the durable object store.

## History traversal

**Where it appears:** `log`.

**What the concept is:** A parent pointer links one record to an earlier record. Following these pointers traverses a chain from the current commit toward the first commit.

**Why it matters:** Linked records can represent ordered history without needing to rewrite older records when a new one is added.

**Why Rosetta needs it:** `log` starts at `HEAD` and follows each commit’s parent ID, naturally producing newest-first history with each commit’s date, author, and message.

## Status comparison and tree traversal

**Where it appears:** `tree`.

**What the concept is:** A filesystem traversal visits directory entries and checks file metadata/content. Comparing the working copy with the staged index and the latest committed manifest reveals whether a file is staged, changed, committed, untracked, or deleted.

**Why it matters:** A VCS must explain the difference between current files and saved state. Traversal also exposes filesystem edge cases, such as a tracked nested file whose former parent directory has been replaced.

**Why Rosetta needs it:** `tree` makes the repository’s state visible and verifies that edits after staging are not mistaken for the staged version.

## Phase 1 learning checklist

After completing Phase 1, you should be able to explain:

- How POSIX file and directory calls support a repository’s working tree and metadata.
- How staging records file-to-object mappings in FIFO order.
- How persistent commit records and parent pointers form a history.
- How SHA-256 content addressing supports integrity checks and deduplication.
- How comparing working files, staged records, and the latest commit produces status labels.

## Concepts deferred to later phases

File locking, synchronization between concurrent writers, general write-ahead crash recovery, child processes and pipes, and background FIFO job scheduling are Phase 3 topics. They are intentionally not presented as completed Phase 1 features.
