#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""The Backspace and Delete settings reach programs (a raw reader records
the bytes typed), and a program's bell flashes its terminal. On an X
display of its own (keys from xdotool), with throwaway settings.

    keys_and_bell.py path/to/flickterm path/to/compiled/schemas
"""
from __future__ import annotations

import os
import shutil
import subprocess
import sys

sys.dont_write_bytecode = True
from throwaway import throwaway_folder   # noqa: E402
from waiting import Log, wait_for, xdo   # noqa: E402

READER = r"""
import os, sys, termios, tty
tty.setraw(0)
sys.stdout.write("\a\x1b]2;ready\a"); sys.stdout.flush()   # a bell first
data = b""
while len(data) < 3:
    data += os.read(0, 16)
open(sys.argv[1], "wb").write(data)
"""


def main() -> int:
    if not sys.platform.startswith("linux") or shutil.which("xdotool") is None or os.environ.get("WAYLAND_DISPLAY") \
            or "DISPLAY" not in os.environ:
        print("skipped: needs Linux, xdotool and an X display of its own")
        return 77
    flickterm, schemas = os.path.abspath(sys.argv[1]), sys.argv[2]
    home = throwaway_folder(prefix="flickterm-keys-")
    out = os.path.join(home, "typed")
    log_path = os.path.join(home, "log")
    env = dict(os.environ, GSETTINGS_BACKEND="keyfile", GSETTINGS_SCHEMA_DIR=schemas, SHELL="/bin/sh",
               XDG_CONFIG_HOME=os.path.join(home, "config"), XDG_CACHE_HOME=os.path.join(home, "cache"),
               G_MESSAGES_DEBUG="flickterm")
    for key, value in (("backspace-binding", "ascii-backspace"), ("delete-binding", "ascii-delete")):
        subprocess.run(["gsettings", "set", "io.github.mfat.flickterm", key, value], env=env, check=True)
    failures = []

    def check(name: str, ok: bool) -> None:
        print(f"{'ok  ' if ok else 'FAIL'} {name}", flush=True)
        if not ok:
            failures.append(name)

    app = f"io.github.mfat.flickterm.Keys{os.getpid()}"
    with open(log_path, "w") as log:
        proc = subprocess.Popen([flickterm, f"--gapplication-app-id={app}", "-e", sys.executable, "-c", READER, out],
                                env=env, cwd=home, stdout=log, stderr=subprocess.STDOUT)
    try:
        window = subprocess.run(["xdotool", "search", "--sync", "--onlyvisible", "--class", "flickterm"],
                                capture_output=True, text=True, timeout=20).stdout.split()[0]
        subprocess.run(["xdotool", "windowfocus", "--sync", window], check=True)
        Log(log_path).ready()
        wait_for(lambda: xdo("getwindowname", window) == "ready")
        subprocess.run(["xdotool", "key", "--delay", "80", "BackSpace", "Delete", "x"], check=True)
        proc.wait(15)
        typed = open(out, "rb").read() if os.path.exists(out) else b""
        check("Backspace sends Control-H and Delete sends DEL, as set", typed == b"\x08\x7fx")
        check("the program's bell flashes the terminal", "flickterm-DEBUG" in open(log_path).read()
              and "bell" in open(log_path).read())
    finally:
        if proc.poll() is None:
            proc.kill()
    if failures:
        print(f"     typed {typed!r}")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
