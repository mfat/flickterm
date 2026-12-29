#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""The terminal has the keyboard again after the menus, About,
Preferences and clicks on tabs: what is typed then reaches the program in it.

    focus.py path/to/flickterm path/to/compiled/schemas

Linux, on a display of its own (it types and clicks with xdotool): run it
through tests/run-headless.sh.
"""
from __future__ import annotations

import os
import shutil
import subprocess
import sys

sys.dont_write_bytecode = True
from throwaway import throwaway_folder   # noqa: E402
from waiting import Log, happens, wait_for, xdo   # noqa: E402

# Shows each line typed in the title.
PROGRAM = r'import sys; [print("\x1b]2;got " + line.strip() + "\a", end="", flush=True) for line in sys.stdin]'


def main() -> int:
    if not sys.platform.startswith("linux") or not shutil.which("xdotool") or "DISPLAY" not in os.environ:
        print("skipped: needs Linux, xdotool and an X display of its own")
        return 77
    if os.environ.get("WAYLAND_DISPLAY"):
        print("skipped: types with xdotool; run through tests/run-headless.sh")
        return 77
    failures = []

    home = throwaway_folder(prefix="flickterm-focus-")
    app = f"io.github.mfat.flickterm.Focus{os.getpid()}"
    says = Log(os.path.join(home, "log"))
    log = open(says.path, "w")
    proc = subprocess.Popen([os.path.abspath(sys.argv[1]), f"--gapplication-app-id={app}", "-e",
                             sys.executable, "-c", PROGRAM],
                            env=dict(os.environ, GSETTINGS_BACKEND="memory", G_MESSAGES_DEBUG="flickterm",
                                     GSETTINGS_SCHEMA_DIR=os.path.abspath(sys.argv[2])),
                            stdout=log, stderr=log)
    try:
        window = xdo("search", "--sync", "--onlyvisible", "--class", "flickterm").split()[0]
        xdo("windowfocus", "--sync", window)   # or the first keys are lost
        says.ready()
        place = dict(line.split("=") for line in xdo("getwindowgeometry", "--shell", window).splitlines())
        left, top, width = int(place["X"]), int(place["Y"]), int(place["WIDTH"])

        def typed(name: str, word: str) -> None:
            xdo("type", "--delay", "20", word)
            xdo("key", "Return")
            ok = happens(lambda: xdo("getwindowname", window) == f"got {word}")
            print(f"{'ok  ' if ok else 'FAIL'} {name}", flush=True)
            if not ok:
                failures.append(name)
                # From the terminal again, for the next one.
                xdo("mousemove", str(left + 100), str(top + 300), "click", "1")

        def activate(action: str) -> None:
            subprocess.run(["gdbus", "call", "--session", "--dest", app, "--object-path", "/" + app.replace(".", "/"),
                            "--method", "org.gtk.Actions.Activate", action, "[]", "{}"], capture_output=True, timeout=10)

        def menu() -> None:
            says.then("menu ready", lambda: xdo("mousemove", str(left + width - 143), str(top + 28), "click", "1"))

        def windows() -> list[str]:
            return xdo("search", "--onlyvisible", "--maxdepth", "1", "--name", "").split()

        def pick(item: str) -> None:
            """Click it in the open menu: Preferences, or About in Help."""
            if item == "preferences":
                xdo("mousemove", str(left + width - 250), str(top + 496), "click", "1")
                return
            before = windows()
            xdo("mousemove", str(left + width - 250), str(top + 528))   # opens the submenu
            wait_for(lambda: len(windows()) == len(before) + 1)
            submenu = next(w for w in windows() if w not in before)
            area = dict(line.split("=") for line in xdo("getwindowgeometry", "--shell", submenu).splitlines())
            # The second of its two items.
            xdo("mousemove", str(int(area["X"]) + int(area["WIDTH"]) // 2),
                str(int(area["Y"]) + int(area["HEIGHT"]) * 2 // 3), "click", "1")

        typed("at the start", "one")
        menu()
        # Beside the menu: closes it.
        says.then("menu closed", lambda: xdo("mousemove", str(left + 100), str(top + 300), "click", "1"))
        typed("after the menu", "two")
        shown = {"about": "dialog ready", "preferences": "preferences has the keyboard"}
        gone = {"about": "dialog closed", "preferences": "preferences closed"}
        for item, word in (("about", "three"), ("preferences", "four")):
            menu()
            says.then(shown[item], lambda: pick(item))
            says.then(gone[item], lambda: xdo("key", "Escape"))
            xdo("windowfocus", "--sync", window)   # as a window manager does
            typed(f"after {item} from the menu", word)
            says.then(shown[item], lambda: activate(item))
            says.then(gone[item], lambda: xdo("key", "Escape"))
            xdo("windowfocus", "--sync", window)
            typed(f"after {item} without the menu", word + "b")
        title = lambda: xdo("getwindowname", window)
        xdo("key", "ctrl+shift+t")
        wait_for(lambda: not title().startswith("got"))
        for name, word in (("after switching tabs", "five"), ("after a click on the tab shown", "six")):
            # Again if the tabs are still sliding in.
            wait_for(lambda: (xdo("mousemove", str(left + 190), str(top + 65), "click", "1"),
                              happens(lambda: title().startswith("got"), 1))[1])
            typed(name, word)
    finally:
        proc.terminate()
        try:
            proc.wait(10)
        except subprocess.TimeoutExpired:
            proc.kill()
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
