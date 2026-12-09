<img src="https://capsule-render.vercel.app/api?type=waving&color=0:00F7FF,100:007CF0&height=120&section=header" />

<p align="center">
  <img src="https://readme-typing-svg.demolab.com?font=Fira+Code&size=28&duration=2500&pause=1000&color=00F7FF&center=true&vCenter=true&width=600&lines=Rosetta;Own+the+terminal;A+shell+with+a+mini+Git+inside" />
</p>

Rosetta is an interactive terminal shell written from scratch in C11 —
its own tokenizer, pipelines, redirection, and signal handling, with no
system shell and no ncurses underneath. It also carries a mini
Git-style version-control system built the same way: every hash, queue,
cache, and allocator is hand-rolled. Linux only; C11, POSIX, and
readline are the only dependencies.

## Why Rosetta

The Linux command line is not hard because it is weak. It is hard
because it has to be memorised: thousands of commands, each with its
own flags and syntax, and one wrong option either fails or does the
wrong thing. Rosetta lowers that barrier without hiding the machine.

- **Say it in plain English.** `rosetta "save my work with the note
  fixed login"` and `rosetta "show files greater than 10 MB"` map onto
  the same commands as the terse forms.
- **Typos are forgiven.** Command names and phrases resolve within
  Levenshtein distance 2, with confirmation when the match is uncertain.
- **Nothing is a guess.** `help` gives every command a one-line
  explanation and an example; `help <command>` goes deeper.
- **Destructive requests are refused.** "delete everything" is stopped
  with an explanation, `commit` and `undo` support `--dry-run`, and
  every mutation can be reverted with `undo`.
- **The machinery stays visible.** Under the friendly surface is an
  ordinary POSIX shell and a SHA-256 content-addressed store, so the
  operating-system behaviour is still there to study.

## The shell

```text
$ rosetta init demo && cd demo
$ rosetta
rosetta (demo:main)> echo "hello" > notes.txt
rosetta (demo:main)> rosetta add notes.txt
Staged notes.txt
rosetta (demo:main)> rosetta commit -m "first"
Committed as 6e2a91c4d0e2
rosetta (demo:main)> rosetta "what changed since my last save?"
rosetta (demo:main)> pwd
/home/you/demo
```

- **Real pipelines and redirection** — `|`, `<`, `>`, `>>`, `2>`, and
  `&&` / `||` / `;` chaining, built on `pipe()`, `dup2()`,
  `fork()`/`execvp()`/`waitpid()`.
- **Plain commands stay plain** — `ls`, `grep`, anything on `$PATH`
  runs as itself. `rosetta <cmd>` runs a version-control command, and
  plain English works too: `rosetta "show my history"`.
- **Built-ins that must be built in** — only `cd`, `pwd`, and
  `exit`/`quit` run inside the shell, because they change shell state;
  every other command is a child process.
- **Ctrl-C kills the command, not the shell** — `sigaction()` cancels
  the foreground child or the current input line and returns to the
  prompt; `exit [code]` leaves for real.
- **A prompt with context** — `rosetta (<project>:<branch>)>` follows
  you across `cd` and `checkout`, colored by your theme.
- **Line editing that remembers** — Readline tab completion and a
  1000-entry history persisted to `.rosetta/history`.
- **A startup worth watching** — ASCII title, waving pixel mascot
  (`--animate`), system info panel, palette bar, and an `OSC 11`
  terminal tint in your theme's colors. `--quiet` skips all of it.

## The mini Git inside

Same rule as the shell: everything hand-rolled, nothing borrowed —
SHA-256 content addressing, a FIFO staging queue, hash tables, an LRU
cache, a free-list allocator, LCS diff, RLE compression, mark-and-sweep
GC, `flock()` locking, and a write-ahead journal.

```sh
rosetta add|remove|commit          # stage and save snapshots
rosetta log|tree|status|diff       # inspect history and changes
rosetta branch|checkout|merge      # branches, three-way merge
rosetta gc|doctor|bench|undo       # clean, verify, benchmark, revert
rosetta theme <name>               # high-contrast (default), ocean, forest, sunset, mono
```

Every commit is an immutable record whose ID is the SHA-256 of its own
bytes. Objects are stored once, verified on read, RLE-packed only when
that makes them smaller, and published with a temporary file that is
`fsync`ed and then `rename`d. Writers serialise on `.rosetta/lock`; an
interrupted commit is finished or rolled back from `journal.log` by the
next command.

## Measured

`make test` passes every C unit test and the six phase integration
suites with `-Wall -Wextra -Werror`; the sanitizer build passes too.
`rosetta bench` times a full add-plus-commit of one file:

| Snapshot size | Time   | Throughput |
|---------------|--------|------------|
| 1.0 KB        | 0.4 ms | 2.6 MB/s   |
| 10.0 KB       | 0.6 ms | 16.9 MB/s  |
| 100.0 KB      | 1.7 ms | 56.0 MB/s  |
| 1.0 MB        | 12.5 ms| 80.0 MB/s  |

Small snapshots are dominated by fixed costs; the data path scales to
80 MB/s at 1 MB.

## What it is built from

| Operating-system idea | Where it shows up in Rosetta |
|-----------------------|------------------------------|
| Process creation      | `fork` / `execvp` / `waitpid`, with `127` and `126` exit codes |
| IPC                   | `pipe` and `dup2` for pipelines and redirection |
| Signals               | `SIGINT` cancellation, `SIGTERM` for watchers |
| File systems          | `stat`, `opendir`/`readdir`, `realpath`, `mkdir`, `unlink` |
| Durable writes        | temp file → `fsync` → `rename`, `0400` commit files |
| Crash recovery        | write-ahead `journal.log`, replayed by `rosetta_recover` |
| Mutual exclusion      | `flock` on the repository lock and the job-runner lock |
| Virtual memory        | `mmap` for objects at or above 64 KiB |
| Protection            | owner check with `EPERM`, `chmod 0400` |
| Terminal control      | `termios` raw mode, `ioctl(TIOCGWINSZ)`, ANSI/OSC escapes |
| Heap and caches       | first-fit free-list allocator, capacity-8 LRU cache |

## Try it

Requires `gcc`, `make`, `python3`, and `libreadline-dev`.

```sh
make && make test
sudo make install    # or run ./rosetta from the repo
rosetta              # enter the shell
```

The full command reference lives in [useit.md](useit.md); the design in
the [PRD](src/docs/PRD.md) and the [architecture notes](src/docs/architecture.md).

<img src="https://capsule-render.vercel.app/api?type=waving&color=0:007CF0,100:00F7FF&height=120&section=footer" />
