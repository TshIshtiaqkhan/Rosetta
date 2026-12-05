<img src="https://capsule-render.vercel.app/api?type=waving&color=0:00F7FF,100:007CF0&height=120&section=header" />

<p align="center">
  <img src="https://readme-typing-svg.demolab.com?font=Fira+Code&size=28&duration=2500&pause=1000&color=00F7FF&center=true&vCenter=true&width=600&lines=Rosetta;A+mini+Git-style+VCS+in+C11;Built+to+learn+OS+and+DSA" />
</p>

A mini Git-style version control system in C11, built as an OS lab: the
interesting parts — SHA-256, hash tables, circular queues, an LRU cache,
a free-list allocator, LCS diff, RLE compression, mark-and-sweep GC — are
implemented from scratch, not pulled from a library. Linux only; the C
standard library, POSIX, and readline are the only dependencies.

Phases 1–6 of the [PRD](src/docs/PRD.md) are done: core versioning,
plain-English and fuzzy commands, locking and crash recovery, background
jobs, branch/merge/GC, themes and the TUI, and an interactive shell.
The optional TypeScript GUI is the only unbuilt item.

## Build

Requires `gcc`, `make`, `python3`, and `libreadline-dev`.

```sh
make                        # build the rosetta binary
make test                   # C unit tests + Python integration tests
make SANITIZE=1 clean test  # same suite under ASan/UBSan
sudo make install           # to /usr/local/bin
```

## Try it

```sh
rosetta init demo
cd demo
echo "hello" > notes.txt
rosetta add notes.txt
rosetta commit -m "first"
rosetta log
rosetta                     # interactive shell, with banner
```

## Commands

Everything runs inside an initialized project.

```sh
rosetta init [dir]                  # create a repository
rosetta add <file>...               # stage files
rosetta remove <file>...            # stage deletions
rosetta commit -m "msg"             # save the staged snapshot
rosetta commit --dry-run            # preview without writing
rosetta commit --background         # queue the commit for the background runner
rosetta log [--limit N] [--graph]   # history, newest first
rosetta tree [--depth N] [--size] [--status] [--json] [--watch]
rosetta status [--memory]           # change summary; --memory adds allocator/LRU stats
rosetta find --larger-than 10MB     # also --smaller-than, --modified-within, --status
rosetta diff [file] [--staged]      # line diff against HEAD or the index
rosetta size [--sort]               # per-snapshot bytes, deduplicated totals
rosetta undo [--dry-run]            # revert the last add/remove/commit/checkout/merge
rosetta jobs                        # background commit queue (FIFO)
rosetta branch [name]               # list or create branches
rosetta checkout <name>             # switch branches
rosetta merge <name>                # three-way merge; refuses conflicts
rosetta gc                          # drop unreachable objects and commits
rosetta login <name> / whoami       # set / show the commit author
rosetta doctor                      # read-only integrity check
rosetta bench                       # time commits at 1 KB to 1 MB
rosetta theme [name|preview|list]   # high-contrast (default), ocean, forest, sunset, mono
rosetta autosave on|off|status [--every 10m]  # detached auto-save watcher
rosetta tui                         # three-panel terminal UI
rosetta help [command]              # help with examples
```

Plain-English phrases and typos work too (Levenshtein distance 2):

```sh
rosetta "save my work with the note fixed login"   # commit -m "fixed login"
rosetta "what changed since my last save?"         # status
rosetta "show me files greater than 10 MB"         # find --larger-than 10MB
rosetta "undo my last save"                        # undo
rosetta comit -m "typo"                            # still runs commit
```

## The shell

`rosetta` with no arguments opens an interactive shell, prompted
`rosetta (<project>:<branch>)>` inside a repository:

- Plain commands (`ls`, `cd`, `grep`, ...) run as a normal POSIX shell.
- `rosetta <command>` runs a VCS command. Pipes (`|`), redirection
  (`<`, `>`, `>>`, `2>`), chaining (`&&`, `||`, `;`), history, and Tab
  completion all work.
- Startup shows a neofetch-style banner (`--quiet` skips it, `--animate`
  waves the mascot) and tints the terminal background to the theme.
- Ctrl-C cancels only the current command; `exit [code]` or Ctrl-D leaves.

Long output pages through `$PAGER` on a TTY. Colour needs a TTY and turns
off under `NO_COLOR` or `TERM=dumb`.

## What it teaches

| Idea | Where |
| --- | --- |
| SHA-256 content addressing and dedup | object store, read-back verification |
| FIFO circular queue | staging index, background jobs, autosave |
| Hash table | synonym lookup, per-add dedup |
| Levenshtein distance | fuzzy command matching |
| `flock`, write-ahead journal, atomic `rename()` | locking, crash recovery, commits |
| Commit DAG, merge-base, three-way merge | branch / checkout / merge |
| Mark-and-sweep reachability | `gc` |
| LRU + first-fit free-list allocator (1 MiB arena) | commit cache, `status --memory` |
| LCS dynamic programming | `diff` |
| Run-length encoding | object compression |
| `mmap()` | large object reads (64 KiB and up) |
| `fork`/`execvp`/`waitpid`, `pipe`/`dup2`, `sigaction` | shell, background commits |
| WCAG AA contrast, `isatty()` | themes and colour policy |

The full feature-by-feature mapping lives in the [PRD](src/docs/PRD.md).

## Docs

- `src/docs/PRD.md` — requirements, phase by phase, with the OS/DSA mapping
- `src/docs/architecture.md` — modules, `.rosetta/` layout, data flows
- `src/docs/status.md` — what is done and how it is verified
- `src/docs/learn.md` — walkthrough of the Phase 1 concepts
- `useit.md` — detailed usage guide with an example per command

<img src="https://capsule-render.vercel.app/api?type=waving&color=0:007CF0,100:00F7FF&height=120&section=footer" />
