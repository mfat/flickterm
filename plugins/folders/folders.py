# SPDX-License-Identifier: GPL-3.0-or-later
"""Recent and favorite folders, shared by all windows; a click goes to one in
the current tab."""

import gi

gi.require_version("Gtk", "4.0")
gi.require_version("Flickterm", "1")
from gi.repository import Flickterm, GObject, Gtk

from folders_menu import FoldersMenu, remember


class FoldersAddin(GObject.Object, Flickterm.WindowAddin):
    def do_load(self, window):
        self.window = window
        self.seen = {}   # the last folder of each terminal
        self.button = Gtk.MenuButton(icon_name="flickterm-folder-symbolic", tooltip_text="Folders")
        self.menu = FoldersMenu(window, self.button, self.go)
        self.add_start_button(self.button)
        self.add_action("show", "Show Folders", None, lambda *_: self.button.popup())

    def do_unload(self, window):
        self.menu.close()
        self.window = None

    def do_active_directory_changed(self, window, directory):
        terminal = Flickterm.window_get_active_terminal(window)
        # Only where a terminal goes, not each look at another tab.
        if terminal is None or not directory or self.seen.get(terminal) == directory:
            return
        self.seen[terminal] = directory
        remember(directory)

    def do_terminal_removed(self, window, terminal):
        self.seen.pop(terminal, None)

    def go(self, path):
        terminal = Flickterm.window_get_active_terminal(self.window)
        # Where a program runs, a command for the shell would go to it.
        if terminal is None or not Flickterm.terminal_change_directory(terminal, path):
            Flickterm.window_open_terminal(self.window, Flickterm.Place.TAB, None, path, None, None)
