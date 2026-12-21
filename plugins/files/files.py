# SPDX-License-Identifier: GPL-3.0-or-later
"""flickterm's example plugin: a side panel listing the active terminal's
directory. Shows the plugin API (Flickterm 1): FlicktermWindowAddin's
load/unload, panels, the active directory, sending text."""

import gi

gi.require_version("Gtk", "4.0")
gi.require_version("Flickterm", "1")
from gi.repository import Flickterm, Gio, GLib, GObject, Gtk  # noqa: E402


class FilesAddin(GObject.Object, Flickterm.WindowAddin):
    def do_load(self, window):
        self.window = window
        self.directory = None
        self.files = Gtk.DirectoryList.new("standard::display-name,standard::type", None)
        sorter = Gtk.CustomSorter.new(self._compare, None)
        factory = Gtk.SignalListItemFactory()
        factory.connect("setup", lambda _f, item: item.set_child(Gtk.Label(xalign=0)))
        factory.connect("bind", self._bind)
        self.view = Gtk.ListView(model=Gtk.SingleSelection(model=Gtk.SortListModel(model=self.files, sorter=sorter)),
                                 factory=factory)
        self.view.connect("activate", self._activate)
        self.panel = Gtk.ScrolledWindow(child=self.view, width_request=220)
        Flickterm.window_add_panel(window, self.panel, "Files", "folder-symbolic", Flickterm.PanelPosition.LEFT)
        # Follow the active terminal's directory.
        self.timer = GLib.timeout_add_seconds(1, self._refresh)
        self._refresh()

    def do_unload(self, window):
        GLib.source_remove(self.timer)
        Flickterm.window_remove_panel(window, self.panel)

    def _refresh(self):
        directory = Flickterm.window_get_active_directory(self.window)
        if directory and directory != self.directory:
            self.directory = directory
            self.files.set_file(Gio.File.new_for_path(directory))
        return GLib.SOURCE_CONTINUE

    @staticmethod
    def _compare(a, b, _data):
        """Folders first, then by name."""
        key_a = (a.get_file_type() != Gio.FileType.DIRECTORY, a.get_display_name().casefold())
        key_b = (b.get_file_type() != Gio.FileType.DIRECTORY, b.get_display_name().casefold())
        return (key_a > key_b) - (key_a < key_b)

    def _bind(self, _factory, item):
        info = item.get_item()
        name = info.get_display_name()
        if info.get_file_type() == Gio.FileType.DIRECTORY:
            name += "/"
        item.get_child().set_label(name)

    def _activate(self, view, position):
        info = view.get_model().get_item(position)
        name = info.get_display_name()
        Flickterm.window_send_text(self.window, GLib.shell_quote(name) + " ")
