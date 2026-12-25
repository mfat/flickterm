#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""The File Browser plugin (plugins/filemanager): in a tab, beside and under
the terminal, from inside flickterm (plugin-py/fmprobe says what is tried).
Throwaway settings.

    file_manager.py path/to/flickterm path/to/compiled/schemas path/to/source

Linux, on a display of its own: run it through tests/run-headless.sh. With
FILE_MANAGER_SHOTS set to a folder, it leaves pictures there.
"""
from __future__ import annotations

import os
import subprocess
import sys

sys.dont_write_bytecode = True
from plugin_driver import Driver, can_run   # noqa: E402


def make(name: str) -> tuple[Driver, str]:
    flickterm, schemas, source = sys.argv[1:4]
    driver = Driver(name, flickterm, schemas, ["filemanager", "fmprobe"])
    folder = os.path.join(driver.home, "probe dir")
    os.makedirs(os.path.join(folder, "a folder"))
    with open(os.path.join(folder, "inside.txt"), "w") as file:
        file.write("hello\n")
    open(os.path.join(folder, "it's here.txt"), "w").close()
    driver.env.update(PROBE_DIR=folder, HOME=driver.home, PWD=folder,
                      XDG_STATE_HOME=os.path.join(driver.home, "state"))
    driver.add_plugin(os.path.join(source, "plugins", "filemanager"))
    driver.add_plugin(os.path.join(source, "tests", "plugin-py", "fmprobe"))
    home, driver.home = driver.home, folder   # it starts there
    return driver, home


def session(how: str) -> list[str]:
    """Closed with file managers open. The next start restores the terminal
    alone: not half a split."""
    driver, home = make(f"file-manager-{how}")
    driver.env["PROBE_QUIT"] = how
    driver.gsettings("set", "restore-session", "true")
    saved = os.path.join(home, "state", "flickterm", "session.gvariant")
    with driver as d:
        d.probe()
        d.wait_for(lambda: d.proc.poll() is not None)
        d.check("it quits", d.proc.poll() == 0)
        with open(saved, "rb") as file:
            data = file.read()
        d.check("the terminal is saved, without a split", b"probe dir" in data and b"orientation" not in data)
    return driver.failures


def main() -> int:
    if not can_run():
        return 77
    failures = session("quit") + session("busy")
    driver, home = make("file-manager")
    with driver as d:
        shots = os.environ.get("FILE_MANAGER_SHOTS")
        for name in ("beside", "under"):
            d.wait_for(f"probe shown {name}\n", 40)
            if shots:
                subprocess.run(["import", "-window", "root", os.path.join(shots, f"{name}.png")])
            open(os.path.join(home, f"seen-{name}"), "w").close()
        d.probe()
        d.gsettings("set", "enabled-plugins", "['fmprobe']")
        d.check("turning it off closes what is open", d.wait_for("plugin split removed")
                and d.wait_for("plugin filemanager: unloaded from a window\n"))
        d.check("flickterm is still running", d.proc.poll() is None and "Traceback" not in d.log())
    return 1 if driver.failures or failures else 0


if __name__ == "__main__":
    sys.exit(main())
