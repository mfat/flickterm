# SPDX-License-Identifier: GPL-3.0-or-later
"""Flickterm's own part of the "Flickterm" module for Python plugins, which
Python loads with it (the folder above "gi" is on its path, for Flickterm
alone: flick-plugins.c).

An error in a plugin's code is only printed by Python, where few look: this
tells Flickterm in which files it was, and Flickterm tells the user."""

import os
import sys
import threading

from gi.repository import Gio, GLib


def _give_back():
    """In the AppImage: what pointed Python at its files there (flick-bundle.c)
    has been read, and would break the system's own programs in Python that a
    plugin starts, or that open a file."""
    changed = os.environ.get("FLICKTERM_BUNDLE_CHANGED", "").split(":")
    for name in ("PYTHONHOME", "PYTHONPATH", "PYTHONNOUSERSITE", "PYTHONDONTWRITEBYTECODE", "GI_TYPELIB_PATH"):
        if name in changed:
            old = os.environ.get("FLICKTERM_BUNDLE_ORIG_" + name)
            if old is None:
                os.environ.pop(name, None)
            else:
                os.environ[name] = old


if sys.platform == "linux" and "APPDIR" in os.environ:
    _give_back()


def _tell(trace):
    files = []   # of the code that ran, the innermost first
    while trace is not None:
        files.insert(0, trace.tb_frame.f_code.co_filename)
        trace = trace.tb_next

    def tell():
        app = Gio.Application.get_default()
        if app is not None and app.has_action("plugin-failed"):
            app.activate_action("plugin-failed", GLib.Variant("as", files))
        return GLib.SOURCE_REMOVE
    # Later, and in the main thread: the error can be in the middle of
    # anything, such as laying out a window.
    if files:
        GLib.idle_add(tell)


def _on_error(kind, value, trace, _printed=sys.excepthook):
    _printed(kind, value, trace)
    try:
        _tell(trace)
    except Exception:   # never an error about an error
        pass


def _on_thread_error(args, _printed=threading.excepthook):
    _printed(args)
    try:
        if args.exc_type is not SystemExit:
            _tell(args.exc_traceback)
    except Exception:
        pass


sys.excepthook = _on_error
threading.excepthook = _on_thread_error
