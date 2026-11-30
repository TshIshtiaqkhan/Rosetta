import json
import pathlib
import re
import shutil
import subprocess
import tempfile

ROSETA = pathlib.Path(__file__).resolve().parents[2] / "roseta"


def run(cwd, *args, expected=0):
    result = subprocess.run([str(ROSETA), *args], cwd=cwd, text=True, capture_output=True)
    if result.returncode != expected:
        raise AssertionError(f"{args}: expected {expected}, got {result.returncode}\n{result.stdout}\n{result.stderr}")
    return result


def strip_ansi(text):
    return re.sub(r"\x1b\[[0-9;?]*[a-zA-Z]", "", text)


def interactive(cwd, lines):
    script = shutil.which("script")
    if script is None:
        return None
    result = subprocess.run(
        [script, "-qec", str(ROSETA), "/dev/null"],
        cwd=cwd,
        input="\n".join(lines) + "\n",
        text=True,
        capture_output=True,
    )
    return strip_ansi(result.stdout)


def main():
    with tempfile.TemporaryDirectory(prefix="roseta-phase2-") as temporary:
        base = pathlib.Path(temporary)

        help_output = run(base, "help").stdout
        for command in ["init", "add", "remove", "commit", "log", "tree", "status", "find"]:
            assert f"roseta {command}" in help_output, command
        assert "Example:" in help_output
        assert "status" in run(base, "help", "status").stdout

        assert "ready to save versions" in run(base, "make a new project called shop").stdout
        root = base / "shop"
        assert (root / ".roseta").is_dir()

        big = root / "big.bin"
        big.write_bytes(b"\0" * 2_000_000)
        small = root / "small.txt"
        small.write_text("hello\n", encoding="utf-8")

        larger = run(root, "find", "--larger-than", "1MB").stdout
        assert "big.bin" in larger and "small.txt" not in larger
        smaller = run(root, "find", "--smaller-than", "1MB").stdout
        assert "small.txt" in smaller and "big.bin" not in smaller
        untracked = run(root, "find", "--status", "untracked").stdout
        assert "big.bin" in untracked and "small.txt" in untracked
        recent = run(root, "find", "--modified-within", "1d").stdout
        assert "small.txt" in recent
        assert "filters" in run(root, "find", "--bogus", expected=2).stderr.lower()

        assert "big.bin" in run(root, "show me files greater than 1 MB").stdout
        assert "small.txt" in run(root, "show", "files", "smaller", "than", "1", "MB").stdout

        tree = json.loads(run(root, "tree", "--json").stdout)
        assert any(item["path"] == "big.bin" and item["status"] == "untracked" for item in tree)
        assert "bytes)" in run(root, "tree", "--size").stdout
        assert run(root, "tree", "--depth=", expected=2).stderr
        assert "big.bin" in run(root, "tree", "--depth", "0").stdout

        # Nested paths: JSON and the flat status view must name the whole path,
        # and a depth limit must never claim there is nothing to show.
        depth_root = base / "depth"
        run(base, "init", str(depth_root))
        (depth_root / "one" / "two").mkdir(parents=True)
        (depth_root / "one" / "two" / "deep.txt").write_text("x\n", encoding="utf-8")
        run(depth_root, "add", "one/two/deep.txt")

        json_paths = [item["path"] for item in json.loads(run(depth_root, "tree", "--json").stdout)]
        assert "one/two/deep.txt" in json_paths, json_paths
        assert "deep.txt" not in json_paths, "JSON must use repo-relative paths"

        flat = run(depth_root, "status").stdout
        assert "[staged] one/two/deep.txt" in flat
        sized_tree = run(depth_root, "tree", "--size").stdout
        assert "one/" in sized_tree and "one/ (0 bytes)" not in sized_tree
        sized_json = json.loads(run(depth_root, "tree", "--json", "--size").stdout)
        assert next(item for item in sized_json if item["path"] == "one")["size"] is None

        shallow = run(depth_root, "tree", "--depth", "0", "--status").stdout
        assert "No changes within depth 0" in shallow
        assert "No changes since your last save" not in shallow

        run(root, "add", "small.txt")
        status = run(root, "status").stdout
        assert "[staged] small.txt" in status
        assert "[committed]" not in status
        assert "[staged] small.txt" in run(root, "tree", "--status").stdout

        index_before = (root / ".roseta" / "index").read_bytes()
        head_before = (root / ".roseta" / "refs" / "HEAD").read_bytes()
        for arguments in [("commit", "--dry-run", "-m", "preview"), ("commit", "-m", "preview", "--dry-run")]:
            preview = run(root, *arguments).stdout
            assert "Dry run:" in preview and "No changes were saved" in preview
            assert (root / ".roseta" / "index").read_bytes() == index_before
            assert (root / ".roseta" / "refs" / "HEAD").read_bytes() == head_before

        assert "saved as a snapshot" in run(root, "save my work with the note first login").stdout
        assert "first login" in run(root, "log").stdout

        small.write_text("changed\n", encoding="utf-8")
        run(root, "add", "small.txt")
        corrected = run(root, "comit", "-m", "second").stdout
        assert "I think you meant 'commit'" in corrected
        assert "saved as a snapshot" in corrected

        limited = run(root, "log", "--limit", "1").stdout
        assert "second" in limited and "first login" not in limited
        assert "second" in run(root, "shwo", "my", "hsitory").stdout

        assert "Phase 3" in run(root, "what", "is", "waiting", "to", "run").stdout
        assert "won't delete everything" in run(root, "delete", "everything").stdout
        unknown = run(root, "flibbertigibbet", expected=2)
        assert "couldn't match" in unknown.stderr.lower()

        # Commands the PRD assigns to a later phase are named as such. They must
        # never drift into a real command: "theme" is distance 2 from "tree".
        for command, phase in [
            ("undo", "Phase 3"),
            ("jobs", "Phase 3"),
            ("diff", "Phase 4"),
            ("size", "Phase 4"),
            ("doctor", "Phase 5"),
            ("autosave", "Phase 5"),
            ("theme", "Phase 5"),
        ]:
            result = run(root, command)
            assert phase in result.stdout, (command, result.stdout)
            assert "not available yet" in result.stdout, command
        assert "Phase 3" in run(root, "undo", "--dry-run").stdout

        # "theme" used to run "tree"; it must only explain itself.
        theme = run(root, "theme").stdout
        assert "The labels show" not in theme
        assert "[committed]" not in theme

        # Nonsense must not run a command: a per-word fuzzy match turned
        # "blorp the widget" into "tree" ("the" -> "tree").
        blorp = run(root, "blorp", "the", "widget", expected=2)
        assert "couldn't match" in blorp.stderr.lower()
        assert blorp.stdout == ""

        # A near-miss synonym for a later phase keeps its phase instead of
        # exiting silently through the fuzzy path.
        assert "Phase 5" in run(root, "make", "it", "preti").stdout

        # A flag must not be treated as a project name.
        fresh = base / "fresh"
        fresh.mkdir()
        run(fresh, "init", "--help", expected=2)
        assert not (fresh / "--help").exists()

        (root / "a.txt").write_text("one\n", encoding="utf-8")
        (root / "b.txt").write_text("two\n", encoding="utf-8")
        output = interactive(
            root,
            [
                "add a.txt",
                'commit -m "first draft"',
                "show my history",
                "add b.txt",
                "comit my stuff",
                "y",
                "second draft",
                "show me files greater than 1 MB",
                "quit",
            ],
        )
        if output is not None:
            assert "first draft" in output
            assert "Committed as" in output
            assert "second draft" in output
            assert "[untracked] big.bin" in output
            history = (root / ".roseta" / "history").read_text(encoding="utf-8")
            assert 'commit -m "first draft"' in history
            assert "comit my stuff" in history

    print("Phase 2 integration tests passed")


if __name__ == "__main__":
    main()
