#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Images: a program in flickterm sees the window's size in pixels (image
tools such as kitten icat refuse to work without it), and it is the grid
times the cell size. Drawing the images themselves is gtkghostty's (tested
there). Throwaway settings.

    images.py path/to/flickterm path/to/compiled/schemas
"""
from __future__ import annotations

import os
import subprocess
import sys

sys.dont_write_bytecode = True
from throwaway import throwaway_folder   # noqa: E402

PROBE = r"""
import fcntl, struct, sys, termios, time
deadline, xpixel = time.monotonic() + 10, 0   # known once the window is laid out
while xpixel == 0 and time.monotonic() < deadline:
    time.sleep(0.05)
    rows, cols, xpixel, ypixel = struct.unpack("HHHH", fcntl.ioctl(0, termios.TIOCGWINSZ, b"\0" * 8))
open(sys.argv[1], "w").write(f"{rows} {cols} {xpixel} {ypixel}\n")
"""


def main() -> int:
    if not sys.platform.startswith("linux") or "DISPLAY" not in os.environ and "WAYLAND_DISPLAY" not in os.environ:
        print("skipped: needs Linux and a display")
        return 77
    flickterm, schemas = os.path.abspath(sys.argv[1]), sys.argv[2]
    home = throwaway_folder(prefix="flickterm-images-")
    out = os.path.join(home, "size")
    env = dict(os.environ, GSETTINGS_BACKEND="keyfile", GSETTINGS_SCHEMA_DIR=schemas, SHELL="/bin/sh",
               XDG_CONFIG_HOME=os.path.join(home, "config"), XDG_CACHE_HOME=os.path.join(home, "cache"))
    app = f"io.github.mfat.flickterm.Images{os.getpid()}"
    subprocess.run([flickterm, f"--gapplication-app-id={app}", "-e", sys.executable, "-c",
                    PROBE, out],
                   env=env, cwd=home, timeout=30, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    failures = []

    def check(name: str, ok: bool) -> None:
        print(f"{'ok  ' if ok else 'FAIL'} {name}", flush=True)
        if not ok:
            failures.append(name)

    rows, cols, xpixel, ypixel = map(int, open(out).read().split())
    print(f"     rows {rows} cols {cols}, {xpixel}x{ypixel} px")
    check("the program sees the size in pixels", xpixel > 0 and ypixel > 0)
    check("whole cells: the pixels divide into the grid", xpixel % cols == 0 and ypixel % rows == 0)
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
