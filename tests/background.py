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

sys.dont_write_bytecode = True
from throwaway import throwaway_folder   # noqa: E402
from waiting import Log, wait_for   # noqa: E402

APP = f"io.github.mfat.flickterm.Bg{os.getpid()}"
SCHEMA = "io.github.mfat.flickterm"


def main() -> int:
    if not sys.platform.startswith("linux"):
        print("skipped: Linux only")
        return 77
    flickterm, schemas = sys.argv[1], sys.argv[2]
    home = throwaway_folder(prefix="flickterm-bg-")
    env = dict(os.environ, GSETTINGS_BACKEND="keyfile", GSETTINGS_SCHEMA_DIR=schemas,
               XDG_CONFIG_HOME=os.path.join(home, "config"), FLICKTERM_STARTUP_TIME="1",
               G_MESSAGES_DEBUG="flickterm")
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

    log = Log(os.path.join(home, "log"))
    err = open(log.path, "w")

    def on_bus(*args: str) -> bool:
        return subprocess.run(["gdbus", args[0], "--session", "--dest", APP, "--object-path", *args[1:]], env=env,
                              capture_output=True, timeout=10).returncode == 0

    def answers() -> bool:
        return instance.poll() is None and on_bus("call", "/", "--method", "org.freedesktop.DBus.Peer.Ping")

    instance = subprocess.Popen([flickterm, f"--gapplication-app-id={APP}", "--background"], env=env, stderr=err)
    try:
        check("--background starts an instance without a window and keeps it running",
              log.wait("instance started") and answers() and log.count("window shown") == 0)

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
        window = "/" + APP.replace(".", "/") + "/window/1"
        go = os.path.join(home, "go")
        instance = subprocess.Popen([flickterm, f"--gapplication-app-id={APP}", "-e", "sh", "-c",
                                     f"while [ ! -e {go} ]; do sleep 0.1; done"], env=env, stderr=err)
        check("a window opens", wait_for(lambda: on_bus("call", window, "--method", "org.gtk.Actions.List")))
        open(go, "w").close()   # its command ends, and the window with it
        check("with the setting on, an instance stays after its last window",
              wait_for(lambda: not on_bus("call", window, "--method", "org.gtk.Actions.List")) and answers())
        subprocess.run(["gdbus", "call", "--session", "--dest", APP, "--object-path", "/" + APP.replace(".", "/"),
                        "--method", "org.freedesktop.Application.ActivateAction", "quit", "[]", "{}"],
                       env=env, capture_output=True, timeout=10)
        check("Quit still quits", wait_for(lambda: instance.poll() is not None))
        gsettings("set", SCHEMA, "run-in-background", "false")

        shown = [float(m) for m in re.findall(r"window shown ([0-9.]+) ms", log.read())]
        print(f"     windows shown after (ms): {shown}")
    finally:
        if instance.poll() is None:
            instance.kill()
        err.close()
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
