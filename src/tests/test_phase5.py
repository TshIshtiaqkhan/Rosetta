import pathlib
import re
import shutil
import subprocess
import tempfile
import time

ROSETTA = pathlib.Path(__file__).resolve().parents[2] / "rosetta"


def run(cwd, *args, expected=0, env=None):
    result = subprocess.run(
        [str(ROSETTA), *args], cwd=cwd, text=True, capture_output=True, env=env
    )
    if result.returncode != expected:
        raise AssertionError(
            f"{args}: expected {expected}, got {result.returncode}\n{result.stdout}\n{result.stderr}"
        )
    return result


def strip_ansi(text):
    text = re.sub(r"\x1b\][^\x07\x1b]*(?:\x07|\x1b\\)", "", text)
    return re.sub(r"\x1b\[[0-9;?]*[a-zA-Z]", "", text)


def scripted(cwd, command, lines, env=None):
    script = shutil.which("script")
    if script is None:
        return None
    result = subprocess.run(
        [script, "-qec", command, "/dev/null"],
        cwd=cwd,
        input="\n".join(lines) + "\n",
        text=True,
        capture_output=True,
        env=env,
    )
    return result.stdout


def setup_repo(base, name, author="Ada"):
    root = base / name
    root.mkdir()
    run(root, "init")
    run(root, "login", author)
    (root / "a.txt").write_text("hello\n", encoding="utf-8")
    run(root, "add", "a.txt")
    run(root, "commit", "-m", "first snapshot")
    return root


def object_files(root):
    return sorted((root / ".rosetta" / "objects").iterdir())


def main():
    with tempfile.TemporaryDirectory(prefix="rosetta-phase5-") as temporary:
        base = pathlib.Path(temporary)
        root = setup_repo(base, "project")

        # --- themes -------------------------------------------------------
        listed = run(root, "theme").stdout
        for name in ["ocean", "forest", "sunset", "mono", "high-contrast"]:
            assert name in listed, name
        assert "Available themes" in listed

        assert "Theme set to 'forest'" in run(root, "theme", "forest").stdout
        assert "Theme: forest" in run(root, "theme", "preview").stdout
        assert "Theme: forest" in run(root, "theme", "preview").stdout
        run(root, "theme", "neon", expected=1)
        assert "Theme set to 'ocean'" in run(root, "theme", "ocean").stdout

        # Colour is on for a terminal, and NO_COLOR switches it off.
        pty_env = {"PATH": "/usr/bin:/bin", "TERM": "xterm-256color", "ROSETTA_NO_PAGER": "1"}
        colored = scripted(root, f"{ROSETTA} tree", [], env=pty_env) or ""
        assert "\x1b[38;2;" in colored, colored
        plain_env = dict(pty_env)
        plain_env["NO_COLOR"] = "1"
        plain = scripted(root, f"{ROSETTA} tree", [], env=plain_env) or ""
        assert "\x1b[38;2;" not in plain, plain

        # --- doctor -------------------------------------------------------
        healthy = run(root, "doctor")
        assert "Everything looks healthy." in healthy.stdout
        assert "repository layout: ok" in healthy.stdout
        assert "stale" not in healthy.stdout.lower()

        broken = setup_repo(base, "broken")
        victim = object_files(broken)[0]
        victim.unlink()
        ill = run(broken, "doctor", expected=1)
        assert "missing or corrupt" in ill.stdout, ill.stdout
        assert "Found 1 problem" in ill.stdout or "Found 2 problems" in ill.stdout

        # A stale auto-save pid file is reported, not acted on.
        (broken / ".rosetta" / "autosave.pid").write_text("999999\n", encoding="utf-8")
        stale = run(broken, "doctor", expected=1)
        assert "stale auto-save process file" in stale.stdout

        # --- bench --------------------------------------------------------
        bench = run(root, "bench").stdout
        for size in ["1.0 KB", "10.0 KB", "100.0 KB", "1.0 MB"]:
            assert size in bench, size
        assert "Throughput" in bench

        # --- graph --------------------------------------------------------
        run(root, "branch", "feature")
        (root / "a.txt").write_text("hello again\n", encoding="utf-8")
        run(root, "add", "a.txt")
        run(root, "commit", "-m", "second snapshot")
        graph = run(root, "log", "--graph").stdout
        assert "*" in graph
        assert "(HEAD -> main)" in graph, graph
        assert "feature" in graph, graph
        assert "second snapshot" in graph and "first snapshot" in graph

        limited = run(root, "log", "--graph", "--limit", "1").stdout
        assert "second snapshot" in limited and "first snapshot" not in limited

        # --- paged output is bypassed when stdout is not a terminal ------
        long_output = run(root, "log").stdout
        assert "\x1b[" not in long_output
        assert "second snapshot" in long_output

        # --- tree --watch -------------------------------------------------
        watch = subprocess.run(
            ["timeout", "1", str(ROSETTA), "tree", "--watch", "--interval", "100"],
            cwd=root,
            text=True,
            capture_output=True,
        )
        assert "Watching for changes" in watch.stdout
        assert "Stopped watching." in watch.stdout
        assert "[committed]" in watch.stdout

        # --- auto-save ----------------------------------------------------
        try:
            status = run(root, "autosave", "status").stdout
            assert "Auto-save is off." in status
            run(root, "autosave", "on", "--every", "1s")
            assert "Auto-save is on" in run(root, "autosave", "status").stdout
            (root / "a.txt").write_text("autosaved change\n", encoding="utf-8")
            deadline = time.time() + 8
            while time.time() < deadline:
                if "autosave" in run(root, "log", "--limit", "2").stdout:
                    break
                time.sleep(0.4)
            else:
                raise AssertionError("auto-save did not create a snapshot")
            run(root, "autosave", "off")
            assert "Auto-save is off." in run(root, "autosave", "status").stdout
        finally:
            run(root, "autosave", "off", expected=0)

        # --- TUI ----------------------------------------------------------
        tui = scripted(root, f"{ROSETTA} tui", ["q"], env=pty_env) or ""
        clean = strip_ansi(tui)
        assert "Rosetta" in clean
        for panel in ["Files", "Status", "History"]:
            assert panel in clean, panel
        assert "q quit" in clean

        # --- mini shell built-ins ----------------------------------------
        shell = scripted(
            root,
            f"{ROSETTA} shell",
            ["pwd", "ls", "cd ..", "pwd", "exit"],
            env=pty_env,
        ) or ""
        shell_clean = strip_ansi(shell)
        assert str(root) in shell_clean
        assert "a.txt" in shell_clean
        assert str(base) in shell_clean

        # --- help lists the new commands ---------------------------------
        help_output = run(root, "help").stdout
        for command in ["theme", "doctor", "bench", "autosave", "tui", "shell"]:
            assert f"rosetta {command}" in help_output, command
        assert "rosetta tree" in help_output

    print("phase 5 tests passed")


if __name__ == "__main__":
    main()
