<img src="https://capsule-render.vercel.app/api?type=waving&color=0:00F7FF,100:007CF0&height=120&section=header" />

<p align="center">
  <img src="https://readme-typing-svg.demolab.com?font=Fira+Code&size=28&duration=2500&pause=1000&color=00F7FF&center=true&vCenter=true&width=600&lines=Rosetta;Own+the+terminal;A+shell+with+a+mini+Git+inside" />
</p>

## The problem

Linux is powerful, but its command line is hard to use — especially for
students and new users who have just moved to it. The problem is not
understanding, it is remembering: thousands of commands, each with its
own options, where one wrong flag either fails or does something you did
not intend. Version-control tools add a second layer of the same
memorisation, so a beginner ends up fighting two opaque interfaces at
once. Rosetta came into the picture for exactly this reason.

Rosetta treats the command line as something to be made usable, not
merely powerful. Commands you already know still work exactly as they do
anywhere else, but common actions can also be said in plain English —
`rosetta "save my work with the note fixed login"` — `help` shows an
example for every command, and fuzzy matching recovers from typos
instead of failing. Underneath the shell runs a complete, crash-safe
version-control system written from scratch, so saving, comparing, and
restoring your work never depends on another black box.

## The shell

Rosetta is an interactive terminal shell written from scratch in C11:
its own tokenizer, pipelines, redirection, and signal handling, built
directly on POSIX instead of `/bin/sh`. Processes, pipes, signals, and
file-system behaviour stay visible, which is the point of the project.
Linux only; C11, POSIX, and readline are the only dependencies.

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

Pipelines with `|`, redirection with `<`, `>`, `>>`, `2>`, `2>&1`,
chaining with `&&`, `||`, `;`, quoting, `$VAR`, `$?`, `~` and `*.c` globs,
`$PATH` lookup, a context-aware prompt, tab completion, persistent
history, and a Ctrl-C that kills the running command, not the shell. Only
`cd`, `pwd`, and `exit` are built in, because they change shell state;
everything else runs as a real child process (`fork` + `execvp`). Type
Rosetta commands as `rosetta <command>`, for example
`rosetta log | grep fix`. Not supported: `&` background jobs and shell
scripting.

Rosetta is also careful on your behalf: typos resolve within Levenshtein
distance 2, uncertain matches ask before they act, destructive requests
like "delete everything" are refused with an explanation, and every
mutation can be undone. `help` lists every command with a one-line
explanation and an example.

## The mini Git inside

The version-control half is hand-rolled too — SHA-256 content
addressing, a FIFO staging queue, hash tables, an LRU cache, a free-list
allocator, LCS diff, RLE compression, mark-and-sweep GC, `flock()`
locking, and a write-ahead journal. Every commit is an immutable file
whose ID is the SHA-256 of its own bytes; an interrupted commit is
finished or rolled back from the journal by the next command.

```sh
rosetta add|commit|log|tree|status|diff    # save and inspect work
rosetta branch|checkout|merge              # branches, three-way merge
rosetta undo|gc|doctor|bench               # revert, clean, verify, measure
rosetta theme <name>                       # high-contrast (default), ocean, forest, sunset, mono
```

## Try it

```sh
sudo apt install build-essential libreadline-dev pkg-config python3
make && make test
sudo make install     # or just run ./rosetta from the repo
rosetta
```

The full command reference lives in [useit.md](useit.md); the design in
the [PRD](src/docs/PRD.md) and the [architecture
notes](src/docs/architecture.md).

A term project by Muhammad Ishtiaq and Umair Ahmad — Computer Software
Engineering, University of Engineering and Technology Mardan.

<img src="https://capsule-render.vercel.app/api?type=waving&color=0:007CF0,100:00F7FF&height=120&section=footer" />
