#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Plugins: one of flickterm's Python examples (Run Everywhere) and a C test plugin (Hello)
load from the user's plugin folder when turned on, add their panels in
every window, and take them back when turned off. Throwaway settings.

    plugins.py path/to/flickterm path/to/compiled/schemas examples/plugins/everywhere path/to/hello-plugin-dir

One that is turned on but no longer there (Files, removed) does no harm.
"""
from __future__ import annotations

import os
import shutil
import subprocess
import sys
import time

sys.dont_write_bytecode = True
from throwaway import throwaway_folder   # noqa: E402


def main() -> int:
    if not sys.platform.startswith("linux"):
        print("skipped: Linux only")
        return 77
    flickterm, schemas, python_plugin, hello_dir = (os.path.abspath(a) for a in sys.argv[1:5])
    home = throwaway_folder(prefix="flickterm-plugins-")
    plugins = os.path.join(home, "data", "flickterm", "plugins")
    shutil.copytree(python_plugin, os.path.join(plugins, "everywhere"))
    os.makedirs(os.path.join(plugins, "hello"))
    for name in ("hello.plugin", "libhello.so"):
        shutil.copy(os.path.join(hello_dir, name), os.path.join(plugins, "hello"))
    env = dict(os.environ, GSETTINGS_BACKEND="keyfile", GSETTINGS_SCHEMA_DIR=schemas, SHELL="/bin/sh",
               XDG_CONFIG_HOME=os.path.join(home, "config"), XDG_CACHE_HOME=os.path.join(home, "cache"),
               XDG_DATA_HOME=os.path.join(home, "data"), XDG_STATE_HOME=os.path.join(home, "state"), G_MESSAGES_DEBUG="flickterm")
    app = f"io.github.mfat.flickterm.Plugins{os.getpid()}"
    log_path = os.path.join(home, "log")
    failures = []

    def check(name: str, ok: bool) -> None:
        print(f"{'ok  ' if ok else 'FAIL'} {name}", flush=True)
        if not ok:
            failures.append(name)

    def gsettings(*args: str) -> None:
        subprocess.run(["gsettings", "set", "io.github.mfat.flickterm", *args], env=env, check=True)

    def log() -> str:
        with open(log_path, errors="replace") as f:
            return f.read()

    def wait_for(text: str, times: int) -> None:
        """Until the log has it that often (or the checks below say not)."""
        deadline = time.monotonic() + 20
        while log().count(text) < times and time.monotonic() < deadline:
            time.sleep(0.1)

    gsettings("enabled-plugins", "['files', 'everywhere', 'hello']")
    with open(log_path, "w") as out:
        proc = subprocess.Popen([flickterm, f"--gapplication-app-id={app}", "-e", "sh", "-c", "sleep 60"],
                                env=env, cwd=home, stdout=out, stderr=subprocess.STDOUT)
    try:
        wait_for("panel added", 2)
        text = log()
        check("the Python plugin loads", "plugin everywhere: loaded in a window" in text)
        check("and adds its panel", "panel added: Run Everywhere" in text)
        check("the C plugin loads", "plugin hello: loaded in a window" in text)
        check("and adds its bottom panel", "panel added: Hello" in text)
        # A second window gets them too.
        # (A forwarded launch waits for its command: not waited for here.)
        second = subprocess.Popen([flickterm, f"--gapplication-app-id={app}", "-e", "sh", "-c", "sleep 60"],
                                  env=env, cwd=home, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        wait_for("panel added", 4)
        check("a new window gets the panels too", log().count("panel added: Run Everywhere") == 2)
        # Turned off while running (keyfile settings: flickterm sees the change).
        gsettings("enabled-plugins", "[]")
        wait_for("panel removed", 4)
        text = log()
        check("turning them off unloads them", text.count("unloaded from a window") == 4)
        check("and takes the panels back", text.count("panel removed") == 4)
        check("flickterm is still running", proc.poll() is None)
        check("no critical warnings", not any(
            word in text for word in ("CRITICAL", "Traceback", "libpeas-WARNING")))
    finally:
        subprocess.run(["pkill", "-P", str(proc.pid)])
        try:
            proc.wait(10)
        except subprocess.TimeoutExpired:
            proc.kill()
        if failures or sys.exc_info()[0] is not None:
            print(log())
    if 'second' in locals():
        second.kill()
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
