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

sys.dont_write_bytecode = True
from throwaway import throwaway_folder   # noqa: E402
from waiting import Log, TimedOut, happens, wait_for, xdo   # noqa: E402


def main() -> int:
    if not sys.platform.startswith("linux") or not shutil.which("xdotool") or not shutil.which("xclip") \
            or "DISPLAY" not in os.environ:
        print("skipped: needs Linux, xdotool, xclip and an X display of its own")
        return 77
    if os.environ.get("WAYLAND_DISPLAY"):
        print("skipped: types with xdotool; run through tests/run-headless.sh")
        return 77
    home = throwaway_folder(prefix="flickterm-teardown-")
    log_path = os.path.join(home, "log")
    env = dict(os.environ, HOME=home, SHELL="/bin/sh", GSETTINGS_BACKEND="memory",
               GSETTINGS_SCHEMA_DIR=os.path.abspath(sys.argv[2]), G_MESSAGES_DEBUG="flickterm")
    says = Log(log_path)
    failures = []

    def log() -> str:
        with open(log_path, errors="replace") as handle:
            return handle.read()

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
        if not happens(lambda: len(shells()) == len(before) + 1):
            raise RuntimeError("no new terminal")
        return next(pid for pid in shells() if pid not in before)

    def ends(pid: int) -> None:
        os.kill(pid, signal.SIGKILL)
        if not happens(lambda: pid not in shells()):
            raise RuntimeError("the shell did not end")

    def check(name: str) -> None:
        # What was pending comes due while a dialog opens and closes.
        ok = says.takes_input() and proc.poll() is None and "CRITICAL" not in log() and "Sanitizer" not in log()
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
        says.ready()

        pid = new_terminal()
        subprocess.run(["xclip", "-i", "-selection", "clipboard"], input="a\nb\n", text=True, timeout=10,
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        says.then("paste: question ready", lambda: xdo("key", "ctrl+shift+v"))
        ends(pid)
        if not happens(lambda: "paste: cancel" in log()):
            print("FAIL the question about a paste goes with its terminal")
            failures.append("question")
        says.wait("paste: question gone")
        xdo("type", "--delay", "10", "touch typed")
        xdo("key", "Return")
        if not happens(lambda: os.path.exists(os.path.join(home, "typed"))):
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
        says.then("find ready", lambda: xdo("key", "ctrl+shift+f"))
        xdo("type", "--delay", "10", "x")
        ends(pid)
        check("the end with the find box open")

        pid = new_terminal()
        xdo("key", "alt+1")
        # Lists the other terminal, first.
        says.then("palette ready", lambda: xdo("key", "ctrl+shift+p"))
        ends(pid)
        says.then("dialog closed", lambda: xdo("key", "Return"))
        check("the palette's terminal ended before it was picked")

        pid = new_terminal()
        says.then("palette ready", lambda: xdo("key", "ctrl+shift+p"))
        xdo("type", "--delay", "10", "clear")
        ends(pid)
        says.then("dialog closed", lambda: xdo("key", "Return"))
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
        says.input_done()   # its tab is there, or the click goes to what was
        says.then("context menu at", lambda: xdo("mousemove", "300", "300", "click", "3"))
        ends(pid)
        xdo("key", "Escape")
        check("the end with its menu open")

        says.then("preferences has the keyboard", lambda: xdo("key", "ctrl+comma"))
        xdo("key", "ctrl+f")
        says.then("preferences search: padding\n", lambda: xdo("type", "--delay", "10", "padding"))
        xdo("key", "Return")         # reveals the setting in a moment
        # The search, then the window.
        says.then("preferences closed", lambda: xdo("key", "Escape", "Escape"))
        xdo("search", "--onlyvisible", "--class", "flickterm", "windowfocus", "--sync")
        check("Preferences closed while a setting is being shown")
    except (RuntimeError, TimedOut) as error:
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
