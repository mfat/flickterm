#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Session restore: windows, tabs, splits and directories come back after
Quit. Settings, state and the shells' directory are throwaway.

    session.py path/to/flickterm path/to/compiled/schemas

Linux (counts shells in /proc).
"""
from __future__ import annotations

import os
import subprocess
import sys
import time

sys.dont_write_bytecode = True
from throwaway import throwaway_folder   # noqa: E402


def children(pid: int) -> list[int]:
    found = []
    for entry in os.listdir("/proc"):
        if entry.isdigit():
            try:
                with open(f"/proc/{entry}/stat") as handle:
                    if int(handle.read().rsplit(")", 1)[1].split()[1]) == pid:
                        found.append(int(entry))
            except OSError:
                pass
    return found


def wait_for(predicate, seconds=10.0) -> bool:
    deadline = time.monotonic() + seconds
    while time.monotonic() < deadline:
        if predicate():
            return True
        time.sleep(0.1)
    return predicate()


def main() -> int:
    if not sys.platform.startswith("linux"):
        print("skipped: Linux only")
        return 77
    flickterm, schemas = os.path.abspath(sys.argv[1]), sys.argv[2]
    app = f"io.github.mfat.flickterm.Session{os.getpid()}"
    base = "/" + app.replace(".", "/")
    home = throwaway_folder(prefix="flickterm-session-")
    work = os.path.join(home, "work dir")   # a space, for the file's quoting
    os.makedirs(work)
    env = dict(os.environ, GSETTINGS_BACKEND="keyfile", GSETTINGS_SCHEMA_DIR=schemas, SHELL="/bin/sh",
               XDG_CONFIG_HOME=os.path.join(home, "config"), XDG_STATE_HOME=os.path.join(home, "state"),
               XDG_CACHE_HOME=os.path.join(home, "cache"))
    session = os.path.join(home, "state", "flickterm", "session.gvariant")
    failures = []

    def check(name: str, ok: bool) -> None:
        print(f"{'ok  ' if ok else 'FAIL'} {name}", flush=True)
        if not ok:
            failures.append(name)

    def call(path: str, method: str, *args: str) -> None:
        subprocess.run(["gdbus", "call", "--session", "--dest", app, "--object-path", path,
                        "--method", method, *args], capture_output=True, timeout=10)

    def shells_in(pid: int, directory: str) -> int:
        return sum(1 for p in children(pid) if os.path.realpath(f"/proc/{p}/cwd") == os.path.realpath(directory))

    subprocess.run(["gsettings", "set", "io.github.mfat.flickterm", "restore-session", "true"], env=env, check=True)
    first = subprocess.Popen([flickterm, f"--gapplication-app-id={app}"], env=env, cwd=work,
                             stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    second = None
    try:
        check("first start: one shell, in the directory it was started from",
              wait_for(lambda: shells_in(first.pid, work) == 1))
        call(base + "/window/1", "org.gtk.Actions.Activate", "split-right", "[]", "{}")
        call(base + "/window/1", "org.gtk.Actions.Activate", "new-tab", "[]", "{}")
        check("a split and a new tab, all in that directory", wait_for(lambda: shells_in(first.pid, work) == 3))
        call(base, "org.freedesktop.Application.ActivateAction", "quit", "[]", "{}")
        check("Quit ends the instance", wait_for(lambda: first.poll() is not None))
        check("and saves the session",
              os.path.exists(session) and "work dir" in open(session).read() and "horizontal" in open(session).read())

        second = subprocess.Popen([flickterm, f"--gapplication-app-id={app}"], env=env, cwd=home,
                                  stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        check("the next start restores the three terminals in their directory (not where it started)",
              wait_for(lambda: shells_in(second.pid, work) == 3))
        call(base, "org.freedesktop.Application.ActivateAction", "quit", "[]", "{}")
        check("and quits again", wait_for(lambda: second.poll() is not None))
    finally:
        for process in (first, second):
            if process is not None and process.poll() is None:
                for pid in children(process.pid):
                    os.kill(pid, 9)
                process.kill()
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
