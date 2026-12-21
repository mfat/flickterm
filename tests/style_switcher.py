#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""The style switcher at the top of the window menu: its three buttons set
the "color-scheme" setting (follow, light, dark). On an X display of its
own (clicks with xdotool), with throwaway settings. Layouts on Xvfb are the
same every run, so the buttons are found by position.

    style_switcher.py path/to/flickterm path/to/compiled/schemas
"""
from __future__ import annotations

import os
import shutil
import subprocess
import sys
import tempfile
import time


def main() -> int:
    if not sys.platform.startswith("linux") or shutil.which("xdotool") is None or os.environ.get("WAYLAND_DISPLAY") \
            or "DISPLAY" not in os.environ:
        print("skipped: needs Linux, xdotool and an X display of its own")
        return 77
    flickterm, schemas = os.path.abspath(sys.argv[1]), sys.argv[2]
    home = tempfile.mkdtemp(prefix="flickterm-style-")
    env = dict(os.environ, GSETTINGS_BACKEND="keyfile", GSETTINGS_SCHEMA_DIR=schemas, SHELL="/bin/sh",
               XDG_CONFIG_HOME=os.path.join(home, "config"), XDG_CACHE_HOME=os.path.join(home, "cache"))
    failures = []

    def check(name: str, ok: bool) -> None:
        print(f"{'ok  ' if ok else 'FAIL'} {name}", flush=True)
        if not ok:
            failures.append(name)

    def scheme() -> str:
        return subprocess.run(["gsettings", "get", "io.github.mfat.flickterm", "color-scheme"], env=env,
                              capture_output=True, text=True).stdout.strip().strip("'")

    def xdo(*args: str) -> None:
        subprocess.run(["xdotool", *args], check=True)

    app = f"io.github.mfat.flickterm.Style{os.getpid()}"
    proc = subprocess.Popen([flickterm, f"--gapplication-app-id={app}", "-e", "sh", "-c", "sleep 60"],
                            env=env, cwd=home, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    try:
        window = subprocess.run(["xdotool", "search", "--sync", "--onlyvisible", "--class", "flickterm"],
                                capture_output=True, text=True, timeout=20).stdout.split()[0]
        geometry = dict(line.split("=") for line in subprocess.run(
            ["xdotool", "getwindowgeometry", "--shell", window], capture_output=True, text=True).stdout.split())
        x0, y0, width = int(geometry["X"]), int(geometry["Y"]), int(geometry["WIDTH"])
        xdo("windowfocus", "--sync", window)
        time.sleep(2)
        menu = (x0 + width - 143, y0 + 28)
        order = ("default", "light", "dark")   # the round buttons, left to right
        check("it starts following the system", scheme() == "default")
        for value in ("dark", "light", "default"):
            xdo("mousemove", str(menu[0]), str(menu[1]), "click", "1")
            time.sleep(1.5)   # the menu opens (slower when the machine is busy)
            # By keyboard, which GTK versions agree on (pixel positions vary):
            # the menu focuses the round buttons; Left twice reaches the first,
            # Right moves along, Space picks.
            if shutil.which("import") and os.environ.get("FLICKTERM_TEST_SCREENSHOTS"):
                # For CI: what the open menu looks like (GTK versions differ).
                subprocess.run(["import", "-window", "root",
                                os.path.join(os.environ["FLICKTERM_TEST_SCREENSHOTS"], f"style-{value}.png")])
            xdo("key", "Left", "Left", *(["Right"] * order.index(value)), "space")
            end = time.monotonic() + 4
            while scheme() != value and time.monotonic() < end:
                time.sleep(0.2)
            check(f"the {value} button sets it to {value}", scheme() == value)
            xdo("key", "Escape")
            time.sleep(0.5)
    finally:
        subprocess.run(["pkill", "-P", str(proc.pid)])
        try:
            proc.wait(10)
        except subprocess.TimeoutExpired:
            proc.kill()
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
