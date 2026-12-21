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


def top_windows() -> dict[str, tuple[int, int, int, int]]:
    """Mapped top-level windows (menus are their own windows on X11): id -> x, y, width, height."""
    out = subprocess.run(["xwininfo", "-root", "-children"], capture_output=True, text=True).stdout
    found = {}
    for line in out.splitlines():
        line = line.strip()
        if not line.startswith("0x"):
            continue
        wid = line.split()[0]
        info = subprocess.run(["xwininfo", "-id", wid], capture_output=True, text=True).stdout
        if "IsViewable" not in info:
            continue
        values = {}
        for key in ("Absolute upper-left X", "Absolute upper-left Y", "Width", "Height"):
            for row in info.splitlines():
                if row.strip().startswith(key + ":"):
                    values[key] = int(row.split(":")[1])
        if len(values) == 4:
            found[wid] = (values["Absolute upper-left X"], values["Absolute upper-left Y"],
                          values["Width"], values["Height"])
    return found


def main() -> int:
    if not sys.platform.startswith("linux") or shutil.which("xdotool") is None or os.environ.get("WAYLAND_DISPLAY") \
            or "DISPLAY" not in os.environ or shutil.which("xwininfo") is None:
        print("skipped: needs Linux, xdotool, xwininfo and an X display of its own")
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
        # The three round buttons share the menu's width (margins aside), in
        # its first row: found from the menu's own window, not fixed offsets
        # (GTK versions lay the menu out a little differently).
        order = ("default", "light", "dark")
        check("it starts following the system", scheme() == "default")
        for value in ("dark", "light", "default"):
            before = top_windows()
            xdo("mousemove", str(menu[0]), str(menu[1]), "click", "1")
            popup = None
            end = time.monotonic() + 5
            while popup is None and time.monotonic() < end:
                time.sleep(0.3)
                new = {k: v for k, v in top_windows().items() if k not in before and v[2] > 100}
                popup = max(new.values(), key=lambda g: g[2] * g[3]) if new else None
            if popup is None:
                check(f"the menu opens for {value}", False)
                continue
            px, py, pw, ph = popup
            inner = pw - 2 * 30          # popover padding and the switcher's margins
            bx = px + 30 + inner * (2 * order.index(value) + 1) // 6
            xdo("mousemove", str(bx), str(py + 46), "click", "1")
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
