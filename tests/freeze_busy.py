#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""A freeze is noticed also on a computer that is busy: the units' test of
it, stopped for a quarter of a second again and again, as happens to
everything on such a computer.

    freeze_busy.py path/to/test-units
"""
from __future__ import annotations

import os
import signal
import subprocess
import sys
import time

sys.dont_write_bytecode = True
from throwaway import throwaway_folder   # noqa: E402


def main() -> int:
    if sys.platform == "win32":
        print("skipped: stops the program with a signal")
        return 77
    home = throwaway_folder(prefix="flickterm-freeze-")
    runs = []
    for pace in (0.5, 0.7):
        # Its own G_DEBUG, as a failed assertion is to end it and be read here.
        process = subprocess.Popen([os.path.abspath(sys.argv[1]), "-p", "/diagnostics/freeze"], text=True,
                                   stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                   env=dict(os.environ, XDG_STATE_HOME=os.path.join(home, str(pace)), G_DEBUG=""))
        end = time.monotonic() + 40
        while process.poll() is None and time.monotonic() < end:
            time.sleep(pace)
            if process.poll() is None:
                process.send_signal(signal.SIGSTOP)
                time.sleep(0.25)
                process.send_signal(signal.SIGCONT)
        if process.poll() is None:
            process.kill()
        output = process.communicate()[0]
        good = "\nok 1 /diagnostics/freeze" in output
        print(f"{'ok  ' if good else 'FAIL'} stopped every {pace} s")
        if not good:
            print(output[-3000:])
        runs.append(good)
    return 0 if all(runs) else 1


if __name__ == "__main__":
    sys.exit(main())
