#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Background mode: --background, the run-in-background setting, the login
item, Quit, and how fast a window opens in a running instance.

    background.py path/to/flickterm path/to/compiled/schemas

Linux (XDG autostart). Settings live in a throwaway keyfile and the login
item in a throwaway config directory: the user's are never touched.
"""
from __future__ import annotations

import os
import re
import subprocess
import sys
import tempfile
import time

APP = f"io.github.mfat.flickterm.Bg{os.getpid()}"
SCHEMA = "io.github.mfat.flickterm"


def main() -> int:
    if not sys.platform.startswith("linux"):
        print("skipped: Linux only")
        return 77
    flickterm, schemas = sys.argv[1], sys.argv[2]
    home = tempfile.mkdtemp(prefix="flickterm-bg-")
    env = dict(os.environ, GSETTINGS_BACKEND="keyfile", GSETTINGS_SCHEMA_DIR=schemas,
               XDG_CONFIG_HOME=os.path.join(home, "config"), FLICKTERM_STARTUP_TIME="1")
    autostart = os.path.join(home, "config", "autostart", APP + ".desktop")
    failures = []

    def check(name: str, ok: bool) -> None:
        print(f"{'ok  ' if ok else 'FAIL'} {name}", flush=True)
        if not ok:
            failures.append(name)

    def gsettings(*args: str) -> None:
        subprocess.run(["gsettings", *args], env=env, check=True)

    def launch(*args: str, **kwargs) -> subprocess.CompletedProcess:
        return subprocess.run([flickterm, f"--gapplication-app-id={APP}", *args], env=env,
                              capture_output=True, text=True, timeout=60, **kwargs)

    def wait_for(predicate, seconds=10.0) -> bool:
        deadline = time.monotonic() + seconds
        while time.monotonic() < deadline:
            if predicate():
                return True
            time.sleep(0.1)
        return predicate()

    instance = subprocess.Popen([flickterm, f"--gapplication-app-id={APP}", "--background"], env=env,
                                stderr=subprocess.PIPE, text=True)
    try:
        time.sleep(2)
        check("--background starts an instance without a window and keeps it running", instance.poll() is None)

        times = []
        for _ in range(3):
            result = launch("-e", "sh", "-c", "exit 3")
            times.append(result.returncode == 3)
        check("windows open in the background instance and report their commands' status", all(times))
        check("the background instance outlives its windows", instance.poll() is None)

        gsettings("set", SCHEMA, "run-in-background", "true")
        check("turning the setting on writes the login item",
              wait_for(lambda: os.path.exists(autostart)) and "--background" in open(autostart).read())
        gsettings("set", SCHEMA, "run-in-background", "false")
        check("turning it off removes the login item", wait_for(lambda: not os.path.exists(autostart)))
        check("and the instance, holding no window, leaves", wait_for(lambda: instance.poll() is not None))

        # With the setting on, a normal launch stays resident; Quit still quits.
        gsettings("set", SCHEMA, "run-in-background", "true")
        instance = subprocess.Popen([flickterm, f"--gapplication-app-id={APP}", "-e", "sh", "-c", "exit 0"],
                                    env=env, stderr=subprocess.PIPE, text=True)
        time.sleep(3)
        check("with the setting on, an instance stays after its last window", instance.poll() is None)
        subprocess.run(["gdbus", "call", "--session", "--dest", APP, "--object-path", "/" + APP.replace(".", "/"),
                        "--method", "org.freedesktop.Application.ActivateAction", "quit", "[]", "{}"],
                       env=env, capture_output=True, timeout=10)
        check("Quit still quits", wait_for(lambda: instance.poll() is not None))
        gsettings("set", SCHEMA, "run-in-background", "false")

        shown = [float(m) for m in re.findall(r"window shown ([0-9.]+) ms", instance.stderr.read() or "")]
        print(f"     windows shown after (ms): {shown}")
    finally:
        if instance.poll() is None:
            instance.kill()
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
