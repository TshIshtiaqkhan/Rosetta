# Project Status

## Current

Phase 1 Foundation provides `init`, `add`, `remove`, `commit -m`, newest-first `log`, and `tree`. Staged records use an in-house FIFO circular queue and persist in queue order in `.roseta/index`; commit snapshots remain path-indexed manifests. SHA-256-addressed objects are stored durably in `.roseta/objects/`, and an in-house SHA-256-keyed hash table avoids repeated object publication during a multi-file `add`. The core `roseta_read_object()` API reads object bytes and verifies them against the requested digest.

Commits record author, message, timestamp, parent, and snapshot entries. Staged deletions are represented in the queue and applied to commits. Tree status distinguishes staged content from later working-copy edits and reports missing tracked paths, including nested paths whose parent is no longer a directory and tracked paths replaced by directories.

A commit-specific transaction marker restores the staged index if `HEAD` has not advanced or completes index cleanup if the new `HEAD` was published. General locking and crash-recovery journaling remain Phase 3 work.

## Verification

- `make clean all test` — passed.
- `make SANITIZE=1 clean all test` — passed with AddressSanitizer and UndefinedBehaviorSanitizer.
- Valgrind checked the four C unit tests — zero errors and no leaks. An earlier CLI workflow Valgrind pass also reported zero errors and no leaks.
- Tests cover SHA-256 vectors, FIFO queue push/pop/order, hash-table collisions/resizing, object read-back (binary, empty, missing, malformed, non-regular, corrupt), object deduplication, staged/working-copy divergence, deletion staging/commit, nested and replaced-path deletion, transaction recovery, history order, and unsafe paths.

## Phase 1 PRD audit

- F1.1–F1.7 workflows are implemented and covered: init, add, commit metadata/ID, newest-first log, status tree, SHA-256 content hashing, and deduplication.
- The full `init → edit → add → commit → log → tree` cycle is tested; object bytes can be read back and hash-verified.
- The OS/DSA mapping includes all Phase 1 features: `log` maps to persistent commit metadata and parent-pointer traversal; staging uses the in-house FIFO queue; multi-file object dedup uses the in-house hash table over the durable SHA-256 object store.

## Next

Proceed to Phase 2 usability features when directed. Keep locking, general crash recovery, and FIFO background jobs in Phase 3.
