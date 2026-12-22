#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""The plugin API, used by a Python plugin from inside flickterm
(plugin-py/probe says what it tries), each addin unloaded exactly once, and
a plugin that fails to load (plugin-py/broken) in Preferences. Throwaway
settings.

    plugin_api.py path/to/flickterm path/to/compiled/schemas path/to/plugin-py

Linux, on a display of its own (it types with xdotool): run it through
tests/run-headless.sh.
"""
from __future__ import annotations

import os
import shutil
import subprocess
import sys
import tempfile
import time


def main() -> int:
    if not sys.platform.startswith("linux") or not shutil.which("xdotool") or "DISPLAY" not in os.environ \
            or os.environ.get("WAYLAND_DISPLAY"):
        print("skipped: needs Linux, xdotool and an X display of its own")
        return 77
    flickterm, schemas, plugins = (os.path.abspath(a) for a in sys.argv[1:4])
    home = tempfile.mkdtemp(prefix="flickterm-plugin-api-")
    probe_dir = os.path.join(home, "probe dir")
    os.mkdir(probe_dir)
    shutil.copytree(plugins, os.path.join(home, "data", "flickterm", "plugins"))
    env = dict(os.environ, GSETTINGS_BACKEND="keyfile", GSETTINGS_SCHEMA_DIR=schemas, SHELL="/bin/sh",
               XDG_CONFIG_HOME=os.path.join(home, "config"), XDG_CACHE_HOME=os.path.join(home, "cache"),
               XDG_DATA_HOME=os.path.join(home, "data"), G_MESSAGES_DEBUG="flickterm", PROBE_DIR=probe_dir)
    log_path = os.path.join(home, "log")
    failures = []

    def check(name: str, ok: bool) -> None:
        print(f"{'ok  ' if ok else 'FAIL'} {name}", flush=True)
        if not ok:
            failures.append(name)

    def gsettings(*args: str) -> str:
        return subprocess.run(["gsettings", args[0], "io.github.mfat.flickterm", *args[1:]], env=env, check=True,
                              capture_output=True, text=True).stdout

    def log() -> str:
        with open(log_path, errors="replace") as f:
            return f.read()

    def wait_for(predicate, seconds=10.0) -> bool:
        deadline = time.monotonic() + seconds
        while time.monotonic() < deadline:
            if predicate():
                return True
            time.sleep(0.1)
        return predicate()

    def xdo(*args: str) -> None:
        subprocess.run(["xdotool", *args], stdout=subprocess.DEVNULL, timeout=20)

    gsettings("set", "enabled-plugins", "['probe']")
    with open(log_path, "w") as out:
        proc = subprocess.Popen([flickterm, f"--gapplication-app-id=io.github.mfat.flickterm.Api{os.getpid()}"],
                                env=env, cwd=home, stdout=out, stderr=subprocess.STDOUT)
    try:
        check("the probe gets to its end", wait_for(lambda: "probe done" in log() or proc.poll() is not None, 60)
              and proc.poll() is None)
        for line in log().splitlines():
            if line.startswith(("probe ok: ", "probe FAIL: ")):
                check(line.split(": ", 1)[1], line.startswith("probe ok"))

        xdo("search", "--sync", "--onlyvisible", "--class", "flickterm", "windowfocus", "--sync")
        time.sleep(0.5)
        xdo("key", "ctrl+comma")
        wait_for(lambda: "preferences page: " in log())
        time.sleep(1)
        xdo("key", "ctrl+f")
        time.sleep(0.3)
        xdo("type", "--delay", "20", "broken")
        time.sleep(0.6)
        xdo("key", "Return")
        check("a plugin's name is shown as it is", wait_for(lambda: "preferences setting: Broken & Sons" in log()))
        time.sleep(0.5)
        # Twice: only a switch that went back to off turns it on again.
        for times in (1, 2):
            xdo("key", "space")
            check(f"a plugin that fails is reported ({times})",
                  wait_for(lambda: log().count("plugin broken: could not be turned on") == times))
        check("and is not kept as turned on", "broken" not in gsettings("get", "enabled-plugins"))

        gsettings("set", "enabled-plugins", "[]")
        check("turning a plugin off unloads it", wait_for(lambda: "probe unload 1" in log()))
        time.sleep(0.5)
        check("each window's addin once", log().count("probe unload 1") == log().count("probe unload 2") == 1)
        check("flickterm is still running", proc.poll() is None)
        text = log().replace("broken on purpose", "")
        check("no critical warnings", "CRITICAL" not in text and text.count("Traceback") <= 1)
    finally:
        subprocess.run(["pkill", "-P", str(proc.pid)])
        try:
            proc.wait(10)
        except subprocess.TimeoutExpired:
            proc.kill()
        if failures or sys.exc_info()[0] is not None:
            print(log())
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
