import fcntl
import os
import pathlib
import pty
import re
import select
import struct
import subprocess
import tempfile
import termios
import time

ROOT_DIR = pathlib.Path(__file__).resolve().parents[2]
ROSETTA = ROOT_DIR / "rosetta"


def strip_ansi(text):
    text = re.sub(r"\x1b\][^\x07\x1b]*(?:\x07|\x1b\\)", "", text)
    return re.sub(r"\x1b\[[0-9;?]*[a-zA-Z]", "", text)


def run(cwd, *args, expected=0, env=None):
    result = subprocess.run([str(ROSETTA), *args], cwd=cwd, text=True, capture_output=True, env=env)
    if result.returncode != expected:
        raise AssertionError(f"{args}: expected {expected}, got {result.returncode}\n{result.stdout}\n{result.stderr}")
    return result


def pty_session(cwd, actions, cols=80, rows=24, args=(), env=None):
    """
    Runs rosetta in a PTY with explicit window size.
    actions is a list of (wait_seconds, bytes_to_send).
    """
    master_fd, slave_fd = pty.openpty()
    fcntl.ioctl(slave_fd, termios.TIOCSWINSZ, struct.pack("HHHH", rows, cols, 0, 0))

    def setup_ctty():
        os.setsid()
        fcntl.ioctl(slave_fd, termios.TIOCSCTTY, 0)

    proc = subprocess.Popen(
        [str(ROSETTA), *args],
        cwd=cwd,
        stdin=slave_fd,
        stdout=slave_fd,
        stderr=slave_fd,
        env=env,
        close_fds=True,
        preexec_fn=setup_ctty,
    )
    os.close(slave_fd)
    chunks = []
    try:
        for delay, payload in actions:
            deadline = time.time() + delay
            while time.time() < deadline:
                ready, _, _ = select.select([master_fd], [], [], max(0.02, deadline - time.time()))
                if master_fd in ready:
                    try:
                        data = os.read(master_fd, 4096)
                        if not data:
                            break
                        chunks.append(data)
                    except OSError:
                        break
            if payload:
                os.write(master_fd, payload)
        deadline = time.time() + 5.0
        while proc.poll() is None and time.time() < deadline:
            ready, _, _ = select.select([master_fd], [], [], 0.05)
            if master_fd in ready:
                try:
                    data = os.read(master_fd, 4096)
                    if not data:
                        break
                    chunks.append(data)
                except OSError:
                    break
        while True:
            ready, _, _ = select.select([master_fd], [], [], 0.05)
            if master_fd not in ready:
                break
            try:
                data = os.read(master_fd, 4096)
                if not data:
                    break
                chunks.append(data)
            except OSError:
                break
        rc = proc.wait(timeout=3)
    finally:
        os.close(master_fd)
    return rc, b"".join(chunks).decode("utf-8", errors="replace")


def main():
    with tempfile.TemporaryDirectory(prefix="rosetta-phase6-") as temporary:
        base = pathlib.Path(temporary)
        shop = base / "shop"
        shop.mkdir()
        run(shop, "init")
        run(shop, "login", "Ada")
        (shop / "notes.txt").write_text("hello\n", encoding="utf-8")
        run(shop, "add", "notes.txt")
        run(shop, "commit", "-m", "fix login bug")
        (shop / "extra.txt").write_text("draft\n", encoding="utf-8")
        run(shop, "add", "extra.txt")
        (shop / "notes.txt").write_text("modified line\n", encoding="utf-8")

        pty_env = {"PATH": os.environ.get("PATH", "/usr/bin:/bin"), "TERM": "xterm-256color", "HOME": str(base)}

        # 1. Startup neofetch splash in 80-col terminal + ruby OSC 11 + contextual prompt
        rc, raw = pty_session(
            shop,
            [(0.4, b"exit\n")],
            cols=80,
            rows=32,
            env=pty_env,
        )
        assert rc == 0, rc
        clean = strip_ansi(raw)
        assert "\x1b[38;2;" in raw
        assert "\x1b]11;#000012\x07" in raw
        assert "\x1b]111\x07" in raw
        assert "\x1b[40m" in raw and "\x1b[100m" in raw
        assert "▀" in clean or "▄" in clean
        for expected in ["| ROSETTA |", "01: Rosetta", "Built by: Ishtiaq aka monster X umair",
                         "Languages: C · Python", "Toolchain: git · rosetta-core · bash · cargo",
                         "Kernel Core: Rosetta-X-Core", "Processor: Shell-X",
                         "Compute Class: Version control / shell agent",
                         "Security Suite: RO-SAFE Shield",
                         "Countermeasures: Active · Branch lock · Doctor",
                         "Encryption: SSH · RSA",
                         "Intelligence Mode: Shell Agent / History / Diff",
                         "Operational Status: Active", "Command Layer: Rosetta",
                         "Theme: Deep Blue & Ruby", "shop:main", "clean",
                         "rosetta (shop:main)>"]:
            assert expected in clean, f"Missing {expected!r} in:\n{clean}"

        # 2. Narrow terminal (60 cols) stays two-column side-by-side without wrapping
        rc, narrow_raw = pty_session(
            shop,
            [(0.3, b"exit\n")],
            cols=60,
            rows=32,
            env=pty_env,
        )
        assert rc == 0
        narrow_clean = strip_ansi(narrow_raw)
        assert "| ROSETTA |" in narrow_clean
        assert "01: Rosetta" in narrow_clean
        assert "▀" in narrow_clean or "▄" in narrow_clean
        side_by_side = [ln for ln in narrow_clean.splitlines() if ("▀" in ln or "▄" in ln) and ("Languages:" in ln or "Kernel" in ln or "Toolchain:" in ln)]
        assert side_by_side, narrow_clean

        # Narrow terminal animation also runs cleanly
        rc, narrow_anim = pty_session(
            shop,
            [(1.3, b"exit\n")],
            args=("--animate",),
            cols=60,
            rows=32,
            env=pty_env,
        )
        assert rc == 0
        assert "| ROSETTA |" in strip_ansi(narrow_anim)

        # 3. Quiet mode and NO_COLOR skip the banner
        rc, quiet_raw = pty_session(shop, [(0.25, b"exit\n")], args=("--quiet",), env=pty_env)
        assert rc == 0
        quiet_clean = strip_ansi(quiet_raw)
        assert "| ROSETTA |" not in quiet_clean
        assert "rosetta (shop:main)>" in quiet_clean

        no_color_env = dict(pty_env, NO_COLOR="1")
        rc, nc_raw = pty_session(shop, [(0.25, b"exit\n")], env=no_color_env)
        assert rc == 0
        assert "\x1b[38;2;" not in nc_raw
        assert "\x1b]11;" not in nc_raw
        assert "| ROSETTA |" not in nc_raw

        # Switching theme inside the shell updates the terminal background tint live
        rc, theme_raw = pty_session(
            shop,
            [(0.25, b"rosetta theme forest\n"), (0.25, b"rosetta theme ocean\n"), (0.25, b"rosetta theme high-contrast\n"), (0.2, b"exit\n")],
            args=("--quiet",),
            env=pty_env,
        )
        assert rc == 0
        assert "\x1b]11;#0a180e\x07" in theme_raw
        assert "\x1b]11;#1c0505\x07" in theme_raw
        assert "\x1b]11;#000012\x07" in theme_raw
        assert "\x1b]111\x07" in theme_raw

        # Switching theme outside a repository also lists, previews, and updates shell tint live
        rc, out_theme_raw = pty_session(
            base,
            [(0.25, b"rosetta theme list\n"), (0.25, b"rosetta theme forest\n"), (0.25, b"rosetta theme preview\n"), (0.2, b"exit\n")],
            args=("--quiet",),
            env=pty_env,
        )
        assert rc == 0
        out_theme_clean = strip_ansi(out_theme_raw)
        assert "Available themes:" in out_theme_clean
        assert "Theme set to 'forest' for this session." in out_theme_clean
        assert "Theme: forest" in out_theme_clean
        assert "\x1b]11;#0a180e\x07" in out_theme_raw

        # Piped stdout prints no banner and no ANSI escape codes
        piped_cmd = f"printf 'pwd\\nexit\\n' | {ROSETTA} shell"
        piped = subprocess.run(["sh", "-c", piped_cmd], cwd=shop, text=True, capture_output=True, env=pty_env)
        assert piped.returncode == 0
        assert "\x1b[" not in piped.stdout
        assert "| ROSETTA |" not in piped.stdout
        assert str(shop) in piped.stdout

        # 4. Exit code propagation
        assert subprocess.run([str(ROSETTA), "shell"], cwd=shop, input="exit 7\n", text=True, capture_output=True).returncode == 7
        assert subprocess.run([str(ROSETTA), "shell"], cwd=shop, input="false\nexit\n", text=True, capture_output=True).returncode == 1

        # 5. Normal shell commands vs 'rosetta <vcs>', pipes, and redirection
        outside = subprocess.run(
            [str(ROSETTA), "shell", "--quiet"],
            cwd=base,
            input="whoami\nmkdir -p made_dir\nls -a\nno_such_cmd_xyz\n",
            text=True,
            capture_output=True,
        )
        assert outside.returncode == 127
        assert "No Rosetta repository found" not in outside.stderr
        assert "command not found" in outside.stderr
        assert (base / "made_dir").is_dir()

        # Command chaining: &&, ||, and ;
        chain = subprocess.run(
            [str(ROSETTA), "shell", "--quiet"],
            cwd=base,
            input="mkdir -p demo && cd demo && pwd\nfalse && echo skip_and || echo fallback_or\necho first_semi; echo second_semi\n",
            text=True,
            capture_output=True,
        )
        assert chain.returncode == 0, chain.stderr
        assert (base / "demo").is_dir()
        assert str(base / "demo") in chain.stdout
        assert "skip_and" not in chain.stdout
        assert "fallback_or" in chain.stdout
        assert "first_semi" in chain.stdout and "second_semi" in chain.stdout

        script_cmds = "\n".join([
            "rosetta commit -m \"second commit\"",
            "rosetta log | grep fix",
            "rosetta log | grep second",
            "rosetta whoami",
            "rosetta find --smaller-than 1KB > small.txt",
            "echo appended >> small.txt",
            "wc -l < small.txt",
            "ls /no-such-rosetta-path-xyz 2> err.txt",
            "rosetta branch feature",
            "rosetta checkout feature",
            "cd ..",
            "pwd",
            "exit 0",
        ]) + "\n"
        pipe_res = subprocess.run([str(ROSETTA), "shell", "--quiet"], cwd=shop, input=script_cmds, text=True, capture_output=True)
        assert pipe_res.returncode == 0, pipe_res.stderr
        assert "fix login bug" in pipe_res.stdout
        assert "second commit" in pipe_res.stdout
        assert "Ada" in pipe_res.stdout
        small_text = (shop / "small.txt").read_text(encoding="utf-8")
        assert "notes.txt" in small_text and "appended" in small_text
        err_text = (shop / "err.txt").read_text(encoding="utf-8")
        assert "no-such-rosetta-path-xyz" in err_text
        assert str(base) in pipe_res.stdout

        # Optional mascot animation flag runs cleanly and settles on static fetch screen
        rc, anim_raw = pty_session(shop, [(1.3, b"exit\n")], args=("--animate",), cols=80, rows=32, env=pty_env)
        assert rc == 0
        assert "| ROSETTA |" in strip_ansi(anim_raw)

        # Wide terminal (120 cols) renders compact 40x34 tier side-by-side cleanly
        rc, large_raw = pty_session(shop, [(0.3, b"exit\n")], cols=120, rows=38, env=pty_env)
        assert rc == 0
        large_clean = strip_ansi(large_raw)
        assert "| ROSETTA |" in large_clean
        assert "01: Rosetta" in large_clean
        assert "Theme: Deep Blue & Ruby" in large_clean

        # Appendix A: plain-English launch without banner
        rc, phrase_raw = pty_session(
            shop,
            [(0.25, b"exit\n")],
            args=("open", "rosetta", "without", "the", "banner"),
            env=pty_env,
        )
        assert rc == 0
        phrase_clean = strip_ansi(phrase_raw)
        assert "| ROSETTA |" not in phrase_clean
        assert "rosetta (shop:feature)>" in phrase_clean

        # Prompt updates when switching branch and cd'ing out
        rc, prompt_raw = pty_session(
            shop,
            [(0.25, b"cd ..\n"), (0.25, b"exit\n")],
            args=("--quiet",),
            env=pty_env,
        )
        assert rc == 0
        prompt_clean = strip_ansi(prompt_raw)
        assert "rosetta (shop:feature)>" in prompt_clean
        assert "rosetta> " in prompt_clean

        # 6. Signal handling: Ctrl+C cancels running command and idle line without closing session
        rc, sig_raw = pty_session(
            shop,
            [
                (0.25, b"sleep 10\n"),
                (0.25, b"\x03"),
                (0.25, b"echo still-alive\n"),
                (0.25, b"partial"),
                (0.15, b"\x03"),
                (0.25, b"echo after-idle\n"),
                (0.2, b"exit\n"),
            ],
            args=("--quiet",),
            env=pty_env,
        )
        assert rc == 0, sig_raw
        sig_clean = strip_ansi(sig_raw)
        assert "still-alive" in sig_clean
        assert "after-idle" in sig_clean

        # 7. make install copies rosetta into PREFIX/bin without altering login shell
        install_dir = base / "install_prefix"
        inst = subprocess.run(
            ["make", "install", f"PREFIX={install_dir}"],
            cwd=ROOT_DIR,
            text=True,
            capture_output=True,
        )
        assert inst.returncode == 0, inst.stderr
        installed_bin = install_dir / "bin" / "rosetta"
        assert installed_bin.is_file() and os.access(installed_bin, os.X_OK)

    print("Phase 6 integration tests passed")


if __name__ == "__main__":
    main()
