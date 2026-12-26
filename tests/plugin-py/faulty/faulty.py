# SPDX-License-Identifier: GPL-3.0-or-later
"""For tests/plugin_errors.py: a plugin whose code fails when asked to."""

import threading

import gi

gi.require_version("Flickterm", "1")
from gi.repository import Flickterm, GObject  # noqa: E402


def fail(*_):
    raise RuntimeError("faulty on purpose")


class FaultyAddin(GObject.Object, Flickterm.WindowAddin):
    def do_load(self, window):
        self.add_action("fail", "Fail", None, fail)
        self.add_action("fail-thread", "Fail in the Background", None,
                        lambda *_: threading.Thread(target=fail, daemon=True).start())

    def do_unload(self, window):
        pass
