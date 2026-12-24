#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Tabs, splits and the close confirmation, driven through the window's
actions on D-Bus (org.gtk.Actions), checked by counting the shells that
run under flickterm.

    layout.py path/to/flickterm

Linux only: it reads /proc and needs a D-Bus session bus and gdbus.
"""
from __future__ import annotations

import os
import shutil
import signal
import subprocess
import sys
import tempfile
import time

APP = f"io.github.mfat.flickterm.Layout{os.getpid()}"
OBJECT = "/" + APP.replace(".", "/") + "/window/1"


def children(pid: int) -> list[int]:
    found = []
    for entry in os.listdir("/proc"):
        if entry.isdigit():
            try:
                with open(f"/proc/{entry}/stat") as handle:
                    fields = handle.read().rsplit(")", 1)[1].split()
            except OSError:
                continue
            if int(fields[1]) == pid:
                found.append(int(entry))
    return found


def wait_for(predicate, seconds=10.0) -> bool:
    deadline = time.monotonic() + seconds
    while time.monotonic() < deadline:
        if predicate():
            return True
        time.sleep(0.1)
    return predicate()


def action(name: str, parameter: str = "[]") -> bool:
    result = subprocess.run(
        ["gdbus", "call", "--session", "--dest", APP, "--object-path", OBJECT,
         "--method", "org.gtk.Actions.Activate", name, parameter, "{}"],
        capture_output=True, text=True, timeout=10)
    if result.returncode != 0:
        print(f"     gdbus {name}: {result.stderr.strip()}")
    return result.returncode == 0


def main() -> int:
    if not sys.platform.startswith("linux") or shutil.which("gdbus") is None:
        print("skipped: needs Linux and gdbus")
        return 77
    flickterm = sys.argv[1]
    env = dict(os.environ, SHELL="/bin/sh", G_MESSAGES_DEBUG="flickterm")
    log = tempfile.NamedTemporaryFile(mode="w+", prefix="flickterm-layout-", suffix=".log")
    # The first pane runs a job in the foreground (an interactive sh with
    # job control), so closing it must ask first. It prints a word to find.
    app = subprocess.Popen([flickterm, f"--gapplication-app-id={APP}", "-e",
                            "/bin/sh", "-i", "-c", "echo needle-4711; sleep 120"], env=env, stdout=log, stderr=log)
    failures = []

    def check(name: str, ok: bool) -> None:
        print(f"{'ok  ' if ok else 'FAIL'} {name}", flush=True)
        if not ok:
            failures.append(name)

    def shells(n: int) -> bool:
        return wait_for(lambda: len(children(app.pid)) == n)

    try:
        check("window starts with one terminal", shells(1) and wait_for(lambda: action("zoom-reset")))
        # Read through a file of our own: seeking flickterm's would move
        # where it writes (one shared file position).
        def logged() -> str:
            with open(log.name) as handle:
                return handle.read()

        def found(text: str) -> bool:
            return f'find: "{text}" found' in logged()

        def not_found(text: str) -> bool:
            return f'find: "{text}" not found' in logged()

        # (GLib writes debug messages to standard output.)
        check("find finds text in the terminal",
              action("find-text", "[<'needle-4711'>]") and wait_for(lambda: found("needle-4711")))
        check("find reports text that is not there",
              action("find-text", "[<'no-such-text'>]") and wait_for(lambda: not_found("no-such-text")))
        check("a regular-expression-looking pattern is found as text by default",
              action("find-text", "[<'needle-47.1'>]") and wait_for(lambda: not_found("needle-47.1")))
        action("find-text", "[<''>]")
        check("split right adds a terminal", action("split-right") and shells(2))
        check("split down adds a terminal", action("split-down") and shells(3))
        for name, parameter in [("focus", "[<'left'>]"), ("focus", "[<'up'>]"), ("resize", "[<'right'>]"),
                                ("zoom-pane", "[]"), ("zoom-pane", "[]"), ("equalize", "[]")]:
            action(name, parameter)
        check("focus, resize, zoom and equalize leave every terminal running",
              app.poll() is None and shells(3))
        def window_exists(n: int) -> bool:
            return subprocess.run(
                ["gdbus", "introspect", "--session", "--dest", APP,
                 "--object-path", OBJECT.rsplit("/", 1)[0] + f"/{n}"],
                capture_output=True, timeout=10).returncode == 0

        # Move an idle one (right, bottom); the busy first terminal stays.
        action("focus", "[<'right'>]")
        action("focus", "[<'down'>]")
        check("moving a terminal to a new tab keeps it running",
              action("move-pane-to-tab") and shells(3) and app.poll() is None)
        check("moving a terminal to a new window opens one, terminal still running",
              action("split-right") and shells(4) and action("move-pane-to-window")
              and wait_for(lambda: window_exists(2)) and shells(4))
        # Back to the layout the rest expects: tab 1 = first terminal split
        # right, the right side split down. Tab 2 (moved) closes with its shell.
        check("new tab adds a terminal", action("new-tab") and shells(5))
        check("closing an idle terminal closes it without asking", action("close-pane") and shells(4))
        check("tab switching works", action("select-tab", "[<1>]") and action("next-tab") and shells(4))

        # Back in tab 1: focus the first terminal (left, top) and close it.
        action("select-tab", "[<1>]")
        action("focus", "[<'left'>]")
        action("focus", "[<'up'>]")
        action("close-pane")
        check("closing a terminal with a job running asks first (it stays open)",
              wait_for(lambda: "close: asking" in logged()) and len(children(app.pid)) == 4)

        # Ending the shells' programs empties the tabs and closes the window.
        for pid in children(app.pid):
            os.kill(pid, signal.SIGKILL)
        try:
            status = app.wait(15)
        except subprocess.TimeoutExpired:
            status = None
        check("the window closes when its last terminal ends", status is not None)
        check("the launch gets its command's status (killed: 128 + 9)", status == 128 + 9)
    finally:
        if app.poll() is None:
            for pid in children(app.pid):
                os.kill(pid, signal.SIGKILL)
            app.kill()
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
