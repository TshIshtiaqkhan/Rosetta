<img src="https://capsule-render.vercel.app/api?type=waving&color=0:00F7FF,100:007CF0&height=120&section=header" />

<p align="center">
  <img src="https://readme-typing-svg.demolab.com?font=Fira+Code&size=28&duration=2500&pause=1000&color=00F7FF&center=true&vCenter=true&width=600&lines=Rosetta;How+to+use+it;Stage,+save,+look+back" />
</p>

# How to use Rosetta

Rosetta is a small version-control tool. You stage files, save snapshots, and
look back at history. Everything lives in a `.rosetta/` folder inside your
project.

## 1. Build it

You need `gcc`, `make`, `libreadline-dev`, `pkg-config`, and `python3` (for tests).

From this folder:

```bash
make
```

Then make the command available everywhere (or install it into `/usr/local/bin`):

```bash
export PATH="$PWD:$PATH"
# or:
sudo make install      # installs to /usr/local/bin (PREFIX=... to change)
```

Check it:

```bash
rosetta help
rosetta help commit
```

## 2. Quick start

Create a project and save your first snapshot:

```bash
mkdir ~/my-project
cd ~/my-project

rosetta init
rosetta login YourName
rosetta whoami

echo "hello" > notes.txt
rosetta add notes.txt
rosetta commit --dry-run -m "first note"   # preview before saving
rosetta commit -m "first note"

rosetta log
rosetta tree
```

You should see the commit ID, and `tree` should label `notes.txt` as
`[committed]`.

## 3. Everyday commands

| Task | Command |
| --- | --- |
| Create a project | `rosetta init [directory]` |
| Set / check your name | `rosetta login Ada` / `rosetta whoami` |
| Stage files | `rosetta add notes.txt other.txt` |
| Unstage / mark for deletion | `rosetta remove old.txt` |
| Preview a snapshot | `rosetta commit --dry-run -m "what changed"` |
| Save a snapshot | `rosetta commit -m "what changed"` |
| See history | `rosetta log [--limit N \| -n N \| --graph]` |
| See files and status | `rosetta tree [--depth N] [--size] [--status] [--json]` |
| See only changes | `rosetta status [--memory]` |
| Compare with last save | `rosetta diff [file] [--staged]` |
| Show help | `rosetta help [command]` |

Status labels mean:

- `[committed]` — saved and unchanged
- `[staged]` — ready for the next snapshot
- `[staged (working copy modified)]` — staged, then edited again on disk
- `[modified]` — changed since the last snapshot
- `[untracked]` — new file, not added yet

## 4. A normal workflow

```bash
# edit a file
echo "more text" >> notes.txt

rosetta status          # shows [modified]
rosetta diff            # shows unstaged changes against HEAD
rosetta add notes.txt
rosetta diff --staged   # shows staged changes against HEAD
rosetta commit -m "add more text"
rosetta log --limit 1   # latest snapshot on top
rosetta tree --depth 2 --size
```

Use `rosetta tree --json` when you want machine-readable tree output.

## 5. Branches

```bash
rosetta branch           # list branches
rosetta branch feature   # create branch
rosetta checkout feature

echo "feature work" > feature.txt
rosetta add feature.txt
rosetta commit -m "feature work"

rosetta checkout main
rosetta merge feature
rosetta log --graph
```

`log --graph` draws the history with `HEAD` and branch labels. `merge` performs
a three-way merge and refuses conflicts without modifying files.

## 6. Undo

```bash
rosetta undo --dry-run   # preview what would be restored
rosetta undo             # restore the previous add, remove, commit, checkout, or merge
```

## 7. Background commits

```bash
rosetta add notes.txt
rosetta commit -m "background save" --background
rosetta jobs
```

Jobs run in FIFO order (the order they were queued).

## 8. Finding and cleaning

```bash
rosetta find --larger-than 10MB
rosetta find --smaller-than 1KB
rosetta find --modified-within 7d
rosetta find --status untracked

rosetta size --sort
rosetta gc
```

## 9. Themes

```bash
rosetta theme                  # list themes (ocean, forest, sunset, mono, high-contrast)
rosetta theme list             # list themes
rosetta theme preview          # show each label
rosetta theme high-contrast    # choose one
```

The default theme is `high-contrast`. The choice is remembered in
`.rosetta/config`.

Colour is disabled automatically when output is not a terminal, or when
`NO_COLOR`, `ROSETTA_NO_COLOR`, or `TERM=dumb` is set:

```bash
NO_COLOR=1 rosetta tree
rosetta tree | cat
```

## 10. Health check, memory, and benchmark

```bash
rosetta doctor           # read-only check for missing or damaged data
rosetta status --memory  # arena size, allocator blocks, fragmentation, LRU stats
rosetta bench            # times add+commit at 1 KB, 10 KB, 100 KB, and 1 MB
```

## 11. Watch mode and auto-save

Watch the tree and refresh when files change (polling interval in ms, 50–60000):

```bash
rosetta tree --watch --interval 200
```

Press `Ctrl-C` to stop.

Auto-save works in the background (accepts durations like `30s`, `10m`, `2h`, `1d`):

```bash
rosetta autosave on --every 1s
rosetta autosave status

echo "changed" >> notes.txt
sleep 3
rosetta log

rosetta autosave off
```

`rosetta autosave --every 10m` also turns auto-save on with that interval. A
snapshot is only created when something actually changed.

## 12. Terminal UI and interactive shell

```bash
rosetta tui          # three-panel view: r refreshes, q or Ctrl-C quits
rosetta              # interactive Rosetta shell (when run in a terminal)
rosetta shell        # same shell, started explicitly (also works with piped input)
```

The prompt is `rosetta>`, or `rosetta (<project>:<branch>)>` inside a repository.
Every line is split into commands by Rosetta's own parser (no `/bin/sh`) and run
like this:

- **Built-ins:** `cd`, `pwd`, `exit [code]` (and `quit`). They change the shell's
  own state, so they run inside the shell.
- **Programs run directly:** anything found in `$PATH` (`ls`, `mkdir`, `cat`,
  `grep`, `find`, `diff`, `tree` ...) runs as a real child process (`fork` +
  `execvp`).
- **`rosetta ...` runs Rosetta commands:** everything after `rosetta` is a
  Rosetta command or a plain-English phrase, e.g. `rosetta commit -m "first"`,
  `rosetta "show my history"`, `rosetta log | grep fix`. A bare `rosetta` shows
  help.
- **Bare Rosetta words still work** when no program has that name (`add a.txt`,
  `commit -m x`, `show my history`, a typo like `comit`). When a program with
  the same name exists (`diff`, `find`, `tree`), the program wins, so use the
  `rosetta` prefix for the Rosetta version.

What a line can contain:

| Feature | Syntax |
|---|---|
| Pipes | `a \| b \| c` |
| Redirection | `< in`, `> out`, `>> out`, `2> err`, `2>> err`, `2>&1` |
| Chaining | `a && b` (only if a succeeded), `a \|\| b` (only if a failed), `a ; b` |
| Quoting | `'literal'`, `"with $VARS"`, `\\` escape |
| Expansion | `~`, `$VAR`, `${VAR}`, `$?` (last exit status), globs `*.c`, `?`, `[a-z]` |

Also: Readline arrow-key history (saved in `.rosetta/history`), Tab completion of
Rosetta commands, options and file names, and `Ctrl-C` cancels the running
command without closing the shell. Not supported: background jobs with `&`,
here-documents, and shell scripting (`if`, `for`).

```text
whoami                         # runs the system whoami
mkdir -p demo && cd demo       # normal shell commands
rosetta init                   # Rosetta command via 'rosetta <cmd>'
rosetta whoami                 # Rosetta author
rosetta log | grep fix
rosetta find --larger-than 10MB > big.txt
ls *.c && rosetta add *.c
false ; echo $?                # prints 1
exit                           # leaves with the last command's exit code (or e.g. exit 0)
```

## 13. Plain English and fuzzy matching

Rosetta understands simple phrases, file queries, and typos within Levenshtein
distance 2:

```bash
rosetta "show me files greater than 10 MB"
rosetta "show files smaller than 1 KB"
rosetta "show me files I changed today"
rosetta "show new files I haven't saved yet"
rosetta "save my work with the note fixed login"
rosetta "make a new project called shop"
rosetta show my history
rosetta show me the project tree
rosetta what changed since my last save
rosetta is my project healthy
rosetta make it pretty
rosetta comit -m "typo still works"
```

Destructive requests like `"delete everything"` are refused with an explanation.
Unknown input in interactive mode asks a yes/no question instead of guessing.

## 14. Run the tests

```bash
make test
```

With sanitizers:

```bash
make SANITIZE=1 clean test
```

## 15. Tips

- Run `rosetta` from inside the project you initialized.
- Use `rosetta help <command>` for one command, e.g. `rosetta help commit`.
- Long output pages through `$PAGER` or `less -FRX` on a terminal. Skip it with `ROSETTA_NO_PAGER=1 rosetta log`.
- Commits are restricted to the repository owner UID stored in `.rosetta/config` (or root), and commit files are stored read-only (`0400`).
- If a command says no repository was found, run `rosetta init` in the project folder first.
- The optional TypeScript GUI (`gui/`) is not built yet; `rosetta tree --json` provides JSON output today.

<img src="https://capsule-render.vercel.app/api?type=waving&color=0:007CF0,100:00F7FF&height=120&section=footer" />
