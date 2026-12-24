#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""The example plugins (examples/plugins and plugins) do what they say,
together. Throwaway settings.

    plugin_examples.py path/to/flickterm path/to/compiled/schemas path/to/source

Linux, on a display of its own (it types with xdotool): run it through
tests/run-headless.sh.
"""
from __future__ import annotations

import glob
import os
import subprocess
import sys

sys.dont_write_bytecode = True
from plugin_driver import Driver, can_run   # noqa: E402


def main() -> int:
    if not can_run():
        return 77
    source = os.path.abspath(sys.argv[3])
    names = ["notes", "everywhere", "sessionlog", "files", "snippets", "broadcast", "folders"]
    driver = Driver("plugin-examples", sys.argv[1], sys.argv[2], names)
    for name in names[:3]:
        driver.add_plugin(os.path.join(source, "examples", "plugins", name))
    for name in names[3:]:
        driver.add_plugin(os.path.join(source, "plugins", name))
    marks = lambda: len(glob.glob(os.path.join(driver.home, "mark-*")))   # noqa: E731
    logs = lambda: [open(path, "rb").read() for path in   # noqa: E731
                    glob.glob(os.path.join(driver.home, "data", "flickterm", "logs", "*.log"))]
    with driver as d:
        d.check("they load", d.wait_for(lambda: d.log().count("loaded in a window") == len(names)))
        d.focus()
        shells = lambda: len(subprocess.run(["pgrep", "-P", str(d.proc.pid)], capture_output=True,   # noqa: E731
                                            text=True).stdout.split())
        d.xdo("key", "ctrl+shift+t")
        d.check("a second terminal opens", d.wait_for(lambda: shells() == 2))
        d.palette("command everywhere")
        d.wait_for("plugin action: plugin.everywhere.focus")
        d.xdo("type", "--delay", "15", "touch mark-$$; echo logged-$((40 + 2))")
        d.xdo("key", "Return")
        d.check("a command runs in every terminal", d.wait_for(lambda: marks() == 2))
        d.check("the logs have each one's output",
                d.wait_for(lambda: sum(b"logged-42" in text for text in logs()) == 2))
        d.palette("broadcast command")
        d.check("broadcast opens", d.wait_for("plugin action: plugin.broadcast.show"))
        d.xdo("type", "--delay", "15", "touch sent-$$")
        d.xdo("key", "Return")
        d.check("broadcast reaches both terminals", d.wait_for(
            lambda: len(glob.glob(os.path.join(d.home, "sent-*"))) == 2))
        d.xdo("key", "Escape")
        d.xdo("key", "ctrl+alt+n")
        d.check("the notes open", d.wait_for("plugin tab added: Notes"))
        d.xdo("type", "--delay", "15", "touch mark-notes")
        d.xdo("key", "ctrl+Return")
        # The keys can be late on a busy machine: the terminal has shown it.
        d.check("a line is sent from the notes", d.wait_for(lambda: any(b"mark-notes" in text for text in logs())))
        d.gsettings("set", "enabled-plugins", "[]")
        d.check("they unload", d.wait_for(lambda: d.log().count("unloaded from a window") == len(names)))
        d.check("and take their tab along", d.wait_for("plugin tab removed"))
        notes = os.path.join(d.home, "config", "flickterm", "plugins", "notes", "notes.txt")
        d.check("the notes are kept", d.wait_for(lambda: os.path.exists(notes)) and open(notes).read() == "touch mark-notes")
        d.xdo("key", "Return")
        d.check("and one was sent to the terminal", d.wait_for(lambda: os.path.exists(os.path.join(d.home, "mark-notes"))))
        d.check("no errors", "Traceback" not in d.log())
    return 1 if driver.failures else 0


if __name__ == "__main__":
    sys.exit(main())
