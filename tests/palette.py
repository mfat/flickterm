#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""The command palette: finds and runs commands, goes to terminals, opens
profiles, offers only what applies, and gives the keyboard back. Throwaway
settings.

    palette.py path/to/flickterm path/to/compiled/schemas

Linux, on a display of its own (it types with xdotool): run it through
tests/run-headless.sh.
"""
from __future__ import annotations

import os
import shutil
import subprocess
import sys
import time

sys.dont_write_bytecode = True
from throwaway import throwaway_folder   # noqa: E402

# A history to scroll, then each line typed shown in the title.
PROGRAM = r'''
import sys
print("\n".join(f"line {n}" for n in range(200)) + "\x1b]2;first\a", flush=True)
for line in sys.stdin:
    print("\x1b]2;got " + line.strip() + "\a", end="", flush=True)
'''


def main() -> int:
    if not sys.platform.startswith("linux") or not shutil.which("xdotool") or "DISPLAY" not in os.environ:
        print("skipped: needs Linux, xdotool and an X display of its own")
        return 77
    if os.environ.get("WAYLAND_DISPLAY"):
        print("skipped: types with xdotool; run through tests/run-headless.sh")
        return 77
    home = throwaway_folder(prefix="flickterm-palette-")
    log_path = os.path.join(home, "log")
    env = dict(os.environ, GSETTINGS_BACKEND="keyfile", GSETTINGS_SCHEMA_DIR=os.path.abspath(sys.argv[2]),
               XDG_CONFIG_HOME=os.path.join(home, "config"), SHELL="/bin/sh", G_MESSAGES_DEBUG="flickterm")
    failures = []

    def check(name: str, ok: bool) -> None:
        print(f"{'ok  ' if ok else 'FAIL'} {name}", flush=True)
        if not ok:
            failures.append(name)

    def log() -> str:
        with open(log_path, errors="replace") as handle:
            return handle.read()

    def wait_for(predicate, seconds=10.0) -> bool:
        deadline = time.monotonic() + seconds
        while time.monotonic() < deadline:
            if predicate():
                return True
            time.sleep(0.1)
        return predicate()

    def xdo(*args: str) -> str:
        return subprocess.run(["xdotool", *args], capture_output=True, text=True, timeout=20).stdout.strip()

    def type_text(text: str) -> None:
        xdo("type", "--delay", "15", text)

    def open_palette() -> None:
        ready = log().count("palette ready")
        xdo("key", "ctrl+shift+p")
        wait_for(lambda: log().count("palette ready") > ready)

    def close_with(*keys: str) -> None:
        closed = log().count("dialog closed")
        xdo("key", *keys)
        wait_for(lambda: log().count("dialog closed") > closed)

    def palette(text: str, *keys: str) -> None:
        open_palette()
        type_text(text)
        close_with(*keys, "Return")

    def ran(action: str, times: int = 1) -> bool:
        return wait_for(lambda: log().count(f"palette: {action}\n") == times)

    subprocess.run(["gsettings", "set", "io.github.mfat.flickterm", "profiles",
                    "[{'id': <'p1'>, 'name': <'Work'>, 'command': <'sleep 77'>}]"], env=env, check=True)
    with open(log_path, "w") as out:
        proc = subprocess.Popen([os.path.abspath(sys.argv[1]),
                                 f"--gapplication-app-id=io.github.mfat.flickterm.Palette{os.getpid()}",
                                 "-e", sys.executable, "-c", PROGRAM], env=env, cwd=home, stdout=out, stderr=out)
    try:
        window = xdo("search", "--sync", "--onlyvisible", "--class", "flickterm").split()[0]
        xdo("windowfocus", "--sync", window)   # or the first keys are lost
        title = lambda: xdo("getwindowname", window)
        wait_for(lambda: title() == "first" and "window has the keyboard" in log()
                 and "window size remembered" in log(), 20)

        palette("scr top")
        check("words in any part of the title find a command", ran("win.scroll-top"))
        check("and it scrolls to the top", wait_for(lambda: "scrolled to 0 of" in log()))
        palette("SCROLL TO B")
        check("in any case", ran("win.scroll-bottom"))

        # "scroll" lists: top, bottom, up one page, down one page.
        ups, downs = "win.scroll-page-up", "win.scroll-page-down"
        palette("scroll", "Down", "Down")
        check("Down goes down the list", ran(ups))
        palette("scroll", "Up")
        check("Up from the first goes to the last", ran(downs))
        palette("scroll", "Up", "Down", "Down", "Down", "Up", "Down")
        check("and Down from the last to the first", ran(ups, 2))
        palette("scroll", "Tab", "Tab", "Tab", "shift+Tab")
        check("Tab and Shift+Tab move too", ran(ups, 3))
        palette("scroll", "Next")
        check("Page Down goes to the end", ran(downs, 2))
        palette("scroll", "Next", "Prior")
        check("Page Up back to the start", ran("win.scroll-top", 2))
        open_palette()
        type_text("scroll")
        xdo("key", "Tab")
        type_text(" down")
        close_with("KP_Enter")
        check("typing goes on after moving; the keypad's Enter runs it", ran(downs, 3))

        open_palette()
        type_text("nothing like it")
        xdo("key", "Return")   # nothing to run
        close_with("ctrl+shift+p")   # its own shortcut closes it
        type_text("back")
        xdo("key", "Return")
        check("closed by its shortcut, the keyboard is the terminal's again", wait_for(lambda: title() == "got back"))

        if shutil.which("xclip"):
            subprocess.run(["xclip", "-i", "-selection", "clipboard"], input="oops", text=True, timeout=10,
                           stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            open_palette()
            xdo("key", "ctrl+shift+v")
            close_with("Escape")
            xdo("key", "Return")
            check("the window's shortcuts wait while it is open", wait_for(lambda: title() == "got")
                  or title() == "got ")

        open_palette()
        type_text("equalize")
        xdo("key", "Return")
        close_with("Escape")
        check("without a split, nothing for splits", "palette: win.equalize" not in log())

        palette("find")
        check("Find runs", ran("win.find") and wait_for(lambda: "find ready" in log()))
        type_text("line 42")
        check("and has the keyboard", wait_for(lambda: 'find: "line 42" found' in log()))
        found = log().count('find: "line 42" found')
        xdo("key", "Escape")
        palette("find next")
        check("Find Next goes on with the same text", ran("win.find-next")
              and wait_for(lambda: log().count('find: "line 42"') > found))

        palette("work")
        check("a profile opens in a new tab", ran("win.new-tab-profile::p1")
              and wait_for(lambda: title() == "sleep 77"))
        palette("got")
        check("an open terminal is gone to by its title", wait_for(lambda: title().startswith("got"))
              and "palette: terminal got" in log())
        type_text("here")
        xdo("key", "Return")
        check("and has the keyboard, too", wait_for(lambda: title() == "got here"))
        check("no warnings", "CRITICAL" not in log())
    finally:
        proc.terminate()
        try:
            proc.wait(10)
        except subprocess.TimeoutExpired:
            proc.kill()
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
