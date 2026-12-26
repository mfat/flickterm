#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Help > Share Diagnostic Info: what it shows after a crash and after being
killed, and that it says nothing of what was typed. Throwaway settings.

    diagnostics.py path/to/flickterm path/to/compiled/schemas

Linux, on a display of its own (it types with xdotool): run it through
tests/run-headless.sh.
"""
from __future__ import annotations

import os
import shutil
import signal
import subprocess
import sys

sys.dont_write_bytecode = True
from plugin_driver import Driver, can_run   # noqa: E402

SECRET = "xyzzy-secret"


def main() -> int:
    if not can_run():
        return 77
    if not shutil.which("xclip"):
        print("skipped: needs xclip")
        return 77
    failures = []

    def clipboard() -> str:
        return subprocess.run(["xclip", "-selection", "clipboard", "-o"], capture_output=True, text=True,
                              timeout=20).stdout

    # Each run its own process, with the same home: that is where the record is.
    state = None

    def run(name: str) -> Driver:
        nonlocal state
        driver = Driver(name, sys.argv[1], sys.argv[2], [])
        state = state or os.path.join(driver.home, "state")
        driver.env["XDG_STATE_HOME"] = state
        driver.env["HOME"] = os.path.join(driver.home, "a-home")
        os.makedirs(driver.env["HOME"])
        return driver

    record = lambda: open(os.path.join(state, "flickterm", "diagnostics.log")).read()   # noqa: E731

    # That build reports crashes itself.
    sanitized = subprocess.run(["grep", "-qa", "__asan_init", sys.argv[1]]).returncode == 0
    for name, number in (("diagnostics-crash", signal.SIGSEGV), ("diagnostics-kill", signal.SIGKILL)):
        if sanitized and number == signal.SIGSEGV:
            continue
        driver = run(name)
        with driver as d:
            d.focus()
            d.proc.send_signal(number)
            d.check(f"signal {number:d} ends it, as without the record", d.proc.wait(20) == -number)
        failures += driver.failures

    driver = run("diagnostics-report")
    with driver as d:
        d.focus()
        typed = os.path.join(d.home, "typed")
        d.xdo("type", "--delay", "15", f"echo {SECRET} > {typed}")
        d.xdo("key", "Return")
        d.check("a command ran", d.wait_for(lambda: os.path.exists(typed)))
        d.gsettings("set", "scrollback-lines", "4321")
        d.palette("share diagnostic")
        d.check("the dialog opens", d.wait_for("diagnostics ready"))
        # Copy has the keyboard. The clipboard is empty until it is pressed.
        d.check("nothing is copied by itself", "Version:" not in clipboard())
        d.xdo("key", "space")
        d.check("Copy copies it", d.wait_for(lambda: "## Events" in clipboard()))
        report = clipboard()
        if "FLICKTERM_SHOW_REPORT" in os.environ:
            print(report)
        for text in ("Version: ", "GTK: ", "scrollback-lines: 4321", "Monitor: 1280x800", "## Terminals", "Shell: sh"):
            d.check(f"it has “{text}”", text in report)
        if not sanitized:
            d.check("the crash, and where", "crashed: signal 11\n" in report and "flickterm(+0x" in report)
        d.check("the run that was killed", report.count("ended without closing") == 1)
        d.check("no command", SECRET not in report and "echo" not in report)
        d.check("no home folder", d.env["HOME"] not in report)
        d.check("it fits in a GitHub issue", len(report) < 60000)
        # The first Escape can be for the "Copied" note.
        escape = lambda: d.xdo("key", "Escape")   # noqa: E731
        d.check("Escape closes it", d.says.then("diagnostics gone", escape, 2) or d.says.then("diagnostics gone", escape))
        d.says.input_done()
        d.xdo("type", "--delay", "15", "exit")
        d.xdo("key", "Return")
        d.check("the last terminal ends it", d.proc.wait(20) == 0)
        d.check("and that is on record", record().rstrip().endswith(f" {d.proc.pid} closed"))
    failures += driver.failures
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
