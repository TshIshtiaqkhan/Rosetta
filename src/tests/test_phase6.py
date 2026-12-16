"""Interactive shell: external commands, pipes, redirection, &&, ||, ; and Rosetta commands."""
import pathlib
import subprocess
import tempfile

ROSETTA = pathlib.Path(__file__).resolve().parents[2] / "rosetta"


def shell(cwd, *lines):
    result = subprocess.run(
        [str(ROSETTA), "shell"],
        cwd=cwd,
        input="\n".join(lines) + "\n",
        text=True,
        capture_output=True,
        timeout=60,
    )
    return result


def main():
    with tempfile.TemporaryDirectory() as temporary:
        base = pathlib.Path(temporary)
        (base / "a.txt").write_text("hello\nworld\nhello again\n", encoding="utf-8")

        # external commands, pipes, redirection
        result = shell(base, "echo hi | tr a-z A-Z > upper.txt", "cat a.txt | grep hello | wc -l > n.txt", "exit")
        assert (base / "upper.txt").read_text() == "HI\n"
        assert (base / "n.txt").read_text().strip() == "2"

        # chaining and exit status
        result = shell(
            base,
            "false && echo x > skipped.txt",
            "false || echo x > or.txt",
            "true ; echo x > seq.txt",
            "false ; echo $? > code.txt",
            "exit 5",
        )
        assert not (base / "skipped.txt").exists()
        assert (base / "or.txt").exists() and (base / "seq.txt").exists()
        assert (base / "code.txt").read_text().strip() == "1"
        assert result.returncode == 5, result.returncode

        # cd / pwd are built in and change the shell's own directory
        (base / "sub").mkdir()
        shell(base, "cd sub", "pwd > where.txt", "exit")
        assert (base / "sub" / "where.txt").read_text().strip().endswith("/sub")

        # Rosetta commands through the shell, including in a pipeline
        result = shell(
            base,
            "rosetta init",
            "rosetta login Ada",
            "rosetta add a.txt",
            'rosetta commit -m "first"',
            "rosetta log | head -n 3 > log.txt",
            "rosetta branch dev && rosetta checkout dev",
            "exit",
        )
        assert "Initialized" in result.stdout, result.stdout
        assert "(%s:dev)>" % base.name in result.stdout, result.stdout
        assert "commit " in (base / "log.txt").read_text()

        # Unknown programs inside a pipeline are a clean error
        result = shell(base, "nosuchprogram | cat", "exit")
        assert "command not found" in result.stderr, result.stderr

    print("phase 6 shell tests passed")


if __name__ == "__main__":
    main()
