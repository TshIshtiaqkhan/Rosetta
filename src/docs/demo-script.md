# Rosetta Live Demo — "The OS Is the Product"

**Length:** 12 minutes + Q&A. **Setup:** one laptop, two terminals, no slides until Q&A.
**Promise:** "In 12 minutes: file systems, processes, pipes, FIFO scheduling, and locks.
Not diagrams — a program you can type at."

---

## The sentence to open and close with

> "Git is a file format pretending to be a program.
> Rosetta is an operating system pretending to be Git."

Say it once at 0:00, once at the end. Everything in between is evidence.

---

## Cast

| Terminal | Role |
|---|---|
| **A** | the demo repo — Acts 1–5 |
| **B** | the rival writer — Act 5 only |
| **C** (optional) | editor open at `src/cli/shell.c`, `src/core/lock.c`, `src/core/jobs.c` |

---

## Pre-flight — do this 15 minutes before

```bash
# 1. Build and put the binary on PATH
cd /path/to/Rosetta && make
export PATH="$PWD:$PATH"

# 2. Never let the pager steal the screen mid-demo
export ROSETTA_NO_PAGER=1

# 3. Colours ON, 256-colour terminal
unset NO_COLOR ROSETTA_NO_COLOR
export TERM=xterm-256color

# 4. Prove the three external tools exist
command -v flock stat sha256sum
```

Checklist:

- Terminal **100 × 30** or larger; font with Unicode half-block support
  (JetBrains Mono, Fira Code, or similar) for the mascot.
- Theme: set `rosetta theme sunset` once inside the demo repo after its first
  `init` (Act 1 does this); the choice persists in `.rosetta/config`.
- `rosetta --animate` once to confirm the banner draws and restores the background on `exit`.
- Start from a **clean folder**: `rm -rf ~/rosetta-demo`.
- Keep a second terminal already `cd`'d into the repo for Act 5 so you never fumble `cd`.
- Record a full rehearsal with `asciinema rec` — that is your fallback video.

**Reset to the starting line (run before each rehearsal):**

```bash
rm -rf ~/rosetta-demo && mkdir -p ~/rosetta-demo
# Act 1 builds everything from here; no setup needed.
```

---

## Run sheet

| Clock | Act | OS chapter |
|---|---|---|
| 0:00 | Cold open | — |
| 0:40 | 1. Filesystem | directories, inodes, `stat`, `open/read/write`, integrity |
| 3:10 | 2. Processes | `fork`, `exec`, `wait`, PID/PPID, signals |
| 4:40 | 3. IPC pipes | `pipe`, `dup2`, file descriptors, redirection |
| 6:40 | 4. Scheduling | FIFO queue, process states, fairness |
| 8:40 | 5. Sync & locks | `flock`, race conditions, atomicity, bounded wait |
| 11:20 | Close | the callback |

If you are running late: cut the third background job in Act 4 and the `2>` in Act 3.
**Never cut Act 5.**

---

## Act 0 — Cold open (0:00–0:40)

From a plain bash prompt, outside any project:

```bash
rosetta --animate
```

The splash screen draws: ASCII `ROSETTA`, the waving pixel mascot, system panel,
16-colour palette, status bar. Wait for it to finish. Let the room look.

> **Say:** "This is not ncurses. There is no system shell underneath it.
> The tokenizer, the pipes, the redirection, the signal handling — every line of
> this is C11 calling POSIX directly. And inside it is a Git.
> Git is a file format pretending to be a program. Rosetta is an operating system
> pretending to be Git. In the next ten minutes you'll see five chapters of your
> OS course run at the same time."

```bash
exit
```

---

## Act 1 — Filesystem: a name, an inode, a hash (0:40–3:10)

**Goal:** show that a repository is just directories and files, and that content
addressing is a filesystem idea — not magic.

```bash
mkdir ~/rosetta-demo && cd ~/rosetta-demo

rosetta init
rosetta login Ada
rosetta theme sunset

printf 'hello\n' > notes.txt
rosetta tree
```

Expected:

```text
Initialized Rosetta repository in /home/you/rosetta-demo/.rosetta
Your project is ready to save versions.
You are now saving snapshots as Ada.
Theme set to 'sunset'.
[untracked] notes.txt
The labels show which files are saved, staged, changed, or new.
```

> **Say:** "`tree` just called `opendir`, `readdir` and `stat` on your folder.
> `untracked` means: I can see the name, I have never hashed the bytes."

```bash
rosetta add notes.txt
rosetta tree
rosetta commit -m "first"
```

Expected:

```text
Staged notes.txt
[staged] notes.txt
Committed as bdbf1e1b442a
```

> **Say:** "`add` is `open`, `read`, `write`: the bytes are copied into a temporary
> object. `commit` publishes it. Now look at what it actually wrote."

```bash
ls -a
ls .rosetta
stat -c 'inode=%i  mode=%a  size=%s  %n' notes.txt .rosetta/objects/*
sha256sum notes.txt
```

Expected (hash will differ; the point is the match):

```text
.  ..  .rosetta  notes.txt
commits  config  index  lock  objects  refs  undo
inode=7548  mode=664  size=6  notes.txt
inode=7549  mode=400  size=6  .rosetta/objects/5891b5b5...f6be03
5891b5b522d5df086d0ff0b110fbd9d21bb4fc7163af34d08286a2e846f6be03  notes.txt
```

> **SHOCK #1 — Say slowly:** "The file name *is* the content.
> `sha256sum` of `notes.txt` is the same 64 characters as the object's name.
> I don't store `notes.txt`; I store the hash of its bytes. The name `notes.txt`
> lives in the index and points at that hash. Change one byte and the object
> gets a different name."

Point at `mode=400`:

> "Read-only at the kernel level. Not a flag in my code — `chmod 0400`.
> The kernel is the last line of defence."

**Deduplication beat (20 seconds, high payoff):**

```bash
printf 'hello\n' > copy.txt
rosetta add copy.txt
ls .rosetta/objects | wc -l
```

Expected: `1`

> **Say:** "Two files. One object. Zero extra bytes. That is why the hash is the
> identity: identical content is the same content."

**Chapter on screen:** directories → inodes → `open/read/write` → `stat` → SHA-256
integrity → deduplication. Every Phase 1 feature in the PRD, visible in 90 seconds.

---

## Act 2 — Processes: you are inside one right now (3:10–4:40)

**Goal:** prove the prompt is a process, and that external commands are children
made with `fork`/`execvp`/`waitpid`.

```bash
rosetta --quiet
```

Prompt appears:

```text
rosetta (rosetta-demo:main)>
```

> **Say:** "The prompt shows the project and the branch. But the more interesting
> question is: what *is* this prompt?"

Type inside the Rosetta shell:

```text
ps -o pid,ppid,comm | grep -E 'rosetta|ps'
```

Expected (PIDs differ):

```text
 134464  134463 rosetta
 134465  134464 ps
```

> **SHOCK #2 — Say:** "134464 is the Rosetta shell. 134465 is `ps`.
> Look at the second column: `ps`'s parent is Rosetta. I didn't call `system()`.
> There is no bash in between. I called `fork()`, then `execvp()`, then `waitpid()`.
> The prompt is not a readline trick — it's a process you are standing inside of."

**Signal beat (optional, 15 seconds, very demo-friendly):**

```text
sleep 30
```

Press **Ctrl-C**. It returns to the prompt immediately.

```text
echo "still here"
```

> **Say:** "Ctrl-C sent `SIGINT` to the foreground process group. The child died,
> the shell ignored the signal, `waitpid` reaped the body, and the session is still
> open. That's signal handling and process reaping in one keystroke."

Stay in this shell for Act 3.

---

## Act 3 — IPC: a pipe is a kernel buffer with two fds (4:40–6:40)

**Goal:** show pipelines and redirection as `pipe` + `fork` + `dup2` + `execvp` +
`waitpid`, not as shell syntax.

Inside the same Rosetta shell:

```text
rosetta log | grep -c commit
```

Expected: `1` (one commit so far).

```text
rosetta log | grep "first"
```

Expected: just the matching message line, `    first`.

> **Say:** "`grep` has never heard of Rosetta. It doesn't know what a commit is.
> It reads file descriptor 0, exactly the way it reads a file. That's the Unix idea:
> everything is a file descriptor, and a pipe is just two of them backed by a
> kernel buffer."

Then the mechanics, on your fingers:

> "`pipe(fd)` gives me two descriptors. `fork()` twice. Child A does
> `dup2(fd[1], 1)` and becomes `grep`. Child B does `dup2(fd[0], 0)` and becomes
> `rosetta log`. Parent closes both ends and `waitpid`s twice. Five calls.
> That's the whole trick."

**Redirection beat:**

```text
rosetta log > history.txt
wc -l history.txt
rosetta log 2> /dev/null
```

> **Say:** "`>` is `open` with `O_TRUNC` plus `dup2` onto fd 1. `2>` is the same
> thing onto fd 2. No shell built-in magic — file descriptors are just integers."

Exit the shell:

```text
exit
```

Back in bash.

---

## Act 4 — Scheduling: FIFO is a policy, not an accident (6:40–8:40)

**Goal:** make a queue visible, show FIFO ordering, and name the trade-off.

In bash, still in `~/rosetta-demo`:

```bash
for n in 1 2 3; do
  printf "payload $n\n" > "part$n.txt"
  rosetta add "part$n.txt" > /dev/null
  rosetta commit --background -m "background save $n"
done
```

Expected:

```text
Background commit #1 queued. Check it with 'rosetta jobs'.
Background commit #2 queued. Check it with 'rosetta jobs'.
Background commit #3 queued. Check it with 'rosetta jobs'.
```

```bash
rosetta jobs
rosetta log --limit 3
```

Expected:

```text
Background jobs run in the order they were queued.
#1 [done] background save 1 -> 63f2ba69...
#2 [done] background save 2 -> 6b0b934f...
#3 [done] background save 3 -> fd794cdf...
```

```text
commit fd794cdf...   background save 3
commit 6b0b934f...   background save 2
commit 63f2ba69...   background save 1
```

> **SHOCK #3 — Say:** "Job records are numbered at queue time and drained in
> ascending ID: first in, first out. No priority inversion, no reordering, no
> starvation among equals. Each job is a file under `.rosetta/jobs/`, and a
> `.runner` lock makes sure exactly one runner drains the queue."

Then the engineering honesty:

> "FIFO is fair, not smart. One big save delays everyone behind it. Shortest-job-first
> would be faster on average and would starve the big job. Round-robin would be
> smoother for interactive work and worse for throughput. Every scheduler is a
> trade-off. I chose the one I can explain and you can inspect."

**Contrast beat:**

> "In the same program, `undo` is a **stack** — LIFO. Jobs are a **queue** — FIFO.
> Same course, two data structures, two policies, both visible with one command."

---

## Act 5 — Synchronization & locks: two writers, one inode (8:40–11:20)

**Goal:** the money shot. A concurrent writer is refused, nothing is half-written,
and the repo stays healthy.

**Terminal A** — grab the exact lock file Rosetta uses, hold it for 6 seconds:

```bash
flock .rosetta/lock sleep 6
```

**Terminal B** — race it:

```bash
printf 'racing change\n' >> notes.txt
rosetta add notes.txt

cat .rosetta/refs/HEAD
time rosetta commit -m "racing commit"; echo "exit=$?"
cat .rosetta/refs/HEAD
```

Expected:

```text
Could not create commit. Add files first and provide a message.
real    0m2.019s
exit=1
```

`HEAD` is **identical** before and after.

> **Say while it waits:** "Watch it sit there. It's not spinning — it's sleeping
> inside `flock` with a deadline. Default two seconds. If the lock doesn't come
> free, it gives up."

> **SHOCK #4 — point at the two HEAD lines:** "Same 64 characters.
> `exit=1`. The failed writer wrote **nothing**. Not half a commit. Not a partial
> index. Nothing. Atomicity here isn't a promise in a comment — it's the
> transaction file plus the lock."

Explain the *why*:

> "Why not `if (lock file exists) create it`? That's check-then-set, and between
> the check and the set the other process runs. TOCTOU. `flock` makes check and
> acquire one atomic kernel operation on an open file description. And if the
> process dies, the kernel drops the lock with the file descriptor — no stale
> lock to clean up by hand."

After Terminal A's `sleep` exits, in Terminal B:

```bash
rosetta commit -m "saved after lock"
rosetta doctor
```

Expected:

```text
Committed as 0efc48029acf
...
Everything looks healthy.
```

> **Say:** "Retry succeeds, and `doctor` re-hashes every object and checks every
> ref. Clean. The lock didn't make it slower in the happy path; it made the unhappy
> path safe."

Optional one-liner if asked about crash safety:

> "If the process dies mid-commit, `.rosetta/commit.txn` holds the old index and
> the old/new HEAD. The next command finishes or rolls back. That's the
> write-ahead journal — Phase 3 in the PRD."

---

## Act 6 — Close (11:20–12:00)

No slides. Hands off the keyboard.

> "Five chapters. **Files:** names, inodes, `stat`, content hashes.
> **Processes:** `fork`, `exec`, `wait`, signals.
> **IPC:** `pipe`, `dup2`, file descriptors.
> **Scheduling:** a FIFO queue with states.
> **Synchronization:** an atomic kernel lock and a bounded wait.
>
> One binary. C11 and POSIX. No ncurses, no libgit, no system shell.
> Every hash, queue, cache and allocator is hand-rolled.
>
> Git is a file format pretending to be a program.
> Rosetta is an operating system pretending to be Git."

Then: `make && make test` on screen for two seconds if they doubt it — the test
suite is the receipt.

---

## Q&A ammunition

| Question | 20-second answer |
|---|---|
| Why `flock` and not a lock file? | A lock file has TOCTOU and stale-lock problems. `flock` is atomic in the kernel and released automatically when the fd closes or the process dies. |
| What if the process is killed mid-commit? | `.rosetta/commit.txn` records old index + old/new HEAD; the next command finishes or rolls back. Objects are written to a temp file, `fsync`ed, then `rename`d. |
| Can it deadlock? | One repository lock, acquired in one place, with a deadline; the runner has its own lock taken after. No circular wait, and no unbounded sleep. |
| Why FIFO, not SJF or round-robin? | FIFO is predictable and starvation-free among equals. SJF needs burst estimates and starves long jobs; round-robin adds preemption complexity for little gain in a commit queue. |
| Why processes instead of threads? | Separate address spaces, failure isolation, and it matches the OS course. A crashed child can't corrupt the parent's heap. |
| Is a pipe IPC? | Yes: a unidirectional kernel byte stream, ~64 KB buffer, blocking when full or empty. `dup2` just points a standard fd at it. |
| How does the shell find `grep`? | `execvp` scans `$PATH`; exit code 127 = not found, 126 = found but not executable. |
| What happens on Ctrl-C? | `SIGINT` goes to the foreground process group; the shell ignores it, the child dies, `waitpid` reaps it, the prompt returns. |
| Why SHA-256? | Fixed 256-bit identity for arbitrary content, collision-resistant, and every read re-hashes and rejects a mismatch. |
| Where is the filesystem code? | `src/core/repository.c` (mkdir/open/read/write/rename), `src/core/watch.c` (`stat`/`readdir`), `src/cli/shell.c` (`fork`/pipe/dup2). |
| What is an inode, really? | The kernel's identity for a file's data and metadata; names are directory entries pointing at inodes. `stat -c %i` shows it; hard links share it. |
| Does dedup lose data? | No: the object is immutable and shared; the index/commit maps each path to the same digest. `size` reports the deduplicated total. |

---

## Failure playbook

| Symptom | Fix |
|---|---|
| `rosetta: command not found` | `export PATH="$PWD:$PATH"` from the repo, or `sudo make install`. |
| `log` opens `less` and blocks | `export ROSETTA_NO_PAGER=1`; press `q`. |
| No colour | Unset `NO_COLOR`/`ROSETTA_NO_COLOR`, check `TERM`, make sure stdout is a TTY. |
| Banner garbled | Font lacks half-blocks or terminal < 94 cols; use `rosetta --quiet` and move on. |
| Lock demo finishes too fast | `flock .rosetta/lock sleep 8`; start Terminal B only after A is running. |
| No `flock` binary | `python3 -c 'import fcntl,time; f=open(".rosetta/lock","w"); fcntl.flock(f,fcntl.LOCK_EX); time.sleep(6)'` |
| Blocked commit message says "Add files first" | That is the lock-timeout path (generic message). Point at the 2.0 s wait, `exit=1`, and the unchanged HEAD. |
| "Nothing is staged" on job 2/3 | The previous job consumed the index. Reset and re-run the loop exactly as written. |
| Everything is on fire | Play the `asciinema` rehearsal; keep narrating. The story survives without the terminal. |

---

## Rehearsal checklist

- [ ] Run the whole script twice with a timer; land between 11:00 and 12:30.
- [ ] Run it once in front of one person who will interrupt with "why?".
- [ ] Confirm every command's output matches this document on **your** machine.
- [ ] Record `asciinema rec rosetta-demo.cast` as the fallback.
- [ ] Practise the four shock lines out loud until they are one breath each:
      filename = content · `ps` shows the child · five syscalls make a pipe ·
      HEAD did not move.
- [ ] Decide the Q&A cutoff: "one more question, then I'll show the code."

---

## Optional pre-flight polish (6 lines, keeps tests green)

The lock-timeout message is currently generic, which weakens the best beat of the
demo. `rosetta_commit` already sets `errno = EBUSY`; `src/cli/main.c` can say so:

```c
/* add #include <errno.h> with the other system headers */
if (rosetta_commit(root, message, id) != 0) {
    if (errno == EBUSY)
        fprintf(stderr, "Could not create commit: another Rosetta command is using "
                        "this repository. Nothing was saved. Try again.\n");
    else
        fprintf(stderr, "Could not create commit. Add files first and provide a message.\n");
    return 1;
}
```

The existing tests assert the substring `"Could not create commit"`, so they still
pass. Apply it only if you want the refusal to explain itself on stage.
