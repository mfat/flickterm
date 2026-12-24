# SPDX-License-Identifier: GPL-3.0-or-later
"""For tests/plugin_controls.py: the theme button, Snippets and Broadcast,
used with real keys from inside flickterm."""

import gc
import json
import os
import sys
import time

import gi

gi.require_version("Adw", "1")
gi.require_version("Gdk", "4.0")
gi.require_version("Graphene", "1.0")
gi.require_version("GdkX11", "4.0")
gi.require_version("Gtk", "4.0")
gi.require_version("Flickterm", "1")
from gi.repository import Adw, Flickterm, Gdk, GdkX11, Gio, GLib, GObject, Graphene, Gtk  # noqa: E402,F401


def say(text):
    print(f"probe {text}", flush=True)


def keys(*args):
    """Press keys; returns whether they are all released again."""
    process = Gio.Subprocess.new(["xdotool", *args], Gio.SubprocessFlags.NONE)
    return lambda: process.get_identifier() is None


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

    def in_terminal(self):
        focus = self.window.get_focus()
        return focus is not None and focus == Flickterm.window_get_active_terminal(self.window)

    def focus_in(self, kind, root):
        """The focus is in a @kind of widget in @root, on the screen."""
        focus = self.window.get_focus()
        widget = focus and focus.get_ancestor(kind)
        return widget is not None and widget.get_mapped() and widget.is_ancestor(root)

    def run(self):
        window = self.window
        text = Flickterm.terminal_get_text
        yield "the window is ready", lambda: window.is_active() and self.in_terminal() \
            and "$" in text(Flickterm.window_get_active_terminal(window))
        first = Flickterm.window_get_active_terminal(window)
        snippets = window.flickterm_snippet_picker.__self__
        kind = sys.modules["broadcast"].BroadcastAddin
        broadcast = next(o for o in gc.get_objects() if isinstance(o, kind))

        # The buttons: at the right, with icons of their own, and hidden by the user.
        buttons = {"theme": find(window, Gtk.MenuButton, tooltip_text="Terminal Theme"),
                   "snippets": snippets.menu, "broadcast": broadcast.toggle}
        yield "the buttons are at the right", lambda: all(
            b.get_mapped() and b.compute_point(window, Graphene.Point())[1].x > window.get_width() / 2
            for b in buttons.values())
        yield "always in the same order", lambda: buttons["theme"].get_next_sibling() == buttons["broadcast"] \
            and buttons["broadcast"].get_next_sibling() == buttons["snippets"]
        icons = Gtk.IconTheme.get_for_display(window.get_display())
        yield "their icons come with Flickterm", lambda: all(
            icons.lookup_icon(b.get_icon_name(), None, 16, 1, Gtk.TextDirection.LTR, 0).get_file().get_uri()
            .startswith("resource:///io/github/mfat/flickterm/") for b in buttons.values())
        for name, button in buttons.items():
            action = f"win.header-button.{name}"
            window.activate_action(action, None)
            yield f"{name} can be hidden", lambda: not button.get_mapped()
            yield "and the menu says so", lambda: not window.lookup_action(action[4:]).get_state().get_boolean()
        window.activate_action("win.plugin.snippets.show", None)
        yield "a hidden button's command works", lambda: snippets.popover.get_mapped()
        yield "its menu takes keys", lambda: self.focus_in(Gtk.SearchEntry, snippets.popover)
        snippets.popover.popdown()
        yield "closed, the button hides again", lambda: not snippets.menu.get_mapped() and self.in_terminal()
        broadcast.toggle.set_active(True)
        yield "Broadcast opens without its button", lambda: broadcast.bar.get_mapped()
        broadcast.toggle.set_active(False)
        for name, button in buttons.items():
            window.activate_action(f"win.header-button.{name}", None)
            yield f"{name} is back", button.get_mapped
        yield "the terminal has the focus still", self.in_terminal

        # The tab bar, with one tab.
        tabs = find(window, Adw.TabBar)
        settings = Gio.Settings.new("io.github.mfat.flickterm")
        header = find(window, Adw.HeaderBar)
        yield "one tab has a tab bar", tabs.get_tabs_revealed
        yield "and the header no title", lambda: not header.get_show_title() and window.get_title()
        settings.set_boolean("always-show-tab-bar", False)
        yield "it can be hidden", lambda: not tabs.get_tabs_revealed()
        yield "then the header has the title", header.get_show_title
        settings.reset("always-show-tab-bar")
        yield "and shown again", tabs.get_tabs_revealed

        # The theme button.
        clipboard = Gdk.Display.get_default().get_clipboard()
        clipboard.set_content(Gdk.ContentProvider.new_for_value("zenburn"))
        theme = find(window, Gtk.MenuButton, tooltip_text="Terminal Theme")
        theme.popup()
        yield "the theme search has the focus", lambda: isinstance(window.get_focus(), Gtk.Text)
        search = window.get_focus()
        keys("key", "ctrl+v")
        yield "text can be pasted there", lambda: search.get_text() == "zenburn"
        yield "not to the terminal", lambda: "zenburn" not in text(first)
        keys("key", "Escape")
        yield "Escape closes the themes", lambda: not theme.get_popover().get_visible()
        yield "and the terminal has the focus", self.in_terminal
        theme.popup()
        yield "the themes are listed", lambda: find(theme, Gtk.GridView) is not None
        grid = find(theme, Gtk.GridView)
        yield "all of them", lambda: grid.get_model().get_n_items() > 100
        tiles = [w for w in walk(grid) if isinstance(w, Gtk.DrawingArea)]
        yield "without names, but for the tooltips", lambda: tiles and all(t.get_tooltip_text() for t in tiles) \
            and find(grid, Gtk.Label) is None
        grid.emit("activate", 0)
        yield "a chosen theme closes the list", lambda: not theme.get_popover().get_visible()
        yield "and typing goes to the terminal", self.in_terminal

        # Snippets.
        snippets.menu.popup()
        yield "the snippets are shown", lambda: find(snippets.popover, Gtk.Button, label="New Snippet") is not None
        find(snippets.popover, Gtk.Button, label="New Snippet").emit("clicked")
        find(snippets.popover, Gtk.Entry, placeholder_text="Name").set_text("Draft")
        yield "the editor takes keys", lambda: self.focus_in(Gtk.Entry, snippets.popover)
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
        if window.get_display().get_screen().get_window_manager_name() != "unknown":
            window.fullscreen()
            yield from self.run_fullscreen(snippets, buttons)
        else:
            say("no window manager: full screen left out")
        yield from self.run_broadcast(first, broadcast)

    def run_fullscreen(self, snippets, buttons):
        window = self.window
        yield "the bars hide", lambda: window.is_fullscreen() and not snippets.menu.get_mapped()
        window.activate_action("win.plugin.snippets.show", None)
        yield "the snippets show in full screen", lambda: snippets.popover.get_mapped() and snippets.menu.get_mapped()
        yield "and take keys", lambda: self.focus_in(Gtk.SearchEntry, snippets.popover)
        keys("key", "Escape")
        yield "closed, the bars hide again", lambda: self.in_terminal() and not snippets.menu.get_mapped()
        window.activate_action("win.header-button.snippets", None)
        window.activate_action("win.plugin.snippets.show", None)
        yield "with its button hidden, too", lambda: self.focus_in(Gtk.SearchEntry, snippets.popover)
        keys("key", "Escape")
        yield "(closed again)", lambda: self.in_terminal() and not buttons["theme"].get_mapped()
        window.activate_action("win.header-button.snippets", None)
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
        # A stand-in for ssh, which goes by its file's name.
        ssh = os.path.join(Flickterm.get_config_dir("controls"), "ssh")
        with open(ssh, "w") as script:
            script.write("#!/bin/sh\nread line\n")
        os.chmod(ssh, 0o700)
        Flickterm.terminal_run_command(second, f"'{ssh}'")
        yield "ssh runs", lambda: Flickterm.terminal_get_program(second) == "ssh"
        broadcast.toggle.set_active(True)
        yield "it starts selected", lambda: set(broadcast.selected()) == {first, second}
        broadcast.toggle.set_active(False)
        Flickterm.terminal_run_command(second, "")
        yield "ssh ends", lambda: not Flickterm.terminal_is_busy(second)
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
        third = Flickterm.window_open_terminal(window, Flickterm.Place.TAB, None, None, None, None)
        yield "one opened meanwhile is selected", lambda: set(broadcast.selected()) == {first, third}
        Flickterm.terminal_close(third)
        yield "and gone from the list when it closes", lambda: broadcast.selected() == [first]
        broadcast.entry.grab_focus()
        yield "the command has the focus", lambda: window.get_focus() == broadcast.entry
        buffer = broadcast.entry.get_buffer()
        height = broadcast.send.get_height()
        whole = broadcast.send.measure(Gtk.Orientation.VERTICAL, -1)[0]   # with its padding
        yield "the bar is one line high", lambda: broadcast.bar.get_height() <= whole + 4
        buffer.set_text("one\ntwo\nthree")
        yield "it grows with the command", lambda: broadcast.bar.get_height() > whole + 10
        yield "its buttons do not", lambda: broadcast.send.get_height() == height
        buffer.set_text("")
        keys("type", "--delay", "30", "echo ")
        yield "it takes text", lambda: buffer.props.text == "echo "
        released = keys("key", "--delay", "60", "ctrl+shift+u", "4", "1", "Return")   # composes an A
        yield "Enter ends a composition", lambda: buffer.props.text == "echo A"
        yield "(Enter is released)", released
        keys("key", "Return")
        yield "and then sends", lambda: buffer.props.text == "" and "echo A" in text(first)
        yield "only where selected", lambda: "echo A" not in text(second)
