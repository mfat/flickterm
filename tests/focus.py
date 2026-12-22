#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""The terminal has the keyboard again after the menus, About,
Preferences and clicks on tabs: what is typed then reaches the program in it.

    focus.py path/to/flickterm path/to/compiled/schemas

Linux, on a display of its own (it types and clicks with xdotool): run it
through tests/run-headless.sh.
"""
from __future__ import annotations

import os
import shutil
import subprocess
import sys
import tempfile
import time

# Shows each line typed in the title.
PROGRAM = r'import sys; [print("\x1b]2;got " + line.strip() + "\a", end="", flush=True) for line in sys.stdin]'


def main() -> int:
    if not sys.platform.startswith("linux") or not shutil.which("xdotool") or "DISPLAY" not in os.environ:
        print("skipped: needs Linux, xdotool and an X display of its own")
        return 77
    if os.environ.get("WAYLAND_DISPLAY"):
        print("skipped: types with xdotool; run through tests/run-headless.sh")
        return 77
    failures = []

    def xdo(*args: str) -> str:
        return subprocess.run(["xdotool", *args], capture_output=True, text=True, timeout=20).stdout.strip()

    def wait_for(predicate, seconds=5.0) -> bool:
        deadline = time.monotonic() + seconds
        while time.monotonic() < deadline:
            if predicate():
                return True
            time.sleep(0.1)
        return predicate()

    home = tempfile.mkdtemp(prefix="flickterm-focus-")
    app = f"io.github.mfat.flickterm.Focus{os.getpid()}"
    log = open(os.path.join(home, "log"), "w+")
    proc = subprocess.Popen([os.path.abspath(sys.argv[1]), f"--gapplication-app-id={app}", "-e",
                             sys.executable, "-c", PROGRAM],
                            env=dict(os.environ, GSETTINGS_BACKEND="memory",
                                     GSETTINGS_SCHEMA_DIR=os.path.abspath(sys.argv[2])),
                            stdout=log, stderr=log)
    try:
        window = xdo("search", "--sync", "--onlyvisible", "--class", "flickterm").split()[0]
        xdo("windowfocus", "--sync", window)   # or the first keys are lost
        time.sleep(1.5)
        place = dict(line.split("=") for line in xdo("getwindowgeometry", "--shell", window).splitlines())
        left, top, width = int(place["X"]), int(place["Y"]), int(place["WIDTH"])

        def typed(name: str, word: str) -> None:
            xdo("type", "--delay", "20", word)
            xdo("key", "Return")
            ok = wait_for(lambda: xdo("getwindowname", window) == f"got {word}")
            print(f"{'ok  ' if ok else 'FAIL'} {name}", flush=True)
            if not ok:
                failures.append(name)
                # From the terminal again, for the next one.
                xdo("mousemove", str(left + 100), str(top + 300), "click", "1")

        def activate(action: str) -> None:
            subprocess.run(["gdbus", "call", "--session", "--dest", app, "--object-path", "/" + app.replace(".", "/"),
                            "--method", "org.gtk.Actions.Activate", action, "[]", "{}"], capture_output=True, timeout=10)

        def menu() -> None:
            xdo("mousemove", str(left + width - 143), str(top + 28), "click", "1")
            time.sleep(1)

        typed("at the start", "one")
        menu()
        xdo("mousemove", str(left + 100), str(top + 300), "click", "1")   # beside the menu: closes it
        time.sleep(0.7)
        typed("after the menu", "two")
        for item, word in (("about", "three"), ("preferences", "four")):
            menu()
            y = {"about": 528, "preferences": 496}[item]
            xdo("mousemove", str(left + width - 250), str(top + y), "click", "1")
            time.sleep(1.5)
            xdo("key", "Escape")
            time.sleep(1)
            xdo("windowfocus", "--sync", window)   # as a window manager does
            typed(f"after {item} from the menu", word)
            activate(item)
            time.sleep(1.5)
            xdo("key", "Escape")
            time.sleep(1)
            xdo("windowfocus", "--sync", window)
            typed(f"after {item} without the menu", word + "b")
        xdo("key", "ctrl+shift+t")
        time.sleep(1.5)
        for name, word in (("after switching tabs", "five"), ("after a click on the tab shown", "six")):
            xdo("mousemove", str(left + 190), str(top + 65), "click", "1")
            time.sleep(0.7)
            typed(name, word)
    finally:
        proc.terminate()
        try:
            proc.wait(10)
        except subprocess.TimeoutExpired:
            proc.kill()
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
