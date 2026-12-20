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
#: Known gaps: (platform, case) pairs that fail for a known reason. Reported
#: as XFAIL; one that starts passing fails the test, so the list stays true.
KNOWN_GAPS = {
    # No D-Bus session bus on macOS: every launch is its own instance until
    # flickterm has a macOS single-instance mechanism (docs/DECISIONS.md).
    ("darwin", "forwarded launch waits for its command and gets its status"),
}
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
    return subprocess.Popen([flickterm, APP_ID, *args], stderr=subprocess.PIPE, text=True)


def expect(name: str, process: subprocess.Popen, status: int,
           started: bool | None = None) -> bool:
    """``status`` is the exit status; ``started`` whether this launch must
    (True) or must not (False, handed to a running instance) start an
    instance of its own."""
    try:
        _, stderr = process.communicate(timeout=TIMEOUT)
    except subprocess.TimeoutExpired:
        process.kill()
        print(f"FAIL {name}: no exit after {TIMEOUT} s")
        return False
    sys.stderr.write(stderr)
    instances = stderr.count("flickterm: instance started")
    problems = []
    if process.returncode != status:
        problems.append(f"exit status {process.returncode}, expected {status}")
    if started is not None and instances != int(started):
        problems.append("started its own instance instead of using the running one" if instances
                        else "did not start an instance")
    detail = ": " + "; ".join(problems) if problems else ""
    if (sys.platform, name) in KNOWN_GAPS:
        print(f"{'XFAIL' if problems else 'FAIL (known gap now passes: update KNOWN_GAPS)'} {name}{detail}",
              flush=True)
        return bool(problems)
    print(f"{'FAIL' if problems else 'ok  '} {name}{detail}", flush=True)
    return not problems


def main() -> int:
    flickterm = sys.argv[1]
    results = []

    # Without the single-instance machinery.
    results.append(expect("new process, environment reaches the program",
                          launch(flickterm, "--new-process", "-e", *command(check_env=True)), 0, True))
    results.append(expect("new process, exit status comes back",
                          launch(flickterm, "--new-process", "-e", *command(3)), 3, True))

    # The default: registers as the single instance (D-Bus).
    results.append(expect("single instance, exit status comes back",
                          launch(flickterm, "-e", *command(4)), 4, True))

    # A second launch is handed to the first and still gets its own status.
    first = launch(flickterm, "-e", *command(sleep=6))
    time.sleep(2.5)
    started = time.monotonic()
    second = launch(flickterm, "-e", *command(5, sleep=1))
    results.append(expect("forwarded launch waits for its command and gets its status", second, 5, False))
    print(f"     (forwarded launch took {time.monotonic() - started:.1f} s; "
          f"first instance still running: {first.poll() is None})")
    results.append(expect("first instance exits with its own command's status", first, 0, True))

    return 0 if all(results) else 1


if __name__ == "__main__":
    sys.exit(main())
