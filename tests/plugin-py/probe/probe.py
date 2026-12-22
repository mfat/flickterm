# SPDX-License-Identifier: GPL-3.0-or-later
"""For tests/plugin_api.py: uses the plugin API from inside flickterm and
prints what works, "probe ok: ..." or "probe FAIL: ...", then "probe done".
PROBE_DIR is an empty directory to go to."""

import os
import time

import gi

gi.require_version("Adw", "1")
gi.require_version("Gtk", "4.0")
gi.require_version("Flickterm", "1")
from gi.repository import Adw, Flickterm, GLib, GObject, Gtk  # noqa: E402

DIR = os.environ["PROBE_DIR"]
addins = []


def say(text):
    print(f"probe {text}", flush=True)


class ProbeAddin(GObject.Object, Flickterm.WindowAddin):
    def do_load(self, window):
        self.window, self.terminals, self.directories, self.unloads = window, [], [], 0
        addins.append(self)
        say(f"load {len(addins)}")
        if len(addins) == 1:
            self.steps = self.run()
            self.condition = next(self.steps)
            self.deadline = time.monotonic() + 10
            GLib.timeout_add(30, self.tick)

    def do_unload(self, window):
        self.unloads += 1
        say(f"unload {addins.index(self) + 1}")

    def do_active_terminal_changed(self, window, terminal):
        self.terminals.append(terminal)

    def do_active_directory_changed(self, window, directory):
        self.directories.append(directory)

    def tick(self):
        """Each step of run() yields a name and what to wait for."""
        name, met = self.condition
        ok = bool(met())
        if not ok and time.monotonic() < self.deadline:
            return GLib.SOURCE_CONTINUE
        say(f"{'ok' if ok else 'FAIL'}: {name}")
        try:
            self.condition = next(self.steps)
        except StopIteration:
            say("done")
            return GLib.SOURCE_REMOVE
        except Exception as error:   # a failed step can leave nothing to go on with
            say(f"FAIL: {error!r}")
            say("done")
            return GLib.SOURCE_REMOVE
        self.deadline = time.monotonic() + 10
        return GLib.SOURCE_CONTINUE

    def run(self):
        window, seen = self.window, self.terminals
        listed = lambda: Flickterm.window_list_terminals(window)
        active = lambda: Flickterm.window_get_active_terminal(window)

        yield "a new window reports its first terminal", lambda: len(seen) == 1 and seen[0] is not None
        first = seen[0]
        yield "which is the active one", lambda: first == active() and listed() == [first]
        yield "and its directory", lambda: self.directories[-1:] == [Flickterm.terminal_get_directory(first)]
        Flickterm.terminal_run_command(first, f"cd '{DIR}'")
        yield "a cd is reported, without shell integration", lambda: self.directories[-1] == DIR

        window.activate_action("win.new-tab", None)
        yield "a new tab's terminal is reported", lambda: len(seen) == 2 and seen[1] not in (None, first)
        second = seen[1]
        yield "both are listed", lambda: listed() == [first, second]
        yield "text goes to the terminal it is for", \
            lambda: active() == second and Flickterm.terminal_run_command(first, "echo hi > '" + DIR + "/first'")
        yield "and is run there", lambda: os.path.exists(os.path.join(DIR, "first"))
        window.activate_action("win.split-right", None)
        yield "a split is reported once", lambda: len(seen) == 3 and seen[2] == active() and len(listed()) == 3

        text = Gtk.TextView()
        text.get_buffer().set_text("from the plugin")
        Flickterm.window_add_tab(window, text, "Notes")
        yield "a plugin's tab: no active terminal", lambda: len(seen) == 4 and seen[3] is None and active() is None
        yield "no directory", lambda: self.directories[-1] is None
        yield "and nowhere to send text", lambda: not Flickterm.window_send_text(window, "x")
        text.grab_focus()
        window.activate_action("win.select-all", None)
        window.activate_action("win.copy", None)
        copied = []
        window.get_clipboard().read_text_async(None, lambda c, r: copied.append(c.read_text_finish(r)))
        yield "Copy copies from the plugin's text field", lambda: copied == ["from the plugin"]
        yield "the plugin can close its tab", lambda: Flickterm.window_remove_tab(window, text)
        yield "only once", lambda: not Flickterm.window_remove_tab(window, text)
        yield "and a terminal is active again", lambda: len(seen) == 5 and seen[4] == active() is not None
        yield "not a terminal's tab", lambda: not Flickterm.window_remove_tab(window, active())

        Flickterm.terminal_run_command(first, "exit")
        yield "a closed terminal is no longer listed", lambda: len(listed()) == 2 and first not in listed()
        yield "and takes no text", lambda: not Flickterm.terminal_send_text(first, "x")
        yield "nor has a directory", lambda: Flickterm.terminal_get_directory(first) is None

        window.activate_action("app.new-window", None)
        yield "another window has its own addin", lambda: len(addins) == 2 and any(addins[1].terminals)
        other = addins[1]
        notes = Gtk.Label(label="Notes")
        Flickterm.window_add_tab(window, notes, "Notes")
        source = notes.get_ancestor(Adw.TabView)
        target = other.terminals[-1].get_ancestor(Adw.TabView)
        source.transfer_page(source.get_page(notes), target, 0)
        yield "a tab moved to another window", lambda: notes.get_root() == other.window
        yield "can still be closed", lambda: Flickterm.window_remove_tab(window, notes) and notes.get_root() is None

        Flickterm.window_add_tab(other.window, notes, "Notes")   # open as the window closes
        yield "a tab in the other window", lambda: other.terminals[-1] is None
        other.window.destroy()
        yield "closing a window unloads its addin once", lambda: other.unloads == 1 and self.unloads == 0
