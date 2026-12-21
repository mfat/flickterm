#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""The dropdown terminal: `flickterm --dropdown` shows it along the top of
the screen at the set height, and again hides it. On an X display of its
own (reads window geometry with xdotool). Throwaway settings.

    dropdown.py path/to/flickterm path/to/compiled/schemas
"""
from __future__ import annotations

import os
import re
import shutil
import subprocess
import sys
import tempfile
import time


def visible_windows() -> list[tuple[int, int, int, int]]:
    out = subprocess.run(["xdotool", "search", "--onlyvisible", "--class", "flickterm"],
                         capture_output=True, text=True).stdout.split()
    found = []
    for window in out:
        text = subprocess.run(["xdotool", "getwindowgeometry", window], capture_output=True, text=True).stdout
        position = re.search(r"Position: (\d+),(\d+)", text)
        size = re.search(r"Geometry: (\d+)x(\d+)", text)
        if position and size:
            found.append((int(position[1]), int(position[2]), int(size[1]), int(size[2])))
    return found


def main() -> int:
    if not sys.platform.startswith("linux") or shutil.which("xdotool") is None or os.environ.get("WAYLAND_DISPLAY") \
            or "DISPLAY" not in os.environ:
        print("skipped: needs Linux, xdotool and an X display of its own")
        return 77
    flickterm, schemas = os.path.abspath(sys.argv[1]), sys.argv[2]
    home = tempfile.mkdtemp(prefix="flickterm-dropdown-")
    env = dict(os.environ, GSETTINGS_BACKEND="keyfile", GSETTINGS_SCHEMA_DIR=schemas, SHELL="/bin/sh",
               XDG_CONFIG_HOME=os.path.join(home, "config"), XDG_CACHE_HOME=os.path.join(home, "cache"))
    app = f"io.github.mfat.flickterm.Drop{os.getpid()}"
    failures = []

    def check(name: str, ok: bool) -> None:
        print(f"{'ok  ' if ok else 'FAIL'} {name}", flush=True)
        if not ok:
            failures.append(name)

    root = subprocess.run(["xdotool", "getdisplaygeometry"], capture_output=True, text=True).stdout.split()
    width, height = int(root[0]), int(root[1])
    subprocess.run(["gsettings", "set", "io.github.mfat.flickterm", "dropdown-height", "40"], env=env, check=True)
    main_window = subprocess.Popen([flickterm, f"--gapplication-app-id={app}", "-e", "sh", "-c", "sleep 60"],
                                   env=env, cwd=home, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    try:
        time.sleep(3)
        subprocess.run([flickterm, f"--gapplication-app-id={app}", "--dropdown"], env=env, timeout=20)
        time.sleep(1.5)
        expected = (0, 0, width, height * 40 // 100)
        check(f"--dropdown shows it along the top at 40% of the height {expected}", expected in visible_windows())
        subprocess.run([flickterm, f"--gapplication-app-id={app}", "--dropdown"], env=env, timeout=20)
        time.sleep(1)
        check("--dropdown again hides it", expected not in visible_windows() and len(visible_windows()) == 1)
        subprocess.run([flickterm, f"--gapplication-app-id={app}", "--dropdown"], env=env, timeout=20)
        time.sleep(1)
        check("and shows it again", expected in visible_windows())
    finally:
        # Only our own: the terminals' programs are flickterm's children.
        subprocess.run(["pkill", "-P", str(main_window.pid)])
        try:
            main_window.wait(10)
        except subprocess.TimeoutExpired:
            main_window.kill()
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
