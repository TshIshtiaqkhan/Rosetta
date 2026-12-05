# How to use Roseta

Roseta is a small version-control tool. You stage files, save snapshots, and
look back at history. Everything lives in a `.roseta/` folder inside your
project.

## 1. Build it

From this folder:

```bash
make
```

Then make the command available everywhere:

```bash
export PATH="$PWD:$PATH"
```

Check it:

```bash
roseta help
```

## 2. Quick start

Create a project and save your first snapshot:

```bash
mkdir ~/my-project
cd ~/my-project

roseta init
roseta login YourName

echo "hello" > notes.txt
roseta add notes.txt
roseta commit -m "first note"

roseta log
roseta tree
```

You should see the commit ID, and `tree` should label `notes.txt` as
`[committed]`.

## 3. Everyday commands

| Task | Command |
| --- | --- |
| Create a project | `roseta init` |
| Set your name | `roseta login Ada` |
| Stage files | `roseta add notes.txt other.txt` |
| Unstage / mark for deletion | `roseta remove old.txt` |
| Save a snapshot | `roseta commit -m "what changed"` |
| See history | `roseta log` |
| See files and status | `roseta tree` |
| See only changes | `roseta status` |
| Compare with last save | `roseta diff` |
| Show help | `roseta help` |

Status labels mean:

- `[committed]` — saved and unchanged
- `[staged]` — ready for the next snapshot
- `[modified]` — changed since the last snapshot
- `[untracked]` — new file, not added yet

## 4. A normal workflow

```bash
# edit a file
echo "more text" >> notes.txt

roseta status          # shows [modified]
roseta diff            # shows the added lines
roseta add notes.txt
roseta commit -m "add more text"
roseta log             # newest snapshot on top
```

## 5. Branches

```bash
roseta branch feature
roseta checkout feature

echo "feature work" > feature.txt
roseta add feature.txt
roseta commit -m "feature work"

roseta checkout main
roseta merge feature
roseta log --graph
```

`log --graph` draws the history with `HEAD` and branch labels.

## 6. Undo

```bash
roseta undo --dry-run   # preview
roseta undo             # restore the previous state
```

## 7. Background commits

```bash
roseta add notes.txt
roseta commit -m "background save" --background
roseta jobs
```

Jobs run in the order they were queued.

## 8. Finding and cleaning

```bash
roseta find --larger-than 10MB
roseta find --modified-within 7d
roseta find --status untracked

roseta size --sort
roseta gc
```

## 9. Themes

```bash
roseta theme                  # list themes
roseta theme preview          # show each label
roseta theme high-contrast    # choose one
```

The choice is remembered in `.roseta/config`.

Colour is disabled automatically when output is not a terminal, or when
`NO_COLOR` is set:

```bash
NO_COLOR=1 roseta tree
roseta tree | cat
```

## 10. Health check and benchmark

```bash
roseta doctor    # checks for missing or damaged data
roseta bench     # times snapshots at several file sizes
```

## 11. Watch mode and auto-save

Watch the tree and refresh when files change:

```bash
roseta tree --watch --interval 200
```

Press `Ctrl-C` to stop.

Auto-save works in the background:

```bash
roseta autosave on --every 1s
roseta autosave status

echo "changed" >> notes.txt
sleep 3
roseta log

roseta autosave off
```

A snapshot is only created when something actually changed.

## 12. Terminal UI and shell

```bash
roseta tui      # three-panel view: r refreshes, q quits
roseta shell    # interactive shell
```

Inside `roseta shell` you also get:

```text
pwd
ls
cd ..
exit
```

## 13. Plain English

Roseta understands simple phrases:

```bash
roseta show my history
roseta show me the project tree
roseta what changed since my last save
roseta is my project healthy
roseta make it pretty
```

## 14. Run the tests

```bash
make test
```

With sanitizers:

```bash
make SANITIZE=1 clean test
```

## 15. Tips

- Run `roseta` from inside the project you initialized.
- Use `roseta help <command>` for one command, e.g. `roseta help commit`.
- Long output pages through `less`. Skip it with `ROSETA_NO_PAGER=1 roseta log`.
- If a command says no repository was found, run `roseta init` in the
  project folder first.
