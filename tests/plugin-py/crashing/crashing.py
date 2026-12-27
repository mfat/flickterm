# SPDX-License-Identifier: GPL-3.0-or-later
"""For tests/plugin_crash.py: does what the file "how" beside it says as it is
loaded in a window."""

import os
import signal

import gi

gi.require_version("Flickterm", "1")
from gi.repository import Flickterm, GObject  # noqa: E402


class CrashingAddin(GObject.Object, Flickterm.WindowAddin):
    def do_load(self, window):
        with open(os.path.join(os.path.dirname(__file__), "how")) as file:
            how = file.read()
        print(f"crashing: {how}", flush=True)
        if how == "crash":
            os.kill(os.getpid(), signal.SIGSEGV)
        elif how == "freeze":
            signal.pause()

    def do_unload(self, window):
        pass
