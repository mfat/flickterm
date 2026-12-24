# SPDX-License-Identifier: GPL-3.0-or-later
"""Throwaway folders for the tests, such as a home, that are gone when the
test is: passed, failed, crashed or stopped by meson's time limit. To look
into one afterwards, set FLICKTERM_KEEP_TEST_FOLDERS."""
from __future__ import annotations

import atexit
import os
import shutil
import signal
import sys
import tempfile
import time


def _remove(folder: str) -> None:
    # A flickterm that was just killed may still be writing there.
    deadline = time.monotonic() + 5
    while os.path.lexists(folder):
        shutil.rmtree(folder, ignore_errors=True)
        if time.monotonic() > deadline:
            print(f"could not remove {folder}", file=sys.stderr)
            return
        time.sleep(0.05)


def throwaway_folder(prefix: str) -> str:
    folder = tempfile.mkdtemp(prefix=prefix)
    if os.environ.get("FLICKTERM_KEEP_TEST_FOLDERS"):
        print(f"kept: {folder}")
        return folder
    # Meson ends a test that takes too long with this, which would end Python
    # without any cleaning up: leave through the test's "finally" instead.
    if signal.getsignal(signal.SIGTERM) == signal.SIG_DFL:
        signal.signal(signal.SIGTERM, lambda *_: sys.exit(1))
    atexit.register(_remove, folder)
    return folder
