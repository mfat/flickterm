# SPDX-License-Identifier: GPL-3.0-or-later
"""An example plugin: a tab with a text editor. Shows a tab opened by a
command (in the command palette, with keys, and in the menu), keys that work
only in the plugin's own widget, and a folder for what it keeps."""

import os

import gi

gi.require_version("Gtk", "4.0")
gi.require_version("Flickterm", "1")
from gi.repository import Flickterm, GObject, Gtk  # noqa: E402


class NotesAddin(GObject.Object, Flickterm.WindowAddin):
    def do_load(self, window):
        self.window = window
        self.view = None
        self.terminal = None   # the last one that was active
        self.path = os.path.join(Flickterm.get_config_dir("notes"), "notes.txt")
        self.add_action("open", "Open Notes", "<Control><Alt>n", self.on_open)
        self.add_menu_item(Flickterm.Menu.MAIN, "Notes", "open")

    def do_unload(self, window):
        self.save()   # Flickterm closes the tab and removes the command

    def do_tab_closed(self, window, widget):
        self.save()
        self.view = None

    def do_active_terminal_changed(self, window, terminal):
        if terminal is not None:   # None: the notes are in front
            self.terminal = terminal

    def on_open(self, *_args):
        if self.view is not None:
            self.view.grab_focus()
            return
        self.view = Gtk.TextView(monospace=True, top_margin=12, left_margin=12, right_margin=12)
        if os.path.exists(self.path):
            with open(self.path, encoding="utf-8") as notes:
                self.view.get_buffer().set_text(notes.read())
        # The widget with the focus gets its keys before Flickterm does.
        keys = Gtk.ShortcutController()
        keys.add_shortcut(Gtk.Shortcut.new(Gtk.ShortcutTrigger.parse_string("<Control>Return"),
                                           Gtk.CallbackAction.new(self.on_send)))
        self.view.add_controller(keys)
        self.scrolled = Gtk.ScrolledWindow(child=self.view)
        self.add_tab(self.scrolled, "Notes")
        self.view.grab_focus()

    def on_send(self, *_args):
        buffer = self.view.get_buffer()
        bounds = buffer.get_selection_bounds()
        if bounds:
            start, end = bounds
        else:
            start = buffer.get_iter_at_mark(buffer.get_insert())
            start.set_line_offset(0)
            end = start.copy()
            if not end.ends_line():
                end.forward_to_line_end()
        text = buffer.get_text(start, end, False)
        if self.terminal is not None and text:
            Flickterm.terminal_send_text(self.terminal, text)
        return True

    def save(self):
        if self.view is None:
            return
        buffer = self.view.get_buffer()
        with open(self.path, "w", encoding="utf-8") as notes:
            notes.write(buffer.get_text(buffer.get_start_iter(), buffer.get_end_iter(), False))
