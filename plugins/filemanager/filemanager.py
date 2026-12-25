# SPDX-License-Identifier: GPL-3.0-or-later
"""mfatfm (https://github.com/mfat/mfatfm) at the active terminal's folder:
in a tab, beside the terminal or under it. mfatfm and mfatsftp are copies, in
this folder (scripts/update-mfatfm.py)."""

import os
import sys

import gi

gi.require_version("Gtk", "4.0")
gi.require_version("Adw", "1")
gi.require_version("Flickterm", "1")
from gi.repository import Flickterm, GObject  # noqa: E402

TITLE = "File Manager"
BUSY = "Files are still being copied, moved or deleted. Closing will stop that."
PLACES = (
    ("open-tab", "Open File Manager in New Tab", Flickterm.Place.TAB),
    ("open-beside", "Open File Manager Beside Terminal", Flickterm.Place.SPLIT_RIGHT),
    ("open-under", "Open File Manager Under Terminal", Flickterm.Place.SPLIT_DOWN),
)
_view_class = None


def view_class():
    """mfatfm's view, made to fit in here. Loaded at the first use: turning
    the plugin on must not slow down Flickterm's start."""
    global _view_class
    if _view_class is not None:
        return _view_class
    folder = os.path.dirname(os.path.abspath(__file__))
    if folder in sys.path:
        sys.path.remove(folder)
    sys.path.insert(0, folder)   # these copies, before any that are installed
    from mfatfm import FileManagerView, Settings, use_settings

    settings = Settings(os.path.join(Flickterm.get_config_dir("filemanager"), "settings.json"))
    if settings.get("dual_pane") is None:
        settings.set("dual_pane", False)
    use_settings(settings)

    class View(FileManagerView):
        def __init__(self, folder, open_terminal, busy_changed):
            self._open_terminal_here = open_terminal
            super().__init__(left=folder, right=folder)
            # Its own window has this in the header bar.
            self.left_pane.toolbar.sort_split_button.get_parent().prepend(self.operations_button)
            add = self.operations_button.add

            def added(operation):
                add(operation)
                operation.connect("finished", lambda *_: busy_changed(self))
                busy_changed(self)

            self.operations_button.add = added

        def do_grab_focus(self):
            self.active_pane.focus_view()
            return True

        def _open_terminal(self, pane, path):
            if path and not pane.backend.is_remote:
                self._open_terminal_here(path)

    _view_class = View
    return View


class FileManagerAddin(GObject.Object, Flickterm.WindowAddin):
    def do_load(self, window):
        self.window, self.views = window, []
        for name, title, place in PLACES:
            self.add_action(name, title, None, lambda *_, place=place: self.open(place))
            self.add_menu_item(Flickterm.Menu.TERMINAL, title, name)

    def do_unload(self, window):
        for view in self.views:
            view.shutdown()
        self.views = []

    def do_tab_closed(self, window, view):
        if view in self.views:
            self.views.remove(view)
            view.shutdown()

    def open(self, place):
        folder = Flickterm.window_get_active_directory(self.window) or os.path.expanduser("~")
        view = view_class()(folder, self.open_terminal, self.busy_changed)
        self.views.append(view)
        if place == Flickterm.Place.TAB:
            self.add_tab(view, TITLE)
        else:
            self.add_split(view, TITLE, place)

    def open_terminal(self, folder):
        Flickterm.window_open_terminal(self.window, Flickterm.Place.TAB, None, folder, None, None)

    def busy_changed(self, view):
        if view in self.views:
            self.set_busy(view, BUSY if view.has_running_operations() else None)
