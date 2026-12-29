#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""The dropdown terminal: `flickterm --dropdown` shows it along the top of
the screen at the set height, and again hides it, both with a slide that
never resizes it. On an X display of its own (reads window geometry with
xdotool, and the slide from the window's shape). Throwaway settings.

    dropdown.py path/to/flickterm path/to/compiled/schemas
"""
from __future__ import annotations

import ctypes
import os
import re
import shutil
import subprocess
import sys
import threading
import time

sys.dont_write_bytecode = True
from throwaway import throwaway_folder   # noqa: E402
from waiting import Log, happens, wait_for   # noqa: E402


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


class Watch:
    """The heights one window shows and has, sampled while something happens."""

    def __init__(self, window: int) -> None:
        self.x11, self.xext = ctypes.CDLL("libX11.so.6"), ctypes.CDLL("libXext.so.6")
        self.x11.XOpenDisplay.restype = ctypes.c_void_p
        self.display = ctypes.c_void_p(self.x11.XOpenDisplay(None))
        self.window = ctypes.c_ulong(window)
        self.shown: list[int] = []
        self.sizes: set[int] = set()
        self.running = True
        self.thread = threading.Thread(target=self.run)

    def sample(self) -> None:
        ints = [ctypes.c_int() for _ in range(6)]
        sizes = [ctypes.c_uint() for _ in range(4)]
        self.xext.XShapeQueryExtents(self.display, self.window, *map(ctypes.byref, (
            ints[0], ints[1], ints[2], sizes[0], sizes[1], ints[3], ints[4], ints[5], sizes[2], sizes[3])))
        root, x, y = ctypes.c_ulong(), ctypes.c_int(), ctypes.c_int()
        width, height, border, depth = (ctypes.c_uint() for _ in range(4))
        self.x11.XGetGeometry(self.display, self.window, *map(ctypes.byref, (root, x, y, width, height, border, depth)))
        if not self.shown or self.shown[-1] != sizes[1].value:
            self.shown.append(sizes[1].value)
        self.sizes.add(height.value)

    def run(self) -> None:
        while self.running:
            self.sample()
            time.sleep(0.003)

    def __enter__(self) -> Watch:
        self.thread.start()
        return self

    def __exit__(self, *_: object) -> None:
        self.running = False
        self.thread.join()
        self.x11.XCloseDisplay(self.display)


def window_of_height(height: int) -> int:
    out = subprocess.run(["xdotool", "search", "--onlyvisible", "--class", "flickterm"],
                         capture_output=True, text=True).stdout.split()
    for window in out:
        text = subprocess.run(["xdotool", "getwindowgeometry", window], capture_output=True, text=True).stdout
        if f"x{height}\n" in text:
            return int(window)
    return 0


def main() -> int:
    if not sys.platform.startswith("linux") or shutil.which("xdotool") is None or os.environ.get("WAYLAND_DISPLAY") \
            or "DISPLAY" not in os.environ:
        print("skipped: needs Linux, xdotool and an X display of its own")
        return 77
    flickterm, schemas = os.path.abspath(sys.argv[1]), sys.argv[2]
    home = throwaway_folder(prefix="flickterm-dropdown-")
    env = dict(os.environ, GSETTINGS_BACKEND="keyfile", GSETTINGS_SCHEMA_DIR=schemas, SHELL="/bin/sh",
               XDG_CONFIG_HOME=os.path.join(home, "config"), XDG_CACHE_HOME=os.path.join(home, "cache"),
               G_MESSAGES_DEBUG="flickterm")
    says, says_still = Log(os.path.join(home, "log")), Log(os.path.join(home, "log-still"))
    app = f"io.github.mfat.flickterm.Drop{os.getpid()}"
    failures = []
    still = None

    def check(name: str, ok: bool) -> None:
        print(f"{'ok  ' if ok else 'FAIL'} {name}", flush=True)
        if not ok:
            failures.append(name)

    root = subprocess.run(["xdotool", "getdisplaygeometry"], capture_output=True, text=True).stdout.split()
    width, height = int(root[0]), int(root[1])
    subprocess.run(["gsettings", "set", "io.github.mfat.flickterm", "dropdown-height", "40"], env=env, check=True)
    with open(says.path, "w") as out:
        main_window = subprocess.Popen([flickterm, f"--gapplication-app-id={app}", "-e", "sh", "-c", "sleep 60"],
                                       env=env, cwd=home, stdout=out, stderr=out)
    toggle = [flickterm, f"--gapplication-app-id={app}", "--dropdown"]

    def press(log: Log, down: bool) -> None:
        """Toggle it, and wait until it is all the way down, with the keyboard, or gone."""
        slid, active = log.count("dropdown: slid down"), log.count("window has the keyboard")
        subprocess.run(toggle, env=env, timeout=20)
        if down:
            wait_for(lambda: log.count("dropdown: slid down") > slid and log.count("window has the keyboard") > active)
        else:
            wait_for(lambda: expected not in visible_windows())

    try:
        says.wait("window size remembered", 20)
        expected = (0, 0, width, height * 40 // 100)
        press(says, True)
        check(f"--dropdown shows it along the top at 40% of the height {expected}", expected in visible_windows())
        press(says, False)
        check("--dropdown again hides it", expected not in visible_windows() and len(visible_windows()) == 1)
        press(says, True)
        check("and shows it again", expected in visible_windows())

        full = expected[3]
        window = window_of_height(full)
        with Watch(window) as up:
            press(says, False)
        print("     up:", up.shown)
        between = [h for h in up.shown if 1 < h < full]
        check("it slides up", len(between) >= 3 and between == sorted(between, reverse=True))
        check("and is hidden after that", expected not in visible_windows())
        with Watch(window) as down:
            press(says, True)
            wait_for(lambda: down.shown[-1:] == [full])
        print("     down:", down.shown)
        between = [h for h in down.shown if 1 < h < full]
        check("it slides down", len(between) >= 3 and between == sorted(between) and down.shown[-1] == full)
        check("its size stays the same throughout", up.sizes | down.sizes == {full})
        # Two at once: the second turns the first one's slide around.
        slid = says.count("dropdown: slid down")
        both = [subprocess.Popen(toggle, env=env) for _ in range(2)]
        for each in both:
            each.wait(20)
        check("two quick presses leave it as it was", happens(lambda: says.count("dropdown: slid down") > slid)
              and expected in visible_windows())

        # The desktop's "no animations".
        os.makedirs(os.path.join(home, "config", "gtk-4.0"), exist_ok=True)
        with open(os.path.join(home, "config", "gtk-4.0", "settings.ini"), "w", encoding="utf-8") as ini:
            ini.write("[Settings]\ngtk-enable-animations=false\n")
        with open(says_still.path, "w") as out:
            still = subprocess.Popen([flickterm, f"--gapplication-app-id={app}Still", "-e", "sh", "-c", "sleep 60"],
                                     env=env, cwd=home, stdout=out, stderr=out)
        press(says, False)   # the first one's: out of the way
        says_still.wait("window size remembered", 20)
        toggle[1] += "Still"
        press(says_still, True)
        window = window_of_height(full)
        with Watch(window) as quick:
            press(says_still, False)
            press(says_still, True)
        print("     without animations:", quick.shown)
        check("no slide when animations are off", window != 0 and not [h for h in quick.shown if 1 < h < full])
    finally:
        if still is not None:
            subprocess.run(["pkill", "-P", str(still.pid)])
            try:
                still.wait(10)
            except subprocess.TimeoutExpired:
                still.kill()
        # Only our own: the terminals' programs are flickterm's children.
        subprocess.run(["pkill", "-P", str(main_window.pid)])
        try:
            main_window.wait(10)
        except subprocess.TimeoutExpired:
            main_window.kill()
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
