# SPDX-License-Identifier: GPL-3.0-or-later
"""For tests/plugin_controls.py: the theme button, Snippets and Broadcast,
used with real keys from inside flickterm."""

import gc
import json
import sys
import time

import gi

gi.require_version("Gdk", "4.0")
gi.require_version("Gtk", "4.0")
gi.require_version("Flickterm", "1")
from gi.repository import Flickterm, Gdk, Gio, GLib, GObject, Gtk  # noqa: E402


def say(text):
    print(f"probe {text}", flush=True)


def keys(*args):
    Gio.Subprocess.new(["xdotool", *args], Gio.SubprocessFlags.NONE)


def walk(widget):
    yield widget
    child = widget.get_first_child()
    while child:
        yield from walk(child)
        child = child.get_next_sibling()


def find(root, kind, **props):
    return next((w for w in walk(root) if isinstance(w, kind)
                 and all(w.get_property(k) == v for k, v in props.items())), None)


class ControlsAddin(GObject.Object, Flickterm.WindowAddin):
    def do_load(self, window):
        self.window = window
        self.steps = self.run()
        self.condition = next(self.steps)
        self.deadline = time.monotonic() + 10
        GLib.timeout_add(20, self.tick)

    def do_unload(self, window):
        pass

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
        self.deadline = time.monotonic() + 5
        return GLib.SOURCE_CONTINUE

    def pause(self, seconds=0.5):
        end = time.monotonic() + seconds
        return lambda: time.monotonic() >= end

    def in_terminal(self):
        focus = self.window.get_focus()
        return focus is not None and focus == Flickterm.window_get_active_terminal(self.window)

    def run(self):
        window = self.window
        text = Flickterm.terminal_get_text
        yield "the window is ready", lambda: window.is_active() and self.in_terminal() \
            and "$" in text(Flickterm.window_get_active_terminal(window))
        first = Flickterm.window_get_active_terminal(window)
        snippets = window.flickterm_snippet_picker.__self__
        kind = sys.modules["broadcast"].BroadcastAddin
        broadcast = next(o for o in gc.get_objects() if isinstance(o, kind))

        # The theme button.
        clipboard = Gdk.Display.get_default().get_clipboard()
        clipboard.set_content(Gdk.ContentProvider.new_for_value("zenburn"))
        theme = find(window, Gtk.MenuButton, tooltip_text="Terminal Theme")
        theme.popup()
        yield "the theme search has the focus", lambda: isinstance(window.get_focus(), Gtk.Text)
        search = window.get_focus()
        yield "(settled)", self.pause()
        keys("key", "ctrl+v")
        yield "text can be pasted there", lambda: search.get_text() == "zenburn"
        yield "not to the terminal", lambda: "zenburn" not in text(first)
        keys("key", "Escape")
        yield "Escape closes the themes", lambda: not theme.get_popover().get_visible()
        yield "and the terminal has the focus", self.in_terminal
        theme.popup()
        yield "the themes are listed", lambda: find(theme, Gtk.GridView) is not None
        grid = find(theme, Gtk.GridView)
        yield "(settled again)", self.pause()
        grid.emit("activate", 0)
        yield "a chosen theme closes the list", lambda: not theme.get_popover().get_visible()
        yield "and typing goes to the terminal", self.in_terminal

        # Snippets.
        snippets.menu.popup()
        yield "the snippets are shown", lambda: find(snippets.popover, Gtk.Button, label="New Snippet") is not None
        find(snippets.popover, Gtk.Button, label="New Snippet").emit("clicked")
        find(snippets.popover, Gtk.Entry, placeholder_text="Name").set_text("Draft")
        yield "(editor)", self.pause()
        keys("key", "Escape")
        yield "Escape closes the editor", lambda: not snippets.popover.get_visible()
        yield "and the terminal has the focus again", self.in_terminal
        snippets.menu.popup()
        yield "what was typed is still there", lambda: (
            name := find(snippets.popover, Gtk.Entry, placeholder_text="Name")) and name.get_text() == "Draft"
        # Another window saves one meanwhile.
        store = sys.modules["snippets"]
        other = dict(name="Other", folder="", command="echo other")
        store.save_commands([other])
        find(snippets.popover, Gtk.TextView).get_buffer().set_text("echo draft")
        find(snippets.popover, Gtk.Button, label="Save").emit("clicked")
        yield "both snippets are saved", lambda: [i["name"] for i in json.loads(store.STORE.read_text())] \
            == ["Other", "Draft"]
        yield "the list is back", lambda: find(snippets.popover, Gtk.Button, label="New Snippet") is not None
        find(snippets.popover, Gtk.Button, tooltip_text="Edit snippet").emit("clicked")
        store.save_commands([other])   # "Draft", first in the list, is deleted elsewhere
        find(snippets.popover, Gtk.Button, label="Save").emit("clicked")
        yield "one changed elsewhere is not overwritten", lambda: json.loads(store.STORE.read_text()) == [other]
        yield "and the editor stays", lambda: find(snippets.popover, Gtk.Button, label="Cancel") is not None
        find(snippets.popover, Gtk.Button, label="Cancel").emit("clicked")
        yield "Cancel goes back to the list", lambda: find(snippets.popover, Gtk.Button, label="New Snippet") is not None
        snippets.popover.popdown()
        yield "(closed)", self.in_terminal

        # In full screen, with the bars hidden.
        window.fullscreen()
        yield "(full screen, with a window manager)", self.pause(1)
        if window.is_fullscreen():
            yield from self.run_fullscreen(snippets)
        else:
            say("no window manager: full screen left out")
            window.unfullscreen()
        yield from self.run_broadcast(first, broadcast)

    def run_fullscreen(self, snippets):
        window = self.window
        yield "the bars hide", lambda: window.is_fullscreen() and not snippets.menu.get_mapped()
        window.activate_action("win.plugin.snippets.show", None)
        yield "the snippets show in full screen", lambda: snippets.popover.get_mapped() and snippets.menu.get_mapped()
        yield "(shown)", self.pause(2)
        yield "and stay", snippets.popover.get_mapped
        keys("key", "Escape")
        yield "closed, the bars hide again", lambda: self.in_terminal() and not snippets.menu.get_mapped()
        window.unfullscreen()
        yield "(out of full screen)", lambda: not window.is_fullscreen() and snippets.menu.get_mapped()

    def run_broadcast(self, first, broadcast):
        window, text = self.window, Flickterm.terminal_get_text
        second = Flickterm.window_open_terminal(window, Flickterm.Place.SPLIT_RIGHT, None, None, None, None)
        yield "a second terminal opens", lambda: "$" in text(second)
        label = broadcast.rows[second][0].get_child()
        Flickterm.terminal_run_command(second, "printf '\\033]7;file://localhost/usr/share\\007'")
        yield "the list follows the folder", lambda: label.get_label().endswith(": /usr/share")
        yield "all start selected", lambda: set(broadcast.selected()) == {first, second}
        Flickterm.terminal_run_command(second, "sleep 60")
        yield "a program runs", lambda: Flickterm.terminal_is_busy(second)
        broadcast.toggle.set_active(True)
        yield "a busy terminal starts unselected", lambda: broadcast.selected() == [first]
        broadcast.toggle.set_active(False)
        Flickterm.terminal_send_input(second, GLib.Bytes.new(b"\x03"))
        yield "it ends", lambda: not Flickterm.terminal_is_busy(second)
        broadcast.toggle.set_active(True)
        yield "then it is selected again", lambda: set(broadcast.selected()) == {first, second}
        broadcast.rows[second][0].set_active(False)
        broadcast.toggle.set_active(False)
        broadcast.toggle.set_active(True)
        yield "the user's own choice stays", lambda: broadcast.selected() == [first]
        yield "the command has the focus", lambda: window.get_focus() == broadcast.entry
        buffer = broadcast.entry.get_buffer()
        keys("type", "--delay", "30", "echo ")
        yield "it takes text", lambda: buffer.props.text == "echo "
        keys("key", "--delay", "60", "ctrl+shift+u", "4", "1", "Return")   # composes an A
        yield "Enter ends a composition", lambda: buffer.props.text == "echo A"
        yield "(Enter is released)", self.pause()
        keys("key", "Return")
        yield "and then sends", lambda: buffer.props.text == "" and "echo A" in text(first)
        yield "only where selected", lambda: "echo A" not in text(second)
