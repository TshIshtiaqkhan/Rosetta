# Roseta

Mini Git-style VCS in C11 for an OS lab. CLI first, optional TypeScript GUI.

## Read order (every session)

1. This file
2. docs/[status.md](http://status.md): where we are
3. docs/[PRD.md](http://PRD.md): only the section for the current task
4. docs/[architecture.md](http://architecture.md): before creating or moving files

## Hard rules

- Implement these ourselves, never with a library: hash table, queue,\
  free-list allocator, LRU cache, Levenshtein, diff, Huffman/RLE.
- SHA-256 is the only hash. Do not change it.
- Scheduling is FIFO. Do not change it.
- Only C standard library and POSIX calls, plus libreadline.
- No network code in the CLI. Node.js is only for gui/.
- If a request conflicts with docs/[PRD.md](http://PRD.md), stop and ask.

## Commands

- Build: `make`
- Test: `make test`
- Sanitizer build: `make SANITIZE=1`

## Session end

Update docs/[status.md](http://status.md) with what changed and what is next.
