#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Start flickterm for real and check what a caller sees.

    smoke.py path/to/flickterm

Every case runs under its own application ID, so a flickterm the user has
open is never involved.
"""
from __future__ import annotations

import os
import subprocess
import sys
import time

WINDOWS = sys.platform == "win32"
APP_ID = f"--gapplication-app-id=io.github.mfat.flickterm.Smoke{os.getpid()}"
TIMEOUT = 60


def command(status: int = 0, sleep: int = 0, check_env: bool = False) -> list[str]:
    if WINDOWS:
        # No quotes: how argv becomes a Windows command line is the PTY's business.
        script = f"ping -n {sleep + 1} 127.0.0.1 >NUL & " if sleep else ""
        if check_env:
            script += "(if not %TERM_PROGRAM%==flickterm exit 1) & "
        return ["cmd.exe", "/c", script + f"exit {status}"]
    script = f"sleep {sleep}; " if sleep else ""
    if check_env:
        script += 'test "$TERM_PROGRAM" = flickterm || exit 1; '
    return ["sh", "-c", script + f"exit {status}"]


def launch(flickterm: str, *args: str) -> subprocess.Popen:
    return subprocess.Popen([flickterm, APP_ID, *args])


def expect(name: str, process: subprocess.Popen, status: int) -> bool:
    try:
        actual = process.wait(TIMEOUT)
    except subprocess.TimeoutExpired:
        process.kill()
        print(f"FAIL {name}: no exit after {TIMEOUT} s")
        return False
    ok = actual == status
    print(f"{'ok  ' if ok else 'FAIL'} {name}: exit status {actual}, expected {status}", flush=True)
    return ok


def main() -> int:
    flickterm = sys.argv[1]
    results = []

    # Without the single-instance machinery.
    results.append(expect("new process, environment reaches the program",
                          launch(flickterm, "--new-process", "-e", *command(check_env=True)), 0))
    results.append(expect("new process, exit status comes back",
                          launch(flickterm, "--new-process", "-e", *command(3)), 3))

    # The default: registers as the single instance (D-Bus).
    results.append(expect("single instance, exit status comes back",
                          launch(flickterm, "-e", *command(4)), 4))

    # A second launch is handed to the first and still gets its own status.
    first = launch(flickterm, "-e", *command(sleep=6))
    time.sleep(2.5)
    started = time.monotonic()
    second = launch(flickterm, "-e", *command(5, sleep=1))
    results.append(expect("forwarded launch waits for its command and gets its status", second, 5))
    print(f"     (forwarded launch took {time.monotonic() - started:.1f} s; "
          f"first instance still running: {first.poll() is None})")
    results.append(expect("first instance exits with its own command's status", first, 0))

    return 0 if all(results) else 1


if __name__ == "__main__":
    sys.exit(main())
