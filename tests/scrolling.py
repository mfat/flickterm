#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""The mouse wheel scrolls as many lines as set, also when that changes while
flickterm runs, and the touchpad's speed is a setting apart; both are in
Preferences. (There is no touchpad here to scroll with.) Throwaway settings.

    scrolling.py path/to/flickterm path/to/compiled/schemas

Linux, on a display of its own (it types with xdotool): run it through
tests/run-headless.sh.
"""
from __future__ import annotations

import os
import sys

sys.dont_write_bytecode = True
from plugin_driver import Driver, can_run   # noqa: E402

# A program that takes the mouse gets one report for each line scrolled.
READER = r"""import os, sys, tty
tty.setraw(0)
sys.stdout.write("\x1b[?1000h\x1b[?1006h\x1b[c")   # and asks what the terminal is: it answers once it has read this
sys.stdout.flush()
while True:
    data = os.read(0, 4096)
    open(sys.argv[1], "ab").write(data)
"""


def main() -> int:
    if not can_run():
        return 77
    driver = Driver("scrolling", sys.argv[1], sys.argv[2], [])
    out, reader = os.path.join(driver.home, "mouse"), os.path.join(driver.home, "reader.py")
    with open(reader, "w") as f:
        f.write(READER)
    steps = lambda: open(out, "rb").read().count(b"\x1b[<64;") if os.path.exists(out) else 0   # noqa: E731
    driver.gsettings("set", "wheel-scroll-lines", "7")
    with driver as d:
        d.focus()
        d.xdo("type", "--delay", "15", f"{sys.executable} {reader} {out}")
        d.xdo("key", "Return")
        d.wait_for(lambda: os.path.exists(out) and b"\x1b[?" in open(out, "rb").read())
        d.xdo("mousemove", "300", "300")
        d.xdo("click", "4")
        d.check("a step of the wheel is as many lines as set", d.wait_for(lambda: steps() == 7))
        for key, value in (("wheel-scroll-lines", "2"), ("touchpad-scroll-speed", "300")):
            d.says.then(f"setting changed: {key}\n", lambda: d.gsettings("set", key, value))
        d.xdo("click", "4")
        d.says.input_done()
        d.check("a change applies at once, and the touchpad's speed is apart", d.wait_for(lambda: steps() >= 9)
                and steps() == 9)
        d.preferences()
        d.check("the wheel is in Preferences", d.setting("wheel", "Lines per Mouse Wheel Step"))
        d.xdo("key", "Up")
        d.check("and changes there", d.wait_for(lambda: d.gsettings("get", "wheel-scroll-lines").split()[-1] == "3"))
        d.check("so is the touchpad", d.setting("touchpad", "Touchpad Speed (%)"))
        d.xdo("key", "Up")
        d.check("and changes there", d.wait_for(lambda: d.gsettings("get", "touchpad-scroll-speed").split()[-1] == "310"))
    return 1 if driver.failures else 0


if __name__ == "__main__":
    sys.exit(main())
