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

## Try it

Requires `gcc`, `make`, `python3`, and `libreadline-dev`.

```sh
make && make test
sudo make install    # or run ./rosetta from the repo
rosetta              # enter the shell
```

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

The full command reference lives in [useit.md](useit.md); the design in
the [PRD](src/docs/PRD.md) and the [architecture notes](src/docs/architecture.md).

<img src="https://capsule-render.vercel.app/api?type=waving&color=0:007CF0,100:00F7FF&height=120&section=footer" />
