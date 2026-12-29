# SPDX-License-Identifier: GPL-3.0-or-later
"""For tests/plugin_api.py, as probe.py: terminals opened, read and written
to, actions, menus, panels and tabs that are never taken back (flickterm has
to), and an application addin."""

import os
import time

import gi

gi.require_version("Adw", "1")
gi.require_version("Gtk", "4.0")
gi.require_version("Flickterm", "1")
from gi.repository import Adw, Flickterm, GLib, GObject, Gtk  # noqa: E402

DIR = os.environ["PROBE_DIR"]
state = {"app": None, "loaded": 0, "hellos": 0, "windows": 0, "widgets": []}
addins = []


def say(text):
    print(f"probe {text}", flush=True)


class FeaturesApp(GObject.Object, Flickterm.AppAddin):
    def do_load(self, app):
        state["app"], state["before"] = app, state["windows"]

    def do_unload(self, app):
        say(f"app unload, {state['windows']} windows left")
        say(f"left behind: {[w for w in state['widgets'] if w.get_root() is not None]}")

    def do_create_preferences(self):
        say("preferences created")
        return Gtk.Label(label="Nothing to set")


class FeaturesAddin(GObject.Object, Flickterm.WindowAddin):
    def do_load(self, window):
        self.window, self.added, self.removed, self.closed = window, [], [], []
        state["windows"] += 1
        state["loaded"] += 1
        self.number = state["loaded"]
        addins.append(self)
        say(f"load {self.number}")
        button, bar = Gtk.Button(label="Test"), Gtk.Box()
        self.add_controls(button, bar)
        state["widgets"].extend([button, bar])
        self.entry = Gtk.Entry(width_request=150)
        keys = Gtk.ShortcutController()
        keys.add_shortcut(Gtk.Shortcut.new(Gtk.ShortcutTrigger.parse_string("<Control><Shift>e"),
                                           Gtk.CallbackAction.new(lambda *a: say("entry key") or True)))
        self.entry.add_controller(keys)
        self.add_panel(self.entry, "Entry", None, Flickterm.PanelPosition.RIGHT)
        state["widgets"].append(self.entry)
        self.hello = self.add_action("hello", "Say Hello & Wave", "<Control><Alt>j", self.on_hello)
        self.add_action("greedy", "Greedy", "<Control><Shift>t", lambda *a: say("greedy"))
        self.add_action("focus-entry", None, "<Control><Alt>i", self.on_focus)
        self.add_menu_item(Flickterm.Menu.MAIN, "Say Hello", "hello")
        self.add_menu_item(Flickterm.Menu.TERMINAL, "Say Hello", "hello")
        if self.number == 1:
            self.steps = self.run()
            self.condition = next(self.steps)
            self.deadline = time.monotonic() + 10
            GLib.timeout_add(20, self.tick)

    def do_unload(self, window):
        state["windows"] -= 1
        say(f"unload {self.number}")

    def do_terminal_added(self, window, terminal):
        self.added.append(terminal)
        say("terminal added")

    def do_terminal_removed(self, window, terminal):
        self.removed.append((terminal, Flickterm.terminal_get_exit_status(terminal)))

    def do_tab_closed(self, window, widget):
        self.closed.append(widget)

    def on_hello(self, *_args):
        state["hellos"] += 1
        say(f"hello {state['hellos']}")
        say(f"{len(addins)} addins so far, {len(Flickterm.list_windows())} windows")

    def on_focus(self, *_args):
        self.entry.grab_focus()
        say("entry focused")

    def tick(self):
        name, met = self.condition
        try:
            ok = bool(met())
            if not ok and time.monotonic() < self.deadline:
                return GLib.SOURCE_CONTINUE
            say(f"{'ok' if ok else 'FAIL'}: {name}")
            self.condition = next(self.steps)
        except StopIteration:
            say("done")
            return GLib.SOURCE_REMOVE
        except Exception as error:   # a failed step can leave nothing to go on with
            say(f"FAIL: after {name}: {error!r}")
            say("done")
            return GLib.SOURCE_REMOVE
        self.deadline = time.monotonic() + 10
        return GLib.SOURCE_CONTINUE

    def run(self):
        window = self.window
        place = Flickterm.Place
        yield "the application's addin comes first", lambda: state["app"] is not None and state["before"] == 0
        yield "the version is known", lambda: Flickterm.get_api_version() >= 3
        yield "the addin knows its window", lambda: self.get_window() == window
        yield "and it is listed", lambda: Flickterm.list_windows() == [window]
        yield "its first terminal is reported", lambda: len(self.added) == 1
        first = self.added[0]

        out = os.path.join(DIR, "env")
        made = Flickterm.window_open_terminal(window, place.TAB, ["sh", "-c", f'echo "$PROBE $PWD" > "{out}"; exit 7'],
                                              DIR, ["PROBE=a b"], None)
        yield "a terminal opens with a command", lambda: made in self.added
        yield "in its folder, with its environment", lambda: open(out).read() == f"a b {DIR}\n"
        yield "its end is reported, with the exit status", \
            lambda: any(t == made and s == (True, 7) for t, s in self.removed)

        split = Flickterm.window_open_terminal(window, place.SPLIT_RIGHT, None, None, None, None)
        yield "a split opens a shell", lambda: split in self.added and Flickterm.window_get_active_terminal(window) == split
        seen = bytearray()
        watch = self.watch_output(split, lambda addin, terminal, data, *a: seen.extend(data.get_data()))
        yield "its output can be watched", lambda: watch > 0
        Flickterm.terminal_run_command(split, "echo one-$((40 + 2)); sleep 60")
        yield "and is", lambda: b"one-42" in seen
        yield "also read from the screen", lambda: "one-42" in Flickterm.terminal_get_text(split)
        yield "a running program is noticed", lambda: Flickterm.terminal_is_busy(split)
        yield "by name", lambda: Flickterm.terminal_get_program(split) == "sleep"
        Flickterm.terminal_send_input(split, GLib.Bytes.new(b"\x03"))
        yield "Ctrl+C stops it", lambda: not Flickterm.terminal_is_busy(split)
        self.unwatch_output(watch)
        seen.clear()
        Flickterm.terminal_run_command(split, "echo two-$((40 + 2))")
        yield "output still comes", lambda: "two-42" in Flickterm.terminal_get_text(split)
        yield "but is no longer watched", lambda: not seen

        yield "a harmless paste goes through", lambda: Flickterm.terminal_paste(split, "echo three-$((40 + 2))")
        Flickterm.terminal_send_input(split, GLib.Bytes.new(b"\r"))
        yield "like the user's", lambda: "three-42" in Flickterm.terminal_get_text(split)
        Flickterm.terminal_paste(split, "touch 'risky'\ntouch 'risky'\n")
        yield "a risky one is asked about", lambda: window.get_visible_dialog() is not None
        window.get_visible_dialog().close()
        yield "and not run", lambda: window.get_visible_dialog() is None and not os.path.exists("risky")

        # A program that does not read: at some point no more is taken.
        go = os.path.join(DIR, "go")
        full = Flickterm.window_open_terminal(window, place.TAB, [
            "sh", "-c", "stty raw -echo; echo ready; until [ -s go ]; do sleep 0.1; done; "
            "head -c $(cat go) | tr -cd '\\r' | wc -c > lines.new; mv lines.new lines; sleep 60"], DIR, None, None)
        yield "a program does not read", lambda: "ready" in Flickterm.terminal_get_text(full)
        line, sent = "x" * (1 << 20), 0
        while sent < 40 and Flickterm.terminal_run_command(full, line):
            sent += 1
        yield "a command that is not taken is reported", lambda: 16 <= sent < 40
        yield "text too", lambda: not Flickterm.terminal_send_text(full, "x")
        yield "to the active terminal too", lambda: not Flickterm.window_send_text(window, "x")
        yield "and a paste", lambda: not Flickterm.terminal_paste(full, "x")
        with open(go + ".new", "w") as f:
            f.write(str(sent * (len(line) + 1)))
        os.rename(go + ".new", go)
        lines = os.path.join(DIR, "lines")
        yield "each command taken came with its Enter, and nothing of the others", \
            lambda: os.path.exists(lines) and int(open(lines).read()) == sent
        yield "then text is taken again", lambda: Flickterm.terminal_send_text(full, "x")
        Flickterm.terminal_close(full)

        yield "a terminal has a title", lambda: Flickterm.terminal_get_title(split)
        yield "and a window", lambda: Flickterm.terminal_get_window(split) == window
        yield "notifications are sent", lambda: Flickterm.terminal_notify(split, "Probe", "Hello")
        yield "a terminal can be focused", lambda: Flickterm.terminal_focus(first) \
            and Flickterm.window_get_active_terminal(window) == first
        Flickterm.terminal_move(split, place.WINDOW)
        yield "and moved, to a window with its own addin", lambda: len(addins) == 2 and split in addins[1].added
        yield "gone from here, not ended", lambda: any(t == split and not s[0] for t, s in self.removed)
        yield "both windows are listed", lambda: len(Flickterm.list_windows()) == 2
        yield "and closed", lambda: Flickterm.terminal_close(split) and not Flickterm.terminal_close(split)
        yield "its window with it", lambda: Flickterm.list_windows() == [window]
        another = Flickterm.window_open_terminal(window, place.WINDOW, ["sleep", "60"], None, None, None)
        yield "a terminal opens in a new window", lambda: Flickterm.terminal_get_window(another) not in (None, window)
        Flickterm.terminal_close(another)
        yield "which closes with it", lambda: Flickterm.list_windows() == [window]

        notes = Gtk.Label(label="Notes")
        self.add_tab(notes, "Notes")
        view = notes.get_ancestor(Adw.TabView)
        yield "a tab opens", lambda: view is not None and not self.closed
        view.close_page(view.get_page(notes))   # as its close button does
        yield "closed by the user, it is reported", lambda: self.closed == [notes]
        yield "once", lambda: not Flickterm.window_remove_tab(window, notes)
        self.add_tab(notes, "Notes")
        yield "closed by the plugin", lambda: Flickterm.window_remove_tab(window, notes)
        yield "it is not", lambda: self.closed == [notes]
        state["widgets"].append(notes)
        self.add_tab(notes, "Notes")   # left for flickterm to take back
        Flickterm.terminal_focus(first)

        yield "a panel can be hidden", lambda: Flickterm.window_show_panel(window, self.entry, False) or True
        yield "it is", lambda: not self.entry.get_mapped()
        Flickterm.window_show_panel(window, self.entry, True)
        yield "and shown again", lambda: self.entry.get_mapped()

        window.activate_action("win.plugin.features.hello", None)
        yield "an action runs", lambda: state["hellos"] == 1
        self.hello.set_enabled(False)
        window.activate_action("win.plugin.features.hello", None)
        self.hello.set_enabled(True)
        yield "not while it is off", lambda: state["hellos"] == 1
        yield "a plugin has a folder for its settings", lambda: os.path.isdir(Flickterm.get_config_dir("features"))
        Flickterm.terminal_focus(first)
        yield "the terminal has the focus again", lambda: Flickterm.window_get_active_terminal(window) == first
