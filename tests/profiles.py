#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Profiles: --profile, a new tab with a profile, the default profile, and
a split keeping the profile but not its command. Throwaway settings.

    profiles.py path/to/flickterm path/to/compiled/schemas

Linux (reads /proc).
"""
from __future__ import annotations

import os
import subprocess
import sys

sys.dont_write_bytecode = True
from throwaway import throwaway_folder   # noqa: E402
from waiting import Log, happens, wait_for   # noqa: E402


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


def main() -> int:
    if not sys.platform.startswith("linux"):
        print("skipped: Linux only")
        return 77
    flickterm, schemas = os.path.abspath(sys.argv[1]), sys.argv[2]
    home = throwaway_folder(prefix="flickterm-profiles-")
    project = os.path.join(home, "project")
    os.makedirs(project)
    marker = os.path.join(home, "ran-in")
    env = dict(os.environ, GSETTINGS_BACKEND="keyfile", GSETTINGS_SCHEMA_DIR=schemas, SHELL="/bin/sh",
               XDG_CONFIG_HOME=os.path.join(home, "config"), XDG_CACHE_HOME=os.path.join(home, "cache"),
               XDG_STATE_HOME=os.path.join(home, "state"), G_MESSAGES_DEBUG="flickterm")
    log = Log(os.path.join(home, "log"))
    out = open(log.path, "w")
    failures = []

    def check(name: str, ok: bool) -> None:
        print(f"{'ok  ' if ok else 'FAIL'} {name}", flush=True)
        if not ok:
            failures.append(name)

    command = f"sh -c 'pwd >> {marker}; exec sleep 60'"
    profiles = ("[{'id': <'p1'>, 'name': <'Work'>, 'command': <\"" + command.replace("'", "\\'")
                + "\">, 'directory': <'" + project + "'>, 'font': <''>, 'theme-light': <'Dracula'>, 'theme-dark': <''>}]")
    subprocess.run(["gsettings", "set", "io.github.mfat.flickterm", "profiles", profiles], env=env, check=True)

    def launch(app: str, *args: str) -> subprocess.Popen:
        return subprocess.Popen([flickterm, f"--gapplication-app-id={app}", *args], env=env, cwd=home,
                                stdout=out, stderr=out)

    def runs(count: int) -> bool:
        return os.path.exists(marker) and open(marker).read().splitlines().count(project) >= count

    def action(app: str, name: str, parameter: str = "[]") -> None:
        subprocess.run(["gdbus", "call", "--session", "--dest", app, "--object-path",
                        "/" + app.replace(".", "/") + "/window/1", "--method", "org.gtk.Actions.Activate",
                        name, parameter, "{}"], capture_output=True, timeout=10)

    processes = []
    try:
        app = f"io.github.mfat.flickterm.Prof{os.getpid()}"
        processes.append(launch(app, "--profile", "Work"))
        check("--profile NAME runs the profile's command in its directory", happens(lambda: runs(1)))
        action(app, "new-tab-profile", "[<'p1'>]")
        check("a new tab with the profile does too", happens(lambda: runs(2)))
        before = len(children(processes[0].pid))
        action(app, "split-right")
        check("a split keeps the profile but starts the shell, not the profile's command",
              happens(lambda: len(children(processes[0].pid)) == before + 1) and not runs(3))

        # Two profiles for the user's shell, one with the login switch on.
        def shells(profile: str) -> list[str]:
            known = set(children(processes[0].pid))
            action(app, "new-tab-profile", f"[<'{profile}'>]")
            new = lambda: [p for p in children(processes[0].pid) if p not in known]
            args = lambda p: open(f"/proc/{p}/cmdline").read().split("\0")[:-1]
            wait_for(lambda: any(args(p)[:1] == ["/bin/sh"] for p in new()))
            return [args(p) for p in new()]

        more = profiles[:-1] + (", {'id': <'plain'>, 'name': <'Plain'>}"
                                ", {'id': <'login'>, 'name': <'Login'>, 'login-shell': <true>}]")
        log.then("setting changed: profiles\n", lambda: subprocess.run(
            ["gsettings", "set", "io.github.mfat.flickterm", "profiles", more], env=env, check=True))
        got = shells("plain")
        check(f"a profile's shell is not a login shell by default {got}", got == [["/bin/sh"]])
        got = shells("login")
        check(f"and is one with the switch on {got}", got == [["/bin/sh", "-l"]])

        subprocess.run(["gsettings", "set", "io.github.mfat.flickterm", "default-profile", "p1"], env=env, check=True)
        app2 = f"io.github.mfat.flickterm.Prof2{os.getpid()}"
        processes.append(launch(app2))
        check("the default profile applies to a plain start", happens(lambda: runs(3)))
    finally:
        for process in processes:
            for pid in children(process.pid):
                os.kill(pid, 9)
            try:
                process.wait(10)
            except subprocess.TimeoutExpired:
                process.kill()
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
