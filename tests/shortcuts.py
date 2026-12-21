#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Rebindable shortcuts: a changed binding applies at once in a running
window, the old keys stop, and a disabled one does nothing. Throwaway
settings; keys typed with xdotool on a display of its own.

    shortcuts.py path/to/flickterm path/to/compiled/schemas
"""
from __future__ import annotations

import os
import shutil
import subprocess
import sys
import tempfile
import time


def children(pid: int) -> list[int]:
    found = []
    for entry in os.listdir("/proc"):
        if entry.isdigit():
            try:
                with open(f"/proc/{entry}/stat") as handle:
                    if int(handle.read().rsplit(")", 1)[1].split()[1]) == pid:
                        found.append(int(entry))
            except OSError:
                pass
    return found


def wait_for(predicate, seconds=6.0) -> bool:
    deadline = time.monotonic() + seconds
    while time.monotonic() < deadline:
        if predicate():
            return True
        time.sleep(0.1)
    return predicate()


def main() -> int:
    if not sys.platform.startswith("linux") or shutil.which("xdotool") is None or os.environ.get("WAYLAND_DISPLAY") \
            or "DISPLAY" not in os.environ:
        print("skipped: needs Linux, xdotool and an X display of its own")
        return 77
    flickterm, schemas = os.path.abspath(sys.argv[1]), sys.argv[2]
    home = tempfile.mkdtemp(prefix="flickterm-shortcuts-")
    env = dict(os.environ, GSETTINGS_BACKEND="keyfile", GSETTINGS_SCHEMA_DIR=schemas, SHELL="/bin/sh",
               XDG_CONFIG_HOME=os.path.join(home, "config"), XDG_CACHE_HOME=os.path.join(home, "cache"))
    failures = []

    def check(name: str, ok: bool) -> None:
        print(f"{'ok  ' if ok else 'FAIL'} {name}", flush=True)
        if not ok:
            failures.append(name)

    def gsettings(*args: str) -> None:
        subprocess.run(["gsettings", *args], env=env, check=True)

    def keys(combo: str) -> None:
        subprocess.run(["xdotool", "key", combo], check=True)

    app = f"io.github.mfat.flickterm.Keys{os.getpid()}"
    flick = subprocess.Popen([flickterm, f"--gapplication-app-id={app}"], env=env, cwd=home,
                             stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    shells = lambda: len(children(flick.pid))
    try:
        check("one terminal to start with", wait_for(lambda: shells() == 1, 10))
        # The shell can start before the window takes keys: wait for it to
        # be shown and give it the focus, or the first key is lost.
        subprocess.run(["xdotool", "search", "--sync", "--onlyvisible", "--class", "flickterm",
                        "windowfocus", "--sync"], timeout=15, check=False,
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        time.sleep(0.5)
        keys("ctrl+shift+t")
        check("the default Ctrl+Shift+T opens a tab", wait_for(lambda: shells() == 2))

        gsettings("set", "io.github.mfat.flickterm", "shortcuts", "{'win.new-tab': '<Control><Alt>t'}")
        time.sleep(0.5)
        keys("ctrl+alt+t")
        check("after rebinding, Ctrl+Alt+T opens a tab in the running window", wait_for(lambda: shells() == 3))
        keys("ctrl+shift+t")
        time.sleep(1)
        check("and Ctrl+Shift+T no longer does", shells() == 3)

        gsettings("set", "io.github.mfat.flickterm", "shortcuts", "{'win.new-tab': ''}")
        time.sleep(0.5)
        keys("ctrl+alt+t")
        keys("ctrl+shift+t")
        time.sleep(1)
        check("a disabled shortcut does nothing", shells() == 3)
    finally:
        for pid in children(flick.pid):
            os.kill(pid, 9)
        try:
            flick.wait(10)
        except subprocess.TimeoutExpired:
            flick.kill()
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
