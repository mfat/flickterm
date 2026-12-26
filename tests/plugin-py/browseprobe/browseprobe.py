# SPDX-License-Identifier: GPL-3.0-or-later
"""For tests/file_browser.py: the File Browser from inside flickterm, with no
tool for keys or the mouse, so on a Mac and Windows too."""

import gc
import os
import sys
import time

import gi

gi.require_version("Graphene", "1.0")
gi.require_version("Gtk", "4.0")
gi.require_version("Flickterm", "1")
from gi.repository import Flickterm, GLib, GObject, Graphene, Gtk  # noqa: E402

FOLDER = os.environ["BROWSE_FOLDER"]
MAC = sys.platform == "darwin"


def say(text):
    print(f"probe {text}", flush=True)


def walk(widget):
    yield widget
    child = widget.get_first_child()
    while child:
        yield from walk(child)
        child = child.get_next_sibling()


def triggers(widget):
    """The keys of the shortcuts on @widget."""
    return {shortcut.get_trigger().to_string() for controller in widget.observe_controllers()
            if isinstance(controller, Gtk.ShortcutController) for shortcut in controller}


class BrowseProbeAddin(GObject.Object, Flickterm.WindowAddin):
    def do_load(self, window):
        self.window = window
        self.steps = self.run()
        self.condition = next(self.steps)
        self.deadline = time.monotonic() + 30
        GLib.timeout_add(30, self.tick)

    def tick(self):
        name, met = self.condition
        # The first frame can take GitHub's Macs half a minute, in which
        # nothing else goes on: that time does not count.
        now, before = time.monotonic(), getattr(self, "last", None)
        self.last = now
        if before is not None and now - before > 1:
            self.deadline += now - before
        try:
            ok = bool(met())
            if not ok and time.monotonic() < self.deadline:
                return GLib.SOURCE_CONTINUE
            say(f"{'ok' if ok else 'FAIL'}: {name}")
            self.condition = next(self.steps)
        except StopIteration:
            say("done")
            return GLib.SOURCE_REMOVE
        except Exception as error:
            say(f"FAIL: after {name}: {error!r}")
            say("done")
            return GLib.SOURCE_REMOVE
        self.deadline = time.monotonic() + 15
        return GLib.SOURCE_CONTINUE

    def run(self):
        window = self.window
        yield "there is a terminal", lambda: Flickterm.window_get_active_terminal(window) is not None
        first = Flickterm.window_get_active_terminal(window)
        yield "the terminal is in the folder", lambda: \
            os.path.realpath(Flickterm.terminal_get_directory(first) or "") == os.path.realpath(FOLDER)
        main = "<Meta>" if MAC else "<Shift><Control>"
        yield "Flickterm's keys are this system's", lambda: f"{main}c" in triggers(window) and f"{main}v" in triggers(window)
        addin = next(o for o in gc.get_objects() if type(o).__name__ == "FileManagerAddin")
        for name, before in (("open-beside", False), ("open-left", True)):
            window.activate_action(f"win.plugin.filemanager.{name}", None)
            yield f"{name}: it opens", lambda: len(addin.views) == 1 and addin.views[0].get_mapped()
            view = addin.views[0]
            pane = view.left_pane
            yield f"{name}: with the terminal's folder", lambda: \
                [entry.name for entry in pane._entries] == ["inner", "a.txt", "b.txt"]
            yield f"{name}: on that side", lambda: \
                (view.compute_point(first, Graphene.Point())[1].x < 0) == before
            keys = triggers(pane._list_view)
            main = "<Meta>" if MAC else "<Control>"
            yield f"{name}: its keys are this system's", lambda: {f"{main}c", f"{main}v", f"{main}f"} <= keys
            view.grab_focus()
            yield f"{name}: it takes the keyboard", lambda: window.get_focus().is_ancestor(pane._list_view)
            pane._navigate_to_entry(0)
            yield f"{name}: a folder opens", lambda: os.path.basename(pane.current_path) == "inner" and not pane._entries
            pane._shortcut_navigate("up")
            yield f"{name}: and is left", lambda: len(pane._entries) == 3 and pane._get_selected_indices() == [0]
            Flickterm.window_remove_tab(window, view)
            yield f"{name}: it closes", lambda: not addin.views or not view.get_mapped()
            addin.views.clear()
