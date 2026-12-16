# 🐍 ROSETTA

### *Version control you can see, speak to, and understand.*

> **Git hides what it does. Rosetta shows you.** Every save, lock, job, and file is visible, explained in plain English, and built from the operating system up. Type `rosetta` from any terminal and step inside.

|  |  |
| --- | --- |
| **Product** | Rosetta: a mini version control system with a built-in shell |
| **Type** | OS lab project (C11, CLI-first, optional TypeScript GUI) |
| **Version** | 1.4 (draft) |
| **Owner** | *Your name* |
| **Status** | Planning |

---

## 1. ⚡ The Pitch

### The Problem: Git Is a Black Box

Git is powerful, but its commands are hard to remember, its errors are cryptic, and most people use it without knowing what happens underneath. Operating systems courses teach processes, memory, file systems, and locks in theory. Students rarely build a working system that uses all of them at once.

### The Answer: Rosetta

Rosetta is a version control system that:

- **Saves your work** with simple commands, including plain English: "show me files greater than 10 MB".
- **Shows you everything**: a live project tree, status labels, a job queue you can inspect, and a banner with your project's health.
- **Protects your data** with locks, crash recovery, and integrity checks.
- **Runs like a real shell**: type `rosetta` in any terminal, and you're inside. Type `exit`, and you're back.
- **Teaches the OS**: every feature maps to a real operating system topic.

### Why It Matters

When you can see how a version control system works, you can trust it, debug it, and explain it. Rosetta turns a black box into a glass box.

### Goals

1. Ship a working CLI that covers the core workflow.
2. Map every feature to an OS topic and a DSA concept.
3. Make version control usable by non-technical people.
4. Meet production-quality standards for safety, testing, and documentation.
5. Deliver a live demo that makes the audience say "wait, that's how it works?"

### Non-Goals

- Full Git compatibility or network sync between machines.
- Large-scale performance (repos over a few tens of thousands of files).
- A production-grade GUI in the first release.
- A general-purpose shell with scripting, variables, or loops.

---

## 2. 👥 Users

| User | Needs | How Rosetta helps |
| --- | --- | --- |
| **Student (technical)** | Understand OS internals, pass the lab | Clear OS mapping, readable C code |
| **Beginner (non-technical)** | Save versions of work without fear | Plain-English commands, guided mode, help |
| **Teacher / grader** | See working features and explanations | Live demo, `jobs`, `doctor`, and `bench` output |
| **Maintainer** | Change the code safely later | Tests, documentation, coding standards |

---

## 3. 🗺️ Roadmap at a Glance

```
Phase 1 ──► Phase 2 ──► Phase 3 ──► Phase 4 ──► Phase 5 ──► Phase 6
Build the    Speak        Never lose   Time-travel  Show         Own the
Vault        Human        a byte       toolkit      stopper      terminal
```

| Phase | Theme | Duration (est.) | Result |
| --- | --- | --- | --- |
| **1** | Build the Vault | Weeks 1–2 | Working core: init, add, commit, log, tree |
| **2** | Speak Human | Week 3 | Plain-English commands, find, fuzzy matching, guided mode, help |
| **3** | Never Lose a Byte | Weeks 4–5 | Locking, crash recovery, FIFO job queue, undo |
| **4** | Time-Travel Toolkit | Weeks 6–7 | Diff, branches, memory tools, compression, security, snapshot sizes |
| **5** | Show Stopper | Week 8 | Terminal UI, color themes, scheduled snapshots, doctor, bench, optional GUI |
| **6** | Own the Terminal | Weeks 9–10 | `rosetta` launches its own shell, pipes and redirection, startup banner |

*Durations are placeholders. Phase 6 is required for the demo. If time runs short, the CLI from Phases 1–5 is the fallback.*

---

## 4. 🚀 Phase 1: Build the Vault

**Goal:** Build the storage engine and the basic workflow.

### Features

| ID | Feature | Acceptance criteria |
| --- | --- | --- |
| F1.1 | `init` / `create project` | Creates the project directory and a `.rosetta/` folder |
| F1.2 | `add <file>` | Copies file content into a staging area |
| F1.3 | `commit -m "msg"` | Saves a snapshot with a hash ID, author, message, and timestamp |
| F1.4 | `log` | Lists commits newest-first with ID, date, author, and message |
| F1.5 | `tree` | Shows the directory tree with status labels |
| F1.6 | Content hashing | Each file's content gets a SHA-256 hash |
| F1.7 | Deduplication | Identical content is stored once |

### OS and DSA Mapping

| Feature | OS topic | DSA |
| --- | --- | --- |
| F1.1 | Directories, inodes, `mkdir()` | Tree |
| F1.2 | `open()`, `read()`, `write()` | Queue (staging list) |
| F1.3 | Persistent storage | Hash table (object store) |
| F1.5 | `opendir()`, `readdir()`, `stat()` | Depth-first traversal |
| F1.6, F1.7 | Data integrity, storage efficiency | Hashing |

### Exit Criteria

- A full cycle works: init → edit → add → commit → log → tree.
- Status labels are correct after edits.
- Stored objects can be read back and match their hashes.

---

## 5. 🗣️ Phase 2: Speak Human

**Goal:** Make Rosetta easy for non-technical users.

### Features

| ID | Feature | Acceptance criteria |
| --- | --- | --- |
| F2.1 | Plain-English commands | "save my work" and "make a new project" map to the right commands |
| F2.2 | Fuzzy matching | "comit" is recognized as "commit" (Levenshtein distance ≤ 2) |
| F2.3 | `help` in plain English | Each command has a one-line explanation and an example |
| F2.4 | `--dry-run` | `commit` and `undo` show what would happen without changing anything |
| F2.5 | `tree` flags | `--depth N`, `--size`, `--status`, `--json` all work |
| F2.6 | Readline support | Arrow-key history and tab completion |
| F2.7 | Plain-English explanations | Every command prints what it did, in simple words |
| F2.8 | Guided mode | For unknown input, Rosetta asks a yes/no question to work out what the user meant |
| F2.9 | Synonym table | Phrases like "save my work" map to commands through a hash map |
| F2.10 | Plain-English file queries | Questions like "show me files greater than 10 MB" map to `find` with the right filters (see Appendix A) |
| F2.11 | `find` command | Filters by `--larger-than`, `--smaller-than`, `--modified-within`, and `--status`, and prints matches with size and status |

### OS and DSA Mapping

| Feature | OS topic | DSA |
| --- | --- | --- |
| F2.1, F2.2 | Shell and command interpreter | Trie or hash map, Levenshtein distance |
| F2.5 | Filesystem traversal, I/O formatting | Tree |
| F2.6 | Terminal and I/O handling | Hash map (completion) |
| F2.8 | Command interpretation, user input handling | Decision tree |
| F2.9 | Command dispatch | Hash map |
| F2.10 | Command interpretation, pattern matching | Ordered rule list, trie |
| F2.11 | File metadata, `stat()`, directory traversal | Tree traversal, filter pipeline |

### Exit Criteria

- A user with no Git knowledge can save and view versions after reading `help`.
- Typos within distance 2 still work.
- Unknown input never ends in a bare "command not found" error.
- Every example in Appendix A produces the listed command.

---

## 6. 🔒 Phase 3: Never Lose a Byte

**Goal:** Protect data when things go wrong or run at the same time.

**Scheduling policy:** Background jobs run in **FIFO order** (first in, first out). FIFO is simple to explain, easy to test, and makes the queue's behavior visible in the demo.

### Features

| ID | Feature | Acceptance criteria |
| --- | --- | --- |
| F3.1 | Lock file during commit | Two commits at once never corrupt the repo |
| F3.2 | Crash-recovery journal | A commit interrupted mid-way is either finished or rolled back on next start |
| F3.3 | Background commit | Large commits run in a child process via `fork()`, with progress sent through a pipe |
| F3.4 | Job queue with `jobs` command | Background jobs run in FIFO order. `jobs` lists queued, running, and finished jobs in the order they will run, with their IDs and status |
| F3.5 | Checksums on read-back | Corrupted objects are detected when read |
| F3.6 | Undo (last command) | Reverts the last commit or staging action, with a plain-English summary of what was undone |

### OS and DSA Mapping

| Feature | OS topic | DSA |
| --- | --- | --- |
| F3.1 | Synchronization, mutex, race conditions | Not DSA |
| F3.2 | Atomicity, write-ahead logging | Not DSA |
| F3.3 | Processes, `fork()`, IPC through pipes | Queue |
| F3.4 | CPU scheduling (FIFO), process queues | Queue |
| F3.5 | Data corruption detection | Hashing |
| F3.6 | Process state and rollback | Stack |

### Exit Criteria

- A two-terminal demo shows the lock preventing corruption.
- Killing the program mid-commit leaves the repo consistent after restart.
- Undo output is readable by a non-technical user.
- `jobs` shows queued jobs in FIFO order, and jobs run in that same order.

---

## 7. 🧠 Phase 4: Time-Travel Toolkit

**Goal:** Add the features that make Rosetta a real VCS, plus the memory, file system, and security topics.

### Features

| ID | Feature | Acceptance criteria |
| --- | --- | --- |
| F4.1 | `diff` | Shows added and removed lines between two versions |
| F4.2 | `branch` and `merge` | Create branches and merge with a three-way merge |
| F4.3 | LRU cache | Recently used commits load from memory |
| F4.4 | Garbage collection | Objects no commit references are removed, and nothing else |
| F4.5 | Compression | Stored snapshots are compressed (RLE or Huffman) |
| F4.6 | `mmap()` reads | Large files are read through memory mapping |
| F4.7 | Users and authors | `login`, `whoami`, and an author recorded on each commit |
| F4.8 | Read-only commits | Committed snapshots are set read-only with `chmod` |
| F4.9 | Custom memory allocator | A `malloc`-style allocator using first-fit or best-fit free lists, used for Rosetta's internal buffers |
| F4.10 | `status` memory report | Shows memory in use, allocated blocks, free blocks, and fragmentation |
| F4.11 | `size` snapshot report | Shows disk space used by each commit, like `du`, with deduplicated totals |
| F4.12 | Ownership check | Only the file's owner (or an authorized user) can commit changes to it |

### OS and DSA Mapping

| Feature | OS topic | DSA |
| --- | --- | --- |
| F4.1 | I/O efficiency | Dynamic programming (LCS, Myers diff) |
| F4.2 | Shared resources | Graph, three-way merge |
| F4.3 | Page replacement (LRU, FIFO) | Hash map and doubly linked list |
| F4.4 | Memory management | Mark-and-sweep |
| F4.5 | Storage efficiency | Greedy (Huffman) or run-length encoding |
| F4.6 | Virtual memory | Not DSA |
| F4.7, F4.8 | Users, groups, permissions | Not DSA |
| F4.9 | Dynamic memory allocation, fragmentation | Free list (linked list) |
| F4.10 | Memory accounting | Free list statistics |
| F4.11 | File system space accounting, deduplication | Hash set |
| F4.12 | Access control, file ownership | Not DSA |

### Exit Criteria

- `diff` output is correct on a sample file with known edits.
- A branch merge without conflicts succeeds.
- Garbage collection frees unreferenced objects and nothing else.
- The memory allocator passes its tests with no leaks and no double frees.
- Ownership check blocks a commit from a non-owner user.

---

## 8. 🎨 Phase 5: Show Stopper

**Goal:** Make Rosetta impressive to look at, easy to demo, and automatic where it helps.

### Features

| ID | Feature | Acceptance criteria |
| --- | --- | --- |
| F5.1 | Terminal UI | Three panels: tree, status, and diff or history |
| F5.2 | `tree --watch` | The view refreshes when files change (`inotify` or polling) |
| F5.3 | `doctor` | Reports missing objects, wrong hashes, and stale lock files |
| F5.4 | `bench` | Times commits at several file sizes and prints a table |
| F5.5 | ASCII commit graph | `log --graph` shows branches clearly |
| F5.6 | Paged output | Long output goes through `less` |
| F5.7 | GUI (optional) | A TypeScript GUI that calls the same core engine through `rosetta --json` |
| F5.8 | Auto-save watcher | A background process saves a snapshot when files change, with a setting to turn it on or off |
| F5.9 | Color themes | At least 5 built-in themes (`ocean`, `forest`, `sunset`, `mono`, `high-contrast`), switchable with `theme <name>` |
| F5.10 | Theme persistence | The chosen theme is saved in `.rosetta/config` and restored on next start |
| F5.11 | Theme preview | `theme preview` prints a sample of each status label (`[committed]`, `[modified]`, `[staged]`, `[untracked]`) in the current theme |
| F5.12 | Accessibility | `NO_COLOR` is respected, and the `high-contrast` theme passes WCAG AA contrast (ratio ≥ 4.5:1) |
| F5.13 | Scheduled snapshots | Snapshots run on a timer (for example, every 10 minutes) through the job queue, and the interval is set with `autosave --every` |

### OS and DSA Mapping

| Feature | OS topic | DSA |
| --- | --- | --- |
| F5.1 | Terminal control, event loop | Tree |
| F5.2 | Event handling, `inotify` | Not DSA |
| F5.3 | File system consistency checking | Hashing |
| F5.4 | Algorithm complexity in practice | Not DSA |
| F5.7 | Client-server design, IPC | Not DSA |
| F5.8 | Daemon processes, signals, polling | Not DSA |
| F5.9 | Terminal control, ANSI escape sequences | Hash map (theme name → palette) |
| F5.10 | Configuration files, persistent state | Not DSA |
| F5.11 | Terminal output, stdout handling | Not DSA |
| F5.12 | Environment variables (`NO_COLOR`), accessibility | Contrast ratio formula (relative luminance) |
| F5.13 | Timers, periodic scheduling, job submission | Queue |

### 🎨 Color Theme Design

Every theme is a palette of named colors. Each status label and UI element reads its color from the active palette, so no color is hard-coded in the output code.

| Theme | Look | Best for |
| --- | --- | --- |
| `ocean` | Cool blues and teals | Calm look |
| `forest` | Greens and earth tones | Long coding sessions |
| `sunset` | Warm oranges and purples | Demos and presentations |
| `mono` | Grays only | Printing, plain terminals |
| `high-contrast` | Bold colors on black or white | Default; low vision, projectors |

**Palette structure (C):**

```c
typedef struct {
    const char *name;
    const char *committed;   /* ANSI escape for [committed] */
    const char *modified;    /* ANSI escape for [modified]  */
    const char *staged;      /* ANSI escape for [staged]    */
    const char *untracked;   /* ANSI escape for [untracked] */
    const char *header;      /* tree headers and titles     */
    const char *reset;       /* ANSI reset code             */
} Theme;
```

**Rules:**

- Themes are looked up by name in a hash map, so `theme ocean` runs in constant time on average.
- If `NO_COLOR` is set, or the output is not a terminal (`isatty()` returns false), all colors are turned off, so piped output stays clean.
- An unknown theme name prints a plain-English message and lists the valid names.
- The `high-contrast` palette is checked at build time by a unit test that computes the contrast ratio of each foreground and background pair.

### Exit Criteria

- The demo script runs end to end without errors.
- `doctor` reports a clean repo after a full demo.
- The auto-save watcher can be stopped cleanly with a signal and leaves no stale locks.
- Scheduled snapshots appear in `jobs` at the set interval and run in FIFO order.
- All five themes switch correctly, and the choice survives a restart.
- `NO_COLOR=1 rosetta tree` prints no escape codes.
- Piping `rosetta tree | cat` prints no escape codes.
- The contrast unit test passes for `high-contrast`.

---

## 9. 🐍 Phase 6: Own the Terminal

**Goal:** Turn Rosetta into a program you can enter, work inside, and leave, just like `fish` or `bash`, with a banner that makes the first impression.

**Why this phase matters:** Anyone can run a command. Few tools feel like their own environment. When the audience sees `rosetta>` appear with a cobra and a live project panel, the tool stops being a command and becomes a place.

### How it works

```
$ bash             ← your login shell
$ fish             ← new process, now in fish
$ rosetta           ← new process, now in Rosetta
rosetta> commit -m "first"
rosetta> exit       ← back to fish
$ exit             ← back to bash
```

Each name you type starts a new process on top of the last one. Rosetta uses the same mechanism as every real shell: `fork()`, `exec()`, and `wait()`.

### Features

| ID | Feature | Acceptance criteria |
| --- | --- | --- |
| F6.1 | Launch by name | Typing `rosetta` in any shell opens Rosetta's interactive mode (`rosetta>` prompt) |
| F6.2 | Exit to parent | `exit` returns to the shell that launched Rosetta, with the same exit code |
| F6.3 | Startup banner | A banner shows on launch: logo, cobra, project panel, color swatches, and status bar |
| F6.4 | Quiet mode | `rosetta --quiet` or `NO_COLOR` skips the banner. The banner is also skipped when output is piped (`isatty()` is false) |
| F6.5 | Prompt shows context | Prompt shows the current project and branch, for example `rosetta (shop:main)>` |
| F6.6 | Banner logo | An ASCII "ROSETTA" logo is printed at the top-left, in the active theme's header color |
| F6.7 | Cobra art | A cobra drawn in ASCII characters sits on the left, in the active theme's colors. Static by default |
| F6.8 | Project info panel | The right side lists: project name, path, current branch, commit count, last commit time, staged and modified counts, active theme, and Rosetta version |
| F6.9 | Color swatch row | A row of colored blocks shows the active theme's palette (from F5.9) |
| F6.10 | Status bar | A bottom bar shows repo health (from `doctor`), job state (from `jobs`), and autosave status |
| F6.11 | Animation (optional) | The cobra can animate frame by frame on a timer. Turned off by `NO_COLOR`, `--quiet`, a narrow terminal, or piped output |
| F6.12 | Interactive prompt loop | Reads a line, runs it, prints the result, and repeats until `exit` or Ctrl+D |
| F6.13 | Pipes and redirection | `rosetta log \| grep fix` and `rosetta find --larger-than 10MB > big.txt` work inside the prompt |
| F6.14 | Built-in commands | `cd`, `exit`, and `help` run inside Rosetta. `cd` changes the active project folder |
| F6.15 | Signal handling | Ctrl+C cancels the current command and returns to the prompt. It does not close the whole session |

### Banner Layout

The banner matches the look of a classic terminal splash screen:

```
┌──────────────────────────────────────────────────────────────────┐
│  ██████   ██████  ███████  ███████ ████████  █████               │   ╭─────╮
│  ██   ██ ██    ██ ██      ██         ██    ██   ██              │  ( ◉ ◉ )   COBRA
│  ██████  ██    ██ ███████ █████      ██    ███████              │   ╲___╱
│  ██   ██ ██    ██      ██ ██         ██    ██   ██              │
│  ██   ██  ██████  ███████ ███████    ██    ██   ██              │
├──────────────────────────────────────────────────────────────────┤
│  PROJECT: shop          BRANCH: main       COMMITS: 14           │
│  PATH: ~/labs/shop      LAST SAVE: 2 min ago                     │
│  STAGED: 2              MODIFIED: 1         THEME: ocean         │
│  VERSION: 1.4           OS: Ubuntu 24.04                         │
├──────────────────────────────────────────────────────────────────┤
│  ■ ■ ■ ■ ■ ■ ■ ■  (color swatches from the active theme)         │
├──────────────────────────────────────────────────────────────────┤
│  HEALTH: ✔ clean    JOBS: 0 queued    AUTOSAVE: on (every 10m)   │
└──────────────────────────────────────────────────────────────────┘
```

*The cobra above is a placeholder. The final art lives in* `src/ui/banner_art.h` *and can be replaced without changing the logic.*

### OS and DSA Mapping

| Feature | OS topic | DSA |
| --- | --- | --- |
| F6.1 | `fork()`, `exec()`, `wait()`, `PATH` lookup | Not DSA |
| F6.2 | Exit status, process termination | Not DSA |
| F6.3, F6.4 | Terminal detection (`isatty()`), environment variables | Not DSA |
| F6.5 | Process state, current working directory | Not DSA |
| F6.6, F6.7 | Terminal output, ANSI cursor control | Not DSA |
| F6.8 | Reading repo metadata (`stat()`, `.rosetta/` config) | Not DSA |
| F6.9 | ANSI color, theme palette | Hash map (theme lookup) |
| F6.10 | Process and job state (`jobs`), health check (`doctor`) | Queue (job list) |
| F6.11 | Timers, `SIGALRM` or `usleep()`, screen redraw | Not DSA |
| F6.12 | Read-eval-print loop, input handling | Not DSA |
| F6.13 | Pipes, `dup2()`, file descriptors | Not DSA |
| F6.14 | Shell built-ins, process state | Not DSA |
| F6.15 | Signals (`SIGINT`, `SIGCHLD`) | Not DSA |

### Exit Criteria

- Typing `rosetta` from bash and from fish both open the prompt, and `exit` returns to the same shell.
- The banner shows correct project data after `init`, `add`, and `commit`.
- `rosetta --quiet` and `rosetta | cat` print no banner and no escape codes.
- A pipe such as `rosetta log | grep fix` returns only matching lines.
- Ctrl+C during a long command returns to the `rosetta>` prompt, and the session stays open.
- The banner fits in 80 columns. In a narrower terminal, only the project panel is shown.

---

## 10. 📐 Architecture

```
┌──────────────────────────────────────────────┐
│  Interfaces                                  │
│  Shell + Banner │ CLI parser │ Plain-English │ TUI │
└──────────────────────┬───────────────────────┘
                       │  same commands
┌──────────────────────▼───────────────────────┐
│  Core Engine (C)                             │
│  Staging │ Commits │ Diff │ Branches │ GC    │
│  Access control │ Allocator │ Job queue      │
│  Find/filter │ Theme manager                 │
└──────────────────────┬───────────────────────┘
                       │
┌──────────────────────▼───────────────────────┐
│  Storage                                     │
│  Object store │ Lock file │ Journal          │
└──────────────────────────────────────────────┘

┌──────────────────────────────────────────────┐
│  GUI (TypeScript, optional client)           │
│  Tree view │ Status │ History │ Diff         │
└──────────────────────┬───────────────────────┘
                       │  rosetta --json (IPC)
                       ▼
                 Core Engine (C)
```

The shell, CLI, and TUI call the core engine directly. The GUI is a separate client that runs `rosetta --json` commands and reads the JSON output. It never touches `.rosetta/` directly, so every interface behaves the same way.

### Repository Layout (on disk)

```
my-project/
├── .rosetta/
│   ├── objects/      # content-addressed snapshots (SHA-256 names)
│   ├── refs/         # branch heads
│   ├── index         # staging area
│   ├── jobs.queue    # FIFO job queue (background and scheduled work)
│   ├── journal.log   # write-ahead log for crash recovery
│   ├── lock          # lock file held during commit
│   └── config        # user, theme, settings, auto-save flag and interval
└── (your files)
```

---

## 11. 🛡️ Non-Functional Requirements (Production Readiness)

| ID | Requirement | Target |
| --- | --- | --- |
| NFR1 | Language and build | C11, builds with `make` using gcc with `-std=c11 -Wall -Wextra -Werror` |
| NFR2 | Dependencies | The CLI and shell need only gcc, make, libreadline-dev, and python3. No network code, no external services. The optional GUI also needs Node.js |
| NFR3 | Platform | Linux (Ubuntu 22.04 or later) |
| NFR4 | Memory safety | Clean under AddressSanitizer and UndefinedBehaviorSanitizer; no leaks under `valgrind` |
| NFR5 | Error handling | Every system call return value is checked; errors give a clear message and a non-zero exit code |
| NFR6 | Data safety | No command leaves the repo in a half-written state, even when several run together |
| NFR7 | Testing | Unit tests for the hash, allocator, diff, parser, job queue, and contrast check; an end-to-end script for the demo |
| NFR8 | Documentation | README with install steps, command reference, and an OS-topic map |
| NFR9 | Code style | Consistent naming, a header per module, no global state except where justified |
| NFR10 | Security | Input paths are checked for `..` traversal; object files are read-only after commit |
| NFR11 | Performance | Commit of a 10 MB project completes in under 5 seconds on a typical lab machine |
| NFR12 | Accessibility | Every error message is written in plain English and suggests a next step |
| NFR13 | Theming | Colors come only from the active theme palette; no hard-coded escape codes outside the theme module |
| NFR14 | Accessibility (color) | `NO_COLOR` is honored; `high-contrast` meets WCAG AA |
| NFR15 | Shell behavior | `exit` returns the same exit code to the parent shell; Ctrl+C cancels only the running command |
| NFR16 | Terminal fit | The banner fits 80 columns; below 80, only the project panel is shown |
| NFR17 | Installation | `make install` copies `rosetta` to `/usr/local/bin`. The user's login shell is never changed |

---

## 12. 📊 Success Metrics

| Metric | Target |
| --- | --- |
| Core workflow works end to end | 100% |
| Every feature has an OS topic and a DSA note | 100% |
| Plain-English commands recognized | ≥ 90% of the test phrases in Appendix A |
| Fuzzy matching accepts typos within distance 2 | All test cases |
| Concurrency demo runs without corruption | Passes every run |
| Job queue runs jobs in FIFO order | Passes every run |
| Launch from bash and fish returns cleanly | Passes every run |
| Sanitizer and valgrind runs | Zero errors |
| Demo completes without errors | Yes |

---

## 13. ⚠️ Risks and Mitigations

| Risk | Impact | Mitigation |
| --- | --- | --- |
| Scope too large | Unfinished project | Build phases in order; stop at a working phase |
| Concurrency bugs | Corrupted repo | Lock file first, then test with two terminals |
| Memory bugs in C | Crashes, leaks | Sanitizers and valgrind in every test run |
| Hash collisions | Wrong file restored | SHA-256, and verify content on read |
| Lost data after crash | User loses work | Journal and atomic writes (write to temp, then rename) |
| Plain-English misreads | Wrong command runs | Dry run and confirmation before any change |
| Scheduled snapshots pile up | Queue grows, disk fills | Limit the queue length and skip a snapshot if no files changed |
| Shell complexity | Phase 6 runs late | Keep shell features to pipes, redirection, `cd`, `exit`, and Ctrl+C; CLI is the fallback |
| Terminal differences | Banner breaks on some terminals | Test on 80-column and wider terminals; fall back to the project panel |
| Name clash on macOS | Confusion with Apple's `rosetta` | Linux only (NFR3); state this in the README |
| Time pressure | Rushed GUI | GUI is optional and last |

---

## 14. 🎤 Demo Script (Final Presentation)

 1. Open a plain terminal. Type `rosetta`. The banner appears, and the audience sees the cobra and the project panel.
 2. `init` a project, then show `tree` with `[untracked]` labels.
 3. Ask in plain English: "show me files greater than 10 MB", and show the `find` output.
 4. `add` a file and show `[staged]`.
 5. `commit -m "first"`, then show `log` and the `[committed]` label.
 6. Pipe the output: `log | grep first`, showing how Rosetta works with other tools.
 7. Edit the file, show `[modified]`, then run `diff`.
 8. Show `size` and `status` (memory report) for the commit.
 9. Open two terminals and commit at the same time to show the lock. Run `jobs` to show the FIFO queue.
10. Kill the program mid-commit, restart, and run `doctor`.
11. Show `bench` results and explain the complexity.
12. Run `theme preview`, switch to `sunset` for the demo, then run `NO_COLOR=1 rosetta tree` to show the accessibility mode.
13. Type `exit`. The audience is back in the normal terminal. Each step names its OS topic, so the demo doubles as your explanation.

---

## 15. 📝 Changelog

| Version | Change |
| --- | --- |
| 1.0 | Initial PRD with five phases |
| 1.1 | Added F2.8–F2.9, F4.9–F4.12, F5.8; SHA-1 replaced by SHA-256; added repository layout and non-functional requirements |
| 1.2 | Added color themes (F5.9–F5.12), theme design section, NFR13–NFR14, and demo step; added plain-English file queries (F2.10), `find` command (F2.11), and Appendix A examples |
| 1.3 | FIFO chosen as the scheduling policy; `jobs` command added to F3.4; scheduled snapshots added as F5.13; GUI changed to a TypeScript client over `rosetta --json`; NFR2 updated for optional Node.js; architecture and repo layout updated; scheduling risk and demo step added |
| 1.4 | Added Phase 6 "Own the Terminal" (F6.1–F6.15): launch by name, exit to parent, startup banner with cobra and project panel, interactive prompt, pipes, built-ins, and signal handling; added NFR15–NFR17 and shell and terminal risks; punchier overview and phase headings; demo script updated for the banner and shell |

---

## Appendix A: 💬 Plain-English Examples

Each phrase is mapped by ordered rules in the parser. More specific rules come before broader ones, so "show me files greater than 10 MB" is matched before a general "show me" rule.

### Files and sizes

| You type | Rosetta runs | What you see |
| --- | --- | --- |
| "Show me files greater than 10 MB" | `rosetta find --larger-than 10MB` | Matching files with sizes |
| "Show files smaller than 1 KB" | `rosetta find --smaller-than 1KB` | Matching files with sizes |
| "Which files are bigger than 500 KB?" | `rosetta find --larger-than 500KB` | Matching files with sizes |
| "How much space is my project using?" | `rosetta size` | Total size, with deduplicated total |
| "Show my biggest folders" | `rosetta size --sort` | Folders ranked by size |
| "Show me files I changed today" | `rosetta find --modified-within 1d` | Files modified in the last 24 hours |
| "Show files I changed this week" | `rosetta find --modified-within 7d` | Files modified in the last 7 days |
| "Show new files I haven't saved yet" | `rosetta find --status untracked` | Untracked files |

### Saving and history

| You type | Rosetta runs | What you see |
| --- | --- | --- |
| "Make a new project called shop" | `rosetta init shop` | Project folder `shop/` created |
| "Save my work" | `rosetta commit` (asks for a message) | Snapshot saved with ID |
| "Save my work with the note fixed login" | `rosetta commit -m "fixed login"` | Snapshot saved with your note |
| "Show my history" | `rosetta log` | Commits, newest first |
| "Who saved this last?" | `rosetta log --limit 1` | Last commit and its author |
| "What changed since my last save?" | `rosetta status` | Modified and staged files |
| "What is waiting to run?" | `rosetta jobs` | Queued jobs in FIFO order |
| "Compare my file with the last save" | `rosetta diff` | Added and removed lines |
| "Undo my last save" | `rosetta undo --dry-run`, then asks to confirm | Plain-English summary of what would be undone |
| "Go back to yesterday's version" | `rosetta log`, then guided choice | You pick a commit, then Rosetta restores it |

### Starting and leaving Rosetta

| You type | Rosetta runs | What you see |
| --- | --- | --- |
| "Open Rosetta" | `rosetta` | Banner, then the `rosetta>` prompt |
| "Open Rosetta without the banner" | `rosetta --quiet` | The `rosetta>` prompt only |
| "Leave Rosetta" | `exit` | Back to the shell you came from |
| "Show my log, but only the fixes" | `log \| grep fix` | Matching commits only |

### Health and safety

| You type | Rosetta runs | What you see |
| --- | --- | --- |
| "Is my project healthy?" | `rosetta doctor` | Integrity report |
| "Check my project for problems" | `rosetta doctor` | Integrity report |
| "Save a backup every 10 minutes" | `rosetta autosave on --every 10m` | Auto-save turned on, with a snapshot every 10 minutes |
| "Turn off auto save" | `rosetta autosave off` | Auto-save turned off |
| "How much memory is Rosetta using?" | `rosetta status --memory` | Memory report |

### Display and themes

| You type | Rosetta runs | What you see |
| --- | --- | --- |
| "Show me the project tree" | `rosetta tree` | Tree with status labels |
| "Show the tree two levels deep with sizes" | `rosetta tree --depth 2 --size` | Limited tree with sizes |
| "Make the colors easier to read" | `theme high-contrast` | Colors switch to high contrast |
| "Turn off colors" | `NO_COLOR=1 rosetta tree` | Plain output, no color |
| "Show me the color themes" | `theme preview` | Sample of each status label |

### Typos and unclear requests

| You type | Rosetta does | Why |
| --- | --- | --- |
| "comit my stuff" | Runs `rosetta commit` | Fuzzy match, distance 2 |
| "shwo my hsitory" | Runs `rosetta log` | Fuzzy match on both words |
| "make it pretty" | Asks: "Do you want to change the color theme?" | Guided mode: yes or no question |
| "delete everything" | Refuses and explains; asks you to confirm with a dry run first | Destructive request, safety first |

Rosetta never runs a command it has not matched with confidence. When it is unsure, it asks one plain question instead of guessing.
