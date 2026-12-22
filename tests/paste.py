#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Pasting text that could run commands by itself asks first, whichever way
it is pasted; a program that marks pastes is not asked about. Throwaway
settings.

    paste.py path/to/flickterm path/to/compiled/schemas

Linux, on a display of its own (it types with xdotool, copies with xclip):
run it through tests/run-headless.sh.
"""
from __future__ import annotations

import os
import shutil
import signal
import subprocess
import sys
import tempfile
import time

# Writes what it is sent to a file; "mark" turns bracketed paste on.
PROGRAM = r'''
import sys
for line in sys.stdin:
    with open(sys.argv[1], "a") as out:
        out.write(line)
    if line == "mark\n":
        print("\x1b[?2004h", end="", flush=True)
'''


def main() -> int:
    if not sys.platform.startswith("linux") or not shutil.which("xdotool") or not shutil.which("xclip") \
            or "DISPLAY" not in os.environ:
        print("skipped: needs Linux, xdotool, xclip and an X display of its own")
        return 77
    if os.environ.get("WAYLAND_DISPLAY"):
        print("skipped: types with xdotool; run through tests/run-headless.sh")
        return 77
    home = tempfile.mkdtemp(prefix="flickterm-paste-")
    log_path, got_path = os.path.join(home, "log"), os.path.join(home, "got")
    open(got_path, "w").close()
    env = dict(os.environ, GSETTINGS_BACKEND="keyfile", GSETTINGS_SCHEMA_DIR=os.path.abspath(sys.argv[2]),
               XDG_CONFIG_HOME=os.path.join(home, "config"), G_MESSAGES_DEBUG="flickterm")
    failures = []

    def check(name: str, ok: bool) -> None:
        print(f"{'ok  ' if ok else 'FAIL'} {name}", flush=True)
        if not ok:
            failures.append(name)

    def read(path: str) -> str:
        with open(path, errors="replace") as handle:
            return handle.read()

    def wait_for(predicate, seconds=5.0) -> bool:
        deadline = time.monotonic() + seconds
        while time.monotonic() < deadline:
            if predicate():
                return True
            time.sleep(0.1)
        return predicate()

    def xdo(*args: str) -> None:
        subprocess.run(["xdotool", *args], stdout=subprocess.DEVNULL, timeout=20)

    def copy(text: str, selection: str = "clipboard") -> None:
        subprocess.run(["xclip", "-i", "-selection", selection], input=text, text=True, timeout=10,
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)

    asked = lambda: read(log_path).count("paste: asking\n")
    got = lambda: read(got_path)

    def asks(name: str, *how: str) -> None:
        before, had = asked(), got()
        xdo(*how)
        check(f"{name} asks first", wait_for(lambda: asked() == before + 1) and got() == had)
        time.sleep(0.6)

    def setting(key: str, *value: str) -> str:
        return subprocess.run(["gsettings", "set" if value else "get", "io.github.mfat.flickterm", key, *value],
                              env=env, capture_output=True, text=True, check=True).stdout.strip()

    setting("right-click-paste", "true")
    with open(log_path, "w") as out:
        proc = subprocess.Popen([os.path.abspath(sys.argv[1]),
                                 f"--gapplication-app-id=io.github.mfat.flickterm.Paste{os.getpid()}",
                                 "-e", sys.executable, "-c", PROGRAM, got_path], env=env, cwd=home,
                                stdout=out, stderr=out)
    try:
        # Shown, and with the focus, or the first keys are lost.
        xdo("search", "--sync", "--onlyvisible", "--class", "flickterm", "windowfocus", "--sync")
        time.sleep(1.5)
        copy("one line")
        xdo("key", "ctrl+shift+v")
        time.sleep(0.4)
        xdo("key", "Return")
        check("one line is pasted at once", wait_for(lambda: got() == "one line\n") and asked() == 0)

        copy("first\nsecond\n")
        asks("Ctrl+Shift+V with line breaks", "key", "ctrl+shift+v")
        xdo("key", "ctrl+shift+v")
        time.sleep(0.5)
        check("only once at a time", asked() == 1)
        xdo("key", "Return")
        time.sleep(0.8)
        check("Enter cancels", got() == "one line\n")
        asks("a right click", "mousemove", "300", "300", "click", "3")
        xdo("key", "Escape")
        time.sleep(0.8)
        check("Escape cancels", got() == "one line\n")
        copy("third\nfourth\n", "primary")
        asks("a middle click", "click", "2")
        xdo("key", "alt+p")
        check("Paste pastes it", wait_for(lambda: got() == "one line\nthird\nfourth\n"))
        time.sleep(0.5)

        xdo("type", "--delay", "15", "mark")
        xdo("key", "Return")
        check("the keyboard is the terminal's again", wait_for(lambda: got().endswith("mark\n")))
        before = asked()
        xdo("key", "ctrl+shift+v")
        check("a program that marks pastes gets them at once", wait_for(lambda: "first\nsecond\n" in got())
              and asked() == before)

        setting("confirm-unsafe-paste", "false")
        copy("\x1b[201~evil\n")
        time.sleep(0.5)
        xdo("key", "ctrl+shift+v")
        check("turned off, it does not ask", wait_for(lambda: "evil\n" in got()) and asked() == before)
        setting("confirm-unsafe-paste", "true")
        time.sleep(0.5)
        asks("an attempt to end the mark", "key", "ctrl+shift+v")
        xdo("key", "alt+d")
        xdo("key", "alt+p")
        check("Do not ask again turns it off", wait_for(lambda: setting("confirm-unsafe-paste") == "false"))

        # The clipboard's owner is stopped, so it answers late: first with the
        # terminal still there (the answer does come), then once it has
        # closed, when nobody is left to ask.
        setting("confirm-unsafe-paste", "true")
        xdo("key", "ctrl+shift+t")   # Flickterm goes on with this one
        time.sleep(1.5)
        xdo("key", "alt+1")
        risky = lambda: read(log_path).count("paste: could run commands\n")
        children = lambda: len(subprocess.run(["pgrep", "-P", str(proc.pid)], capture_output=True,
                                              text=True).stdout.split())
        for close in (False, True):
            owner = subprocess.Popen(["xclip", "-i", "-quiet", "-selection", "clipboard"], stdin=subprocess.PIPE,
                                     stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            owner.stdin.write(b"\x1b[201~late\n")   # risky to this program, which marks pastes
            owner.stdin.close()
            time.sleep(0.8)
            before, terminals = risky(), children()
            owner.send_signal(signal.SIGSTOP)
            try:
                xdo("key", "ctrl+shift+v")
                time.sleep(0.5)
                waiting = risky() == before
                if close:
                    xdo("key", "ctrl+shift+w")
                    check("the terminal closes before the clipboard answers",
                          waiting and wait_for(lambda: children() == terminals - 1))
                    time.sleep(0.5)
            finally:
                owner.send_signal(signal.SIGCONT)
            if close:
                time.sleep(1)
                check("the late answer does not reach the closed terminal", risky() == before)
                check("and Flickterm goes on", proc.poll() is None)
            else:
                check("a late answer asks, too", waiting and wait_for(lambda: risky() == before + 1))
                time.sleep(0.6)
                xdo("key", "Escape")
                time.sleep(0.6)
            owner.kill()
        check("no warnings", "CRITICAL" not in read(log_path))
    finally:
        proc.terminate()
        try:
            proc.wait(10)
        except subprocess.TimeoutExpired:
            proc.kill()
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
