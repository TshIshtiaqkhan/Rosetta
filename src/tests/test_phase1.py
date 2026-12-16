import hashlib
import json
import pathlib
import subprocess
import tempfile

ROSETTA = pathlib.Path(__file__).resolve().parents[2] / "rosetta"


def run(cwd, *args, expected=0):
    result = subprocess.run([str(ROSETTA), *args], cwd=cwd, text=True, capture_output=True)
    if result.returncode != expected:
        raise AssertionError(f"{args}: expected {expected}, got {result.returncode}\n{result.stdout}\n{result.stderr}")
    return result


def assert_valid_objects(root):
    for object_path in (root / ".rosetta" / "objects").iterdir():
        if object_path.name.startswith("."):
            continue
        assert hashlib.sha256(object_path.read_bytes()).hexdigest() == object_path.name
    for metadata in [root / ".rosetta" / "index", *(root / ".rosetta" / "commits").iterdir()]:
        for line in metadata.read_text(encoding="utf-8").splitlines():
            if line.startswith("entry "):
                object_hash = line.rsplit(" ", 1)[1]
                object_path = root / ".rosetta" / "objects" / object_hash
                content = object_path.read_bytes()
                assert hashlib.sha256(content).hexdigest() == object_hash


def main():
    with tempfile.TemporaryDirectory(prefix="rosetta-test-") as temporary:
        help_output = run(temporary, "help").stdout
        assert "rosetta add <file>..." in help_output
        assert "Example: rosetta add notes.txt" in help_output
        assert "rosetta tree" in help_output and "Show project files" in help_output
        root = pathlib.Path(temporary) / "project"
        assert "ready to save versions" in run(temporary, "init", str(root)).stdout
        first = root / "first.txt"
        duplicate = root / "duplicate.txt"
        first.write_text("same content\n", encoding="utf-8")
        duplicate.write_text("same content\n", encoding="utf-8")
        add_output = run(root, "add", "first.txt", "duplicate.txt").stdout
        assert "ready to be saved in a snapshot" in add_output
        staged = run(root, "tree").stdout
        assert "labels show which files" in staged
        assert "[staged] first.txt" in staged and "[staged] duplicate.txt" in staged
        index_lines = (root / ".rosetta" / "index").read_text(encoding="utf-8").splitlines()
        assert [line.split(" ", 1)[1].split(" ", 1)[0] for line in index_lines] == ["66697273742e747874", "6475706c69636174652e747874"]
        first.write_text("edited after staging\n", encoding="utf-8")
        staged_modified = run(root, "tree").stdout
        assert "[staged (working copy modified)] first.txt" in staged_modified
        run(root, "add", "first.txt")
        third = root / "third.txt"
        third.write_text("third", encoding="utf-8")
        run(root, "add", "third.txt")
        index_lines = (root / ".rosetta" / "index").read_text(encoding="utf-8").splitlines()
        staged_paths = [line.split(" ", 1)[1].split(" ", 1)[0] for line in index_lines]
        assert staged_paths == ["66697273742e747874", "6475706c69636174652e747874", "74686972642e747874"]
        index_before_preview = (root / ".rosetta" / "index").read_bytes()
        head_before_preview = (root / ".rosetta" / "refs" / "HEAD").read_bytes()
        preview = run(root, "commit", "--dry-run", "-m", "preview").stdout
        assert "Dry run:" in preview and "No changes were saved" in preview
        assert (root / ".rosetta" / "index").read_bytes() == index_before_preview
        assert (root / ".rosetta" / "refs" / "HEAD").read_bytes() == head_before_preview
        commit_output = run(root, "commit", "-m", "first snapshot").stdout
        assert "changes have been saved as a snapshot" in commit_output
        objects = [item for item in (root / ".rosetta" / "objects").iterdir() if not item.name.startswith(".")]
        assert len(objects) == 3, f"expected three objects after changed content, found {len(objects)}"
        assert_valid_objects(root)
        log_result = run(root, "log")
        log = log_result.stdout
        assert "first snapshot" in log and "Author:" in log and "Date:" in log
        assert "history of your saved versions" in log
        committed = run(root, "tree").stdout
        assert "[committed] first.txt" in committed
        json_tree = json.loads(run(root, "tree", "--json").stdout)
        assert any(item["path"] == "first.txt" and item["status"] == "committed" for item in json_tree)
        shallow_tree = run(root, "tree", "--depth", "0").stdout
        assert "first.txt" in shallow_tree and "nested/tracked.txt" not in shallow_tree
        status_tree = run(root, "tree", "--status").stdout
        assert "[committed]" not in status_tree
        assert "[staged]" not in status_tree
        assert "bytes)" in run(root, "tree", "--size").stdout
        first.write_text("staged modification", encoding="utf-8")
        run(root, "add", "first.txt")
        run(root, "remove", "first.txt")
        assert "[staged] first.txt (deleted)" in run(root, "tree").stdout
        run(root, "add", "first.txt")
        assert "[staged] first.txt" in run(root, "tree").stdout
        run(root, "commit", "-m", "update first")

        (root / "duplicate.txt").unlink()
        assert "[modified] duplicate.txt (deleted)" in run(root, "tree").stdout
        remove_output = run(root, "remove", "duplicate.txt").stdout
        assert "marked for removal from the next snapshot" in remove_output
        assert "[staged] duplicate.txt (deleted)" in run(root, "tree").stdout
        run(root, "commit", "-m", "remove duplicate")
        assert "duplicate.txt" not in run(root, "tree").stdout

        (root / "temporary.txt").write_text("not committed", encoding="utf-8")
        run(root, "add", "temporary.txt")
        run(root, "remove", "temporary.txt")
        assert "temporary.txt" not in (root / ".rosetta" / "index").read_text(encoding="utf-8")

        (root / "nested").mkdir()
        (root / "nested" / "tracked.txt").write_text("nested", encoding="utf-8")
        run(root, "add", "nested/tracked.txt")
        run(root, "commit", "-m", "nested file")
        (root / "nested" / "tracked.txt").unlink()
        (root / "nested").rmdir()
        (root / "nested").write_text("now a file", encoding="utf-8")
        assert "[modified] nested/tracked.txt (deleted)" in run(root, "tree").stdout

        replaced = root / "replaced.txt"
        replaced.write_text("tracked", encoding="utf-8")
        run(root, "add", "replaced.txt")
        run(root, "commit", "-m", "track file")
        replaced.unlink()
        replaced.mkdir()
        (replaced / "child.txt").write_text("untracked child", encoding="utf-8")
        replaced_tree = run(root, "tree").stdout
        assert "[modified] replaced.txt (deleted)" in replaced_tree
        assert "[untracked] child.txt" in replaced_tree

        corrupt_root = pathlib.Path(temporary) / "corrupt"
        run(temporary, "init", str(corrupt_root))
        corrupt_source = corrupt_root / "corrupt.txt"
        corrupt_source.write_text("expected", encoding="utf-8")
        expected_hash = hashlib.sha256(corrupt_source.read_bytes()).hexdigest()
        (corrupt_root / ".rosetta" / "objects" / expected_hash).write_text("wrong", encoding="utf-8")
        run(corrupt_root, "add", "corrupt.txt", expected=1)
        assert "corrupt.txt" not in (corrupt_root / ".rosetta" / "index").read_text(encoding="utf-8")

        recovery_root = pathlib.Path(temporary) / "recovery"
        run(temporary, "init", str(recovery_root))
        recovery_file = recovery_root / "recover.txt"
        recovery_file.write_text("recover", encoding="utf-8")
        run(recovery_root, "add", "recover.txt")
        recovery_index = recovery_root / ".rosetta" / "index"
        saved_index = recovery_index.read_text(encoding="utf-8")
        commit_id = "a" * 64
        (recovery_root / ".rosetta" / "journal.log").write_text(f"-\n{commit_id}\n{saved_index}", encoding="utf-8")
        run(recovery_root, "tree")
        assert recovery_index.read_text(encoding="utf-8") == saved_index
        assert not (recovery_root / ".rosetta" / "journal.log").exists()

        run(recovery_root, "add", "recover.txt")
        run(recovery_root, "commit", "-m", "recovery commit")
        current_head = (recovery_root / ".rosetta" / "refs" / "HEAD").read_text(encoding="utf-8")
        (recovery_root / ".rosetta" / "index").write_text(saved_index, encoding="utf-8")
        (recovery_root / ".rosetta" / "journal.log").write_text(f"-\n{current_head}", encoding="utf-8")
        run(recovery_root, "tree")
        assert recovery_index.read_text(encoding="utf-8") == ""
        assert not (recovery_root / ".rosetta" / "journal.log").exists()

        # A legacy commit.txn journal is migrated to journal.log and still recovered.
        (recovery_root / ".rosetta" / "index").write_text(saved_index, encoding="utf-8")
        (recovery_root / ".rosetta" / "commit.txn").write_text(f"-\n{current_head}", encoding="utf-8")
        run(recovery_root, "tree")
        assert recovery_index.read_text(encoding="utf-8") == ""
        assert not (recovery_root / ".rosetta" / "commit.txn").exists()
        assert not (recovery_root / ".rosetta" / "journal.log").exists()

        assert run(root, "add", "../outside", expected=1).returncode == 1
        assert run(root, "add", ".rosetta/index", expected=1).returncode == 1
        (root / "escape").symlink_to(pathlib.Path(temporary), target_is_directory=True)
        (pathlib.Path(temporary) / "outside.txt").write_text("outside", encoding="utf-8")
        assert run(root, "add", "escape/outside.txt", expected=1).returncode == 1
        newest = root / "second.txt"
        newest.write_text("second\n", encoding="utf-8")
        run(root, "add", "second.txt")
        run(root, "commit", "-m", "second snapshot")
        recent = run(root, "log").stdout
        assert recent.index("second snapshot") < recent.index("nested file")
    print("Phase 1 integration tests passed")


if __name__ == "__main__":
    main()
