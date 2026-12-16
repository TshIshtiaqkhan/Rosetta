import hashlib
import os
import pathlib
import subprocess
import tempfile

ROSETTA = pathlib.Path(__file__).resolve().parents[2] / "rosetta"


def run(cwd, *args, expected=0):
    result = subprocess.run([str(ROSETTA), *args], cwd=cwd, text=True, capture_output=True)
    if result.returncode != expected:
        raise AssertionError(f"{args}: expected {expected}, got {result.returncode}\n{result.stdout}\n{result.stderr}")
    return result


def object_path(root, content):
    return root / ".rosetta" / "objects" / hashlib.sha256(content).hexdigest()


def set_config(root, key, value):
    config = root / ".rosetta" / "config"
    lines = [line for line in config.read_text(encoding="utf-8").splitlines()
             if not line.startswith(key + " ")]
    lines.append(f"{key} {value.encode().hex()}")
    config.write_text("\n".join(lines) + "\n", encoding="utf-8")


def main():
    with tempfile.TemporaryDirectory(prefix="rosetta-phase4-") as temporary:
        root = pathlib.Path(temporary)
        run(root, "init")

        # F4.7 users and authors.
        assert run(root, "whoami").stdout.strip() != ""
        assert "ada" in run(root, "login", "ada").stdout
        assert run(root, "whoami").stdout.strip() == "ada"

        (root / "notes.txt").write_text("one\ntwo\nthree\n", encoding="utf-8")
        run(root, "add", "notes.txt")
        run(root, "commit", "-m", "first")
        assert "Author: ada" in run(root, "log").stdout

        # F4.1 diff: working copy and staged output.
        (root / "notes.txt").write_text("one\ntwo changed\nthree\nfour\n", encoding="utf-8")
        working = run(root, "diff", "notes.txt").stdout
        assert "-two" in working and "+two changed" in working and "+four" in working
        assert "working copy" in working
        run(root, "add", "notes.txt")
        staged = run(root, "diff", "notes.txt", "--staged").stdout
        assert "+two changed" in staged and "staged" in staged
        run(root, "commit", "-m", "second")
        assert "No changes to show" in run(root, "diff", "notes.txt").stdout

        # F4.5 compression: a very repetitive file must shrink on disk.
        repetitive = b"x" * 100000
        (root / "runs.txt").write_bytes(repetitive)
        run(root, "add", "runs.txt")
        stored = object_path(root, repetitive)
        assert stored.exists() and stored.stat().st_size < len(repetitive) // 4
        run(root, "commit", "-m", "repetitive")
        (root / "runs.txt").write_bytes(repetitive + b"end\n")
        assert "end" in run(root, "diff", "runs.txt").stdout

        # F4.6 mmap: a large incompressible object is read back correctly.
        noisy = bytearray(os.urandom(120000))
        (root / "noisy.bin").write_bytes(noisy)
        run(root, "add", "noisy.bin")
        run(root, "commit", "-m", "noisy")
        noisy[0] ^= 0xFF
        (root / "noisy.bin").write_bytes(noisy)
        assert "Binary files differ" in run(root, "diff", "noisy.bin").stdout

        # F4.11 size report with deduplicated totals.
        size = run(root, "size").stdout
        assert "Total unique data" in size and "bytes across" in size
        assert "Largest snapshots first" in run(root, "size", "--sort").stdout

        # F4.8 committed snapshots are read-only.
        commits = root / ".rosetta" / "commits"
        for path in commits.iterdir():
            if path.is_file():
                assert path.stat().st_mode & 0o777 == 0o400, path

        # F4.3/F4.9/F4.10 memory cache and allocator report.
        memory = run(root, "status", "--memory").stdout
        assert "Arena size" in memory and "In use" in memory and "Fragmentation" in memory
        assert "Commit cache" in memory and "Allocator errors:  0" in memory
        assert "status-memory" not in run(root, "how", "much", "memory", "is", "rosetta", "using").stdout
        assert "Arena size" in run(root, "how", "much", "memory", "is", "rosetta", "using").stdout

        # F4.12 only the owner may commit.
        head = (root / ".rosetta" / "refs" / "HEAD").read_text(encoding="utf-8")
        (root / "other.txt").write_text("other\n", encoding="utf-8")
        run(root, "add", "other.txt")
        set_config(root, "owner", "123456")
        blocked = run(root, "commit", "-m", "not allowed", expected=1)
        assert "Could not create commit" in blocked.stderr
        assert (root / ".rosetta" / "refs" / "HEAD").read_text(encoding="utf-8") == head
        set_config(root, "owner", str(os.getuid()))
        run(root, "commit", "-m", "allowed again")

        # F4.4 garbage collection removes orphan objects and keeps live ones.
        orphan = b"orphan object\n"
        (root / "orphan.txt").write_bytes(orphan)
        run(root, "add", "orphan.txt")
        run(root, "undo")
        orphan_path = object_path(root, orphan)
        assert orphan_path.exists()
        live_path = object_path(root, repetitive)
        assert live_path.exists()
        collected = run(root, "gc").stdout
        assert "Removed 1 unused object" in collected
        assert not orphan_path.exists()
        assert live_path.exists()
        assert "Nothing to clean up" in run(root, "gc").stdout

        # F4.2 branches: create, list, switch.
        run(root, "branch", "feature")
        branches = run(root, "branch").stdout
        assert "* main" in branches and "feature" in branches
        run(root, "checkout", "feature")
        assert "* feature" in run(root, "branch").stdout

        (root / "feature.txt").write_text("feature\n", encoding="utf-8")
        run(root, "add", "feature.txt")
        run(root, "commit", "-m", "feature work")
        run(root, "checkout", "main")
        (root / "main.txt").write_text("main\n", encoding="utf-8")
        run(root, "add", "main.txt")
        run(root, "commit", "-m", "main work")

        # Clean three-way merge succeeds.
        assert "Merged 'feature'" in run(root, "merge", "feature").stdout
        tree = run(root, "tree").stdout
        assert "feature.txt" in tree and "main.txt" in tree
        assert "Merge branch 'feature'" in run(root, "log").stdout

        # A conflicting merge is refused and changes nothing.
        run(root, "branch", "topic")
        run(root, "checkout", "main")
        (root / "notes.txt").write_text("main version\n", encoding="utf-8")
        run(root, "add", "notes.txt")
        run(root, "commit", "-m", "main edit")
        run(root, "checkout", "topic")
        (root / "notes.txt").write_text("topic version\n", encoding="utf-8")
        run(root, "add", "notes.txt")
        run(root, "commit", "-m", "topic edit")
        run(root, "checkout", "main")
        head_before = (root / ".rosetta" / "refs" / "HEAD").read_text(encoding="utf-8")
        conflict = run(root, "merge", "topic", expected=1)
        assert "changed in both branches" in conflict.stdout
        assert (root / ".rosetta" / "refs" / "HEAD").read_text(encoding="utf-8") == head_before

        # Merging a missing branch fails in plain English.
        assert "no branch named" in run(root, "merge", "ghost", expected=1).stderr

    print("Phase 4 integration tests passed")


if __name__ == "__main__":
    main()
