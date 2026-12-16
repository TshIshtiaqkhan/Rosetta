# Changes in this version

**Rename** `roseta` -> `rosetta` everywhere: binary, `.rosetta/` data folder, `ROSETTA_*` env vars, source, tests, docs.
Four hard-coded string lengths broke with the longer name and were fixed:
`.rosetta` path check, `ROSETTA1` commit header, `ROSETTAJOB1` job header and the
`ROSETTARLE1` compression magic (now computed with `sizeof`, so it cannot go out of sync again).
Repositories made with the old name must be re-initialised (`.roseta` is not read).

**Makefile**: `make install` / `make uninstall` (`PREFIX=/usr/local`, `DESTDIR` supported),
`-Werror` removed (a harmless `write()` warning broke the build on some glibc setups),
`make test` also builds and runs the new shell tests. The `write()` warning itself is fixed in `autosave.c`.

**Real shell** (`src/cli/shell_exec.c`, new):
external programs from `$PATH` (`fork` + `execvp`), pipes, `< > >> 2> 2>> 2>&1`,
`&&` `||` `;`, quoting, `$VAR`, `$?`, `~`, globs, `cd`/`pwd`/`exit` built-ins,
Ctrl-C stops the running command and not the shell, context-aware prompt
`rosetta (project:branch)>`. Rosetta commands: `rosetta <cmd>`, or the bare word when no
program has that name. The old built-in `ls` was removed (the real `ls` runs now).

**Bug fixed while testing**: Rosetta's typo correction replaced `argv[0]` with a static string,
which would have been freed by the new engine. Commands now get their own copy of `argv`.

**Docs**: README, useit.md and architecture.md now describe only what the code does
(banner, mascot, `--quiet`, `--animate`, terminal tint and `rosetta open rosetta` were
described but never implemented, so they were removed).

**Tests**: `src/tests/test_shell_exec.c` (engine, also clean under ASan/UBSan) and
`src/tests/test_phase6.py` (end-to-end through `rosetta shell`).
Note: `make test` phase 4 expects the owner check to block a commit, which cannot work
when the tests run as root. Run `make test` as a normal user.
