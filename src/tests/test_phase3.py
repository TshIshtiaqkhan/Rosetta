import fcntl
import hashlib
import os
import pathlib
import subprocess
import tempfile
import time

ROSETTA = pathlib.Path(__file__).resolve().parents[2] / "rosetta"


def run(cwd, *args, expected=0, env=None):
    result = subprocess.run([str(ROSETTA), *args], cwd=cwd, text=True, capture_output=True, env=env)
    if result.returncode != expected:
        raise AssertionError(f"{args}: expected {expected}, got {result.returncode}\n{result.stdout}\n{result.stderr}")
    return result


def wait_for_jobs(root, count, timeout=10.0):
    deadline = time.time() + timeout
    output = ""
    while time.time() < deadline:
        output = run(root, "jobs").stdout
        if output.count("[done]") >= count:
            return output
        time.sleep(0.1)
    raise AssertionError(f"jobs did not finish in time:\n{output}")


def main():
    with tempfile.TemporaryDirectory(prefix="rosetta-phase3-") as temporary:
        base = pathlib.Path(temporary)
        run(base, "init")
        root = base

        (root / "a.txt").write_text("one\n", encoding="utf-8")
        (root / "b.txt").write_text("two\n", encoding="utf-8")

        # F3.6 undo: staging action.
        run(root, "add", "a.txt")
        assert "[staged] a.txt" in run(root, "status").stdout
        preview = run(root, "undo", "--dry-run").stdout
        assert "Would undo: add a.txt" in preview
        assert "[staged] a.txt" in run(root, "status").stdout, "dry run must change nothing"
        assert "Undid: add a.txt" in run(root, "undo").stdout
        status = run(root, "status").stdout
        assert "[staged] a.txt" not in status and "[untracked] a.txt" in status
        assert "nothing to undo" in run(root, "undo").stdout.lower()

        # F3.6 undo: commit.
        run(root, "add", "a.txt")
        run(root, "commit", "-m", "first")
        assert "first" in run(root, "log").stdout
        run(root, "undo")
        assert "No commits yet" in run(root, "log").stdout
        assert "[staged] a.txt" in run(root, "status").stdout

        # F3.3/F3.4 background commit runs in a child and is listed by jobs.
        run(root, "commit", "-m", "first")
        (root / "a.txt").write_text("one changed\n", encoding="utf-8")
        run(root, "add", "a.txt")
        queued = run(root, "commit", "--background", "-m", "job one").stdout
        assert "#1" in queued
        jobs = wait_for_jobs(root, 1)
        assert "#1 [done] job one" in jobs

        (root / "b.txt").write_text("two changed\n", encoding="utf-8")
        run(root, "add", "b.txt")
        run(root, "commit", "--background", "-m", "job two")
        jobs = wait_for_jobs(root, 2)
        assert jobs.index("#1") < jobs.index("#2"), "jobs must be listed in FIFO order"
        assert jobs.index("job one") < jobs.index("job two")

        history = run(root, "log").stdout
        assert history.index("job two") < history.index("job one"), "newest job commits first in log"

        # F3.1 lock: a held lock makes commit wait, then give up without writing.
        head_before = (root / ".rosetta" / "refs" / "HEAD").read_text(encoding="utf-8")
        (root / "a.txt").write_text("locked change\n", encoding="utf-8")
        run(root, "add", "a.txt")
        with open(root / ".rosetta" / "lock", "w", encoding="utf-8") as lock_file:
            fcntl.flock(lock_file, fcntl.LOCK_EX)
            environment = dict(os.environ, ROSETTA_LOCK_TIMEOUT_MS="150")
            blocked = run(root, "commit", "-m", "should not happen", expected=1, env=environment)
            assert "Could not create commit" in blocked.stderr
            assert (root / ".rosetta" / "refs" / "HEAD").read_text(encoding="utf-8") == head_before
        # The lock is released when the file closes above.
        assert "should not happen" not in run(root, "log").stdout

        # F3.5 checksums: a corrupted object is rejected, not silently used.
        (root / "c.txt").write_text("checksum\n", encoding="utf-8")
        run(root, "add", "c.txt")
        digest = hashlib.sha256(b"checksum\n").hexdigest()
        victim = root / ".rosetta" / "objects" / digest
        victim.chmod(0o600)
        victim.write_bytes(b"corrupted")
        corrupted = run(root, "add", "c.txt", expected=1)
        assert "Could not stage" in corrupted.stderr

    print("Phase 3 integration tests passed")


if __name__ == "__main__":
    main()
