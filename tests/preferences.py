#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Preferences: the sidebar changes pages, search finds a setting and goes
to it, typing in a setting's own field stays there, a shortcut can be
recorded, the window can be resized and Escape closes it. Throwaway settings.

    preferences.py path/to/flickterm path/to/compiled/schemas

Linux, on a display of its own (it types with xdotool): run it through
tests/run-headless.sh.
"""
from __future__ import annotations

import os
import shutil
import subprocess
import sys
import tempfile
import time


def main() -> int:
    if not sys.platform.startswith("linux") or not shutil.which("xdotool") or not shutil.which("xprop") or "DISPLAY" not in os.environ:
        print("skipped: needs Linux, xdotool and an X display of its own")
        return 77
    if os.environ.get("WAYLAND_DISPLAY"):
        print("skipped: types with xdotool; run through tests/run-headless.sh")
        return 77
    home = tempfile.mkdtemp(prefix="flickterm-preferences-")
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
        return subprocess.run(["xdotool", *args], capture_output=True, text=True, timeout=20).stdout

    def last(what: str) -> str:
        lines = [line for line in log().splitlines() if f"preferences {what}: " in line]
        return lines[-1].split(f"preferences {what}: ")[1] if lines else ""

    def profiles(*value: str) -> str:
        return subprocess.run(["gsettings", "set" if value else "get", "io.github.mfat.flickterm", "profiles", *value],
                              env=env, capture_output=True, text=True, check=True).stdout

    def search(text: str) -> None:
        xdo("key", "ctrl+f")
        time.sleep(0.3)
        xdo("key", "ctrl+a")
        xdo("type", "--delay", "20", text)
        time.sleep(0.6)
        xdo("key", "Return")

    profiles("[{'id': <'p1'>, 'name': <'Work'>}]")
    with open(log_path, "w") as out:
        proc = subprocess.Popen([os.path.abspath(sys.argv[1]),
                                 f"--gapplication-app-id=io.github.mfat.flickterm.Prefs{os.getpid()}"],
                                env=env, cwd=home, stdout=out, stderr=out)
    try:
        # Shown, and with the focus, or the first keys are lost.
        xdo("search", "--sync", "--onlyvisible", "--class", "flickterm", "windowfocus", "--sync")
        time.sleep(1.5)
        xdo("key", "ctrl+comma")
        check("it opens on the first page", wait_for(lambda: last("page") == "Appearance"))
        time.sleep(1.5)
        xdo("key", "Down")
        check("the sidebar has the focus: Down is the next page", wait_for(lambda: last("page") == "Behavior"))

        search("right-click")
        check("search goes to a setting", wait_for(lambda: last("setting") == "Paste with Right-Click"))
        search("SHORTC")
        check("and to a page, in any case", wait_for(lambda: last("page") == "Shortcuts"))
        search("work command")
        check("and into a profile", wait_for(lambda: last("setting") == "Command") and last("page") == "Profiles")
        time.sleep(0.5)
        xdo("type", "--delay", "20", "htop")
        check("typing in a setting stays there", wait_for(lambda: "'command': <'htop'>" in profiles()))
        search("select all")
        check("the closest title comes first", wait_for(lambda: last("setting") == "Select All"))
        xdo("key", "Tab", "space")   # its Change button
        time.sleep(1)
        xdo("key", "ctrl+alt+j")
        check("a shortcut is recorded", wait_for(lambda: "<Control><Alt>j" in subprocess.run(
            ["gsettings", "get", "io.github.mfat.flickterm", "shortcuts"], env=env, capture_output=True,
            text=True).stdout))
        time.sleep(0.5)

        window = xdo("search", "--onlyvisible", "--name", "^Preferences$").split()[-1]
        hints = subprocess.run(["xprop", "-id", window, "WM_NORMAL_HINTS"], capture_output=True, text=True).stdout
        limits = [line for line in hints.splitlines() if "maximum size" in line]
        check("the window can be resized", "minimum size" in hints and not limits)
        open_windows = lambda: xdo("search", "--onlyvisible", "--name", "^Preferences$").split()
        for _ in range(3):   # the search first, then the window
            if open_windows():
                xdo("key", "Escape")
                time.sleep(0.5)
        check("Escape closes it", not open_windows())
        check("and Flickterm goes on", proc.poll() is None)
        # CI's containers have no accessibility bus, which GTK mentions.
        warnings = [line for line in log().splitlines() if "accessibility bus" not in line
                    and any(word in line for word in ("CRITICAL", "Gtk-WARNING", "Adwaita-WARNING"))]
        check("no warnings" + "".join(f"\n     {line}" for line in warnings), not warnings)
    finally:
        proc.terminate()
        try:
            proc.wait(10)
        except subprocess.TimeoutExpired:
            proc.kill()
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
