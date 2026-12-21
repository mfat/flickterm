#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Selecting in a program that keeps redrawing (htop): the screen holds
still while the text is dragged out with Shift, what was on it is what gets
copied, and the program's output comes back when the button is let go.

    selection.py path/to/flickterm

Linux, on a display of its own (it drags with xdotool): run it through
tests/run-headless.sh.
"""
from __future__ import annotations

import os
import shutil
import subprocess
import sys
import tempfile
import time

# Takes the mouse and redraws its rows; each frame also sets the title, by
# which the test sees what has reached the terminal.
PROGRAM = r"""
import sys, time
sys.stdout.write("\x1b[?1049h\x1b[?1000h\x1b[?1006h")
for n in range(10000):
    sys.stdout.write("".join(f"\x1b[{r};1Hframe{n:05d} " * 4 for r in range(1, 21)) + f"\x1b]2;frame{n:05d}\a")
    sys.stdout.flush()
    time.sleep(0.05)
"""


def main() -> int:
    if not sys.platform.startswith("linux") or not shutil.which("xdotool") or "DISPLAY" not in os.environ:
        print("skipped: needs Linux, xdotool and an X display of its own")
        return 77
    if os.environ.get("WAYLAND_DISPLAY"):
        print("skipped: drags with xdotool; run through tests/run-headless.sh")
        return 77
    failures = []

    def check(name: str, ok: bool) -> None:
        print(f"{'ok  ' if ok else 'FAIL'} {name}", flush=True)
        if not ok:
            failures.append(name)

    def xdotool(*args: str) -> str:
        return subprocess.run(["xdotool", *args], capture_output=True, text=True, timeout=20).stdout.strip()

    def title() -> str:
        return xdotool("search", "--onlyvisible", "--class", "flickterm", "getwindowname")

    def wait_for(predicate, seconds=10.0) -> bool:
        deadline = time.monotonic() + seconds
        while time.monotonic() < deadline:
            if predicate():
                return True
            time.sleep(0.1)
        return predicate()

    with tempfile.NamedTemporaryFile("w", suffix=".py") as program:
        program.write(PROGRAM)
        program.flush()
        app = f"io.github.mfat.flickterm.Select{os.getpid()}"
        proc = subprocess.Popen([os.path.abspath(sys.argv[1]), f"--gapplication-app-id={app}", "-e",
                                 sys.executable, program.name],
                                env=dict(os.environ, GSETTINGS_BACKEND="memory"),
                                stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        try:
            check("the program draws", wait_for(lambda: title().startswith("frame"), 20))
            time.sleep(0.5)
            xdotool("keydown", "shift", "mousemove", "60", "150", "mousedown", "1")
            for x in (100, 150, 200):
                xdotool("mousemove", str(x), "190")
            time.sleep(0.3)
            held = title()
            time.sleep(1)
            check("the screen holds still while selecting", held.startswith("frame") and title() == held)
            xdotool("mouseup", "1", "keyup", "shift")
            check("and moves on after", wait_for(lambda: title() not in ("", held)))
            if shutil.which("xclip"):
                copied = subprocess.run(["xclip", "-o", "-selection", "primary"], capture_output=True, text=True,
                                        timeout=10).stdout
                check("what was on the screen is what was copied", held in copied)
            # A plain click must not leave the terminal held.
            xdotool("keydown", "shift", "click", "1", "keyup", "shift")
            after = title()
            check("a click does not hold it", wait_for(lambda: title() not in ("", after)))
        finally:
            proc.terminate()
            try:
                proc.wait(10)
            except subprocess.TimeoutExpired:
                proc.kill()
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
