#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Terminals that end while something about them is still pending: a
question, a timer, a menu, a selection. Flickterm goes on, without
warnings. Most telling in a build with -Db_sanitize=address, where any use
of freed memory ends it.

    teardown.py path/to/flickterm path/to/compiled/schemas

Linux, on a display of its own (it types with xdotool): run it through
tests/run-headless.sh.
"""
from __future__ import annotations

import os
import shutil
import signal
import subprocess
import sys
import tempfile
import time


def main() -> int:
    if not sys.platform.startswith("linux") or not shutil.which("xdotool") or not shutil.which("xclip") \
            or "DISPLAY" not in os.environ:
        print("skipped: needs Linux, xdotool, xclip and an X display of its own")
        return 77
    if os.environ.get("WAYLAND_DISPLAY"):
        print("skipped: types with xdotool; run through tests/run-headless.sh")
        return 77
    home = tempfile.mkdtemp(prefix="flickterm-teardown-")
    log_path = os.path.join(home, "log")
    env = dict(os.environ, HOME=home, SHELL="/bin/sh", GSETTINGS_BACKEND="memory",
               GSETTINGS_SCHEMA_DIR=os.path.abspath(sys.argv[2]), G_MESSAGES_DEBUG="flickterm")
    failures = []

    def log() -> str:
        with open(log_path, errors="replace") as handle:
            return handle.read()

    def xdo(*args: str) -> str:
        return subprocess.run(["xdotool", *args], capture_output=True, text=True, timeout=20).stdout.strip()

    def wait_for(predicate, seconds=10.0) -> bool:
        deadline = time.monotonic() + seconds
        while time.monotonic() < deadline:
            if predicate():
                return True
            time.sleep(0.05)
        return predicate()

    def shells() -> list[int]:
        # By thread: a shell belongs to the one that started it.
        found = []
        for task in os.listdir(f"/proc/{proc.pid}/task"):
            try:
                with open(f"/proc/{proc.pid}/task/{task}/children") as handle:
                    found += [int(pid) for pid in handle.read().split()]
            except OSError:
                pass   # the thread has ended
        return found

    def new_terminal(keys: str = "ctrl+shift+t") -> int:
        """Another terminal (a tab), its shell's pid; it has the focus."""
        before = shells()
        xdo("key", keys)
        if not wait_for(lambda: len(shells()) == len(before) + 1):
            raise RuntimeError("no new terminal")
        time.sleep(0.5)
        return next(pid for pid in shells() if pid not in before)

    def ends(pid: int) -> None:
        os.kill(pid, signal.SIGKILL)
        if not wait_for(lambda: pid not in shells()):
            raise RuntimeError("the shell did not end")

    def check(name: str) -> None:
        time.sleep(0.7)   # for what was pending to come due
        ok = proc.poll() is None and "CRITICAL" not in log() and "Sanitizer" not in log()
        print(f"{'ok  ' if ok else 'FAIL'} {name}", flush=True)
        if not ok:
            failures.append(name)
        if proc.poll() is not None:
            raise RuntimeError("flickterm is gone")

    with open(log_path, "w") as out:
        proc = subprocess.Popen([os.path.abspath(sys.argv[1]),
                                 f"--gapplication-app-id=io.github.mfat.flickterm.Teardown{os.getpid()}"],
                                env=env, cwd=home, stdout=out, stderr=out)
    try:
        # Shown, and with the focus, or the first keys are lost.
        xdo("search", "--sync", "--onlyvisible", "--class", "flickterm", "windowfocus", "--sync")
        wait_for(lambda: len(shells()) == 1)
        time.sleep(1.5)

        pid = new_terminal()
        subprocess.run(["xclip", "-i", "-selection", "clipboard"], input="a\nb\n", text=True, timeout=10,
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        xdo("key", "ctrl+shift+v")
        asked = wait_for(lambda: "paste: asking" in log())
        ends(pid)
        if not asked or not wait_for(lambda: "paste: cancel" in log()):
            print("FAIL the question about a paste goes with its terminal")
            failures.append("question")
        time.sleep(0.7)
        xdo("type", "--delay", "10", "touch typed")
        xdo("key", "Return")
        if not wait_for(lambda: os.path.exists(os.path.join(home, "typed"))):
            print("FAIL the terminal left has the keyboard")
            failures.append("keyboard")
        check("the end with a question about a paste open")

        pid = new_terminal()
        xdo("type", "--delay", "10", "printf '\\a'")
        rung = log().count("bell")
        xdo("key", "Return")
        wait_for(lambda: log().count("bell") > rung)
        ends(pid)
        check("the end during the visual bell")

        pid = new_terminal()
        xdo("key", "ctrl+shift+f")
        xdo("type", "--delay", "10", "x")
        ends(pid)
        check("the end with the find box open")

        pid = new_terminal()
        xdo("key", "alt+1")
        time.sleep(0.3)
        xdo("key", "ctrl+shift+p")   # lists the other terminal, first
        time.sleep(0.7)
        ends(pid)
        xdo("key", "Return")
        check("the palette's terminal ended before it was picked")

        pid = new_terminal()
        xdo("key", "ctrl+shift+p")
        time.sleep(0.7)
        xdo("type", "--delay", "10", "clear")
        ends(pid)
        xdo("key", "Return")
        check("the end of the terminal a command was for")

        pid = new_terminal()
        xdo("mousemove", "60", "150", "mousedown", "1", "mousemove", "200", "200")
        ends(pid)
        xdo("mousemove", "220", "220", "mouseup", "1")
        check("the end while selecting")

        pid = new_terminal("ctrl+shift+o")   # a split
        xdo("key", "ctrl+shift+Return")      # maximized
        ends(pid)
        check("the end of a maximized split")

        pid = new_terminal()
        xdo("mousemove", "300", "300", "click", "3")
        time.sleep(0.5)
        ends(pid)
        xdo("key", "Escape")
        check("the end with its menu open")

        xdo("key", "ctrl+comma")
        time.sleep(1.5)
        xdo("key", "ctrl+f")
        time.sleep(0.3)
        xdo("type", "--delay", "10", "padding")
        time.sleep(0.4)
        xdo("key", "Return")         # reveals the setting in a moment
        time.sleep(0.1)
        xdo("key", "Escape")         # the search, then the window
        xdo("key", "Escape")
        check("Preferences closed while a setting is being shown")
    except RuntimeError as error:
        print(f"FAIL {error}")
        failures.append(str(error))
    finally:
        proc.terminate()
        try:
            proc.wait(10)
        except subprocess.TimeoutExpired:
            proc.kill()
        if failures:
            print(log()[-6000:])
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
