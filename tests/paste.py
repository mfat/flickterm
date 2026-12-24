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
import time

sys.dont_write_bytecode = True
from throwaway import throwaway_folder   # noqa: E402

# Writes the lines it is sent to a file, and all it is sent at once to
# another; "mark" turns bracketed paste on.
PROGRAM = r'''
import os, sys, termios
mode = termios.tcgetattr(0)
mode[3] &= ~termios.ICANON
termios.tcsetattr(0, termios.TCSANOW, mode)
print("\x1b]2;ready\a", end="", flush=True)
line = b""
while data := os.read(0, 4096):
    with open(sys.argv[1] + ".raw", "ab") as out:
        out.write(data)
    *lines, line = (line + data).split(b"\n")
    for done in lines:
        with open(sys.argv[1], "ab") as out:
            out.write(done + b"\n")
        if done == b"mark":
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
    home = throwaway_folder(prefix="flickterm-paste-")
    log_path, got_path = os.path.join(home, "log"), os.path.join(home, "got")
    for path in (got_path, got_path + ".raw"):
        open(path, "w").close()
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

    def wait_for(predicate, seconds=10.0) -> bool:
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

    count = lambda text: read(log_path).count(text)

    def then(text: str, act) -> bool:
        """Do something, and wait until the log says @text once more."""
        before = count(text)
        act()
        return wait_for(lambda: count(text) > before)

    def asks(name: str, *how: str) -> None:
        before, had = asked(), got()
        ready = then("paste: question ready", lambda: xdo(*how))
        check(f"{name} asks first", ready and asked() == before + 1 and got() == had)

    def answer(response: str, *keys: str) -> bool:
        answered = count(f"paste: {response}\n")
        return then("paste: question gone", lambda: xdo("key", *keys)) \
            and wait_for(lambda: count(f"paste: {response}\n") > answered)

    def keys_done() -> None:
        """Flickterm has seen every key until now: the palette opens and closes."""
        then("palette ready", lambda: xdo("key", "ctrl+shift+p"))
        then("dialog closed", lambda: xdo("key", "Escape"))

    def clipboard() -> str:
        return subprocess.run(["xclip", "-o", "-selection", "clipboard"], capture_output=True, text=True,
                              timeout=10).stdout

    def change(key: str, value: str) -> None:
        then(f"setting changed: {key}\n", lambda: setting(key, value))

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
        title = lambda: subprocess.run(["xdotool", "search", "--onlyvisible", "--class", "flickterm", "getwindowname"],
                                       capture_output=True, text=True).stdout.strip()
        wait_for(lambda: title() == "ready" and count("window has the keyboard")
                 and count("window size remembered"), 20)
        copy("one line")
        xdo("key", "ctrl+shift+v")
        wait_for(lambda: read(got_path + ".raw") == "one line")
        xdo("key", "Return")
        check("one line is pasted at once", wait_for(lambda: got() == "one line\n") and asked() == 0)

        copy("first\nsecond\n")
        asks("Ctrl+Shift+V with line breaks", "key", "ctrl+shift+v")
        xdo("key", "ctrl+shift+v")
        check("Enter cancels", answer("cancel", "Return") and got() == "one line\n")
        check("only once at a time", asked() == 1)
        asks("a right click", "mousemove", "300", "300", "click", "3")
        check("Escape cancels", answer("cancel", "Escape") and got() == "one line\n")
        copy("third\nfourth\n", "primary")
        asks("a middle click", "click", "2")
        check("Paste pastes it", answer("paste", "alt+p")
              and wait_for(lambda: got() == "one line\nthird\nfourth\n"))

        xdo("type", "--delay", "15", "mark")
        xdo("key", "Return")
        check("the keyboard is the terminal's again", wait_for(lambda: got().endswith("mark\n")))
        before = asked()
        xdo("key", "ctrl+shift+v")
        check("a program that marks pastes gets them at once", wait_for(lambda: "first\nsecond\n" in got())
              and asked() == before)

        change("confirm-unsafe-paste", "false")
        copy("\x1b[201~evil\n")
        xdo("key", "ctrl+shift+v")
        check("turned off, it does not ask", wait_for(lambda: "evil\n" in got()) and asked() == before)
        change("confirm-unsafe-paste", "true")
        asks("an attempt to end the mark", "key", "ctrl+shift+v")
        xdo("key", "alt+d")
        check("Do not ask again turns it off", answer("paste", "alt+p") and wait_for(lambda: setting("confirm-unsafe-paste") == "false"))

        # The clipboard's owner is stopped, so it answers late: first with the
        # terminal still there (the answer does come), then once it has
        # closed, when nobody is left to ask.
        change("confirm-unsafe-paste", "true")
        risky = lambda: read(log_path).count("paste: could run commands\n")
        children = lambda: len(subprocess.run(["pgrep", "-P", str(proc.pid)], capture_output=True,
                                              text=True).stdout.split())
        before = children()
        xdo("key", "ctrl+shift+t")   # Flickterm goes on with this one
        wait_for(lambda: children() == before + 1)
        xdo("key", "alt+1")
        for close in (False, True):
            owner = subprocess.Popen(["xclip", "-i", "-quiet", "-selection", "clipboard"], stdin=subprocess.PIPE,
                                     stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            owner.stdin.write(b"\x1b[201~late\n")   # risky to this program, which marks pastes
            owner.stdin.close()
            wait_for(lambda: "late" in clipboard())
            before, terminals, ready = risky(), children(), count("paste: question ready")
            owner.send_signal(signal.SIGSTOP)
            try:
                xdo("key", "ctrl+shift+v")
                keys_done()
                waiting = risky() == before
                if close:
                    xdo("key", "ctrl+shift+w")
                    check("the terminal closes before the clipboard answers",
                          waiting and wait_for(lambda: children() == terminals - 1))
            finally:
                owner.send_signal(signal.SIGCONT)
            if close:
                # Asked after Flickterm, answered after it too.
                wait_for(lambda: "late" in clipboard())
                keys_done()
                check("the late answer does not reach the closed terminal", risky() == before)
                check("and Flickterm goes on", proc.poll() is None)
            else:
                check("a late answer asks, too", waiting and wait_for(lambda: count("paste: question ready") > ready)
                      and risky() == before + 1)
                answer("cancel", "Escape")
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
