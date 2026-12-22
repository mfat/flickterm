# SPDX-License-Identifier: GPL-3.0-or-later
"""An example plugin: every terminal's output, to a file each. Shows an
application addin (one for all windows, here what is shared and the
settings) beside a window addin, output watched, and a settings page."""

import json
import os
import time

import gi

gi.require_version("Adw", "1")
gi.require_version("Gtk", "4.0")
gi.require_version("Flickterm", "1")
from gi.repository import Adw, Flickterm, GLib, GObject, Gtk  # noqa: E402

logs = None   # the application addin, while the plugin is on


class SessionLogApp(GObject.Object, Flickterm.AppAddin):
    def do_load(self, app):
        global logs
        logs = self
        self.files = {}   # terminal -> file
        self.settings_path = os.path.join(Flickterm.get_config_dir("sessionlog"), "settings.json")
        self.folder = os.path.join(GLib.get_user_data_dir(), "flickterm", "logs")
        try:
            with open(self.settings_path, encoding="utf-8") as settings:
                self.folder = json.load(settings)["folder"]
        except (OSError, ValueError, KeyError):
            pass   # not set yet

    def do_unload(self, app):
        global logs
        logs = None
        for file in self.files.values():
            file.close()
        self.files = {}

    def do_create_preferences(self):
        group = Adw.PreferencesGroup(margin_top=12, margin_bottom=24, margin_start=12, margin_end=12)
        row = Adw.EntryRow(title="Folder", text=self.folder, show_apply_button=True)
        row.connect("apply", self.on_folder)
        group.add(row)
        return group

    def on_folder(self, row):
        self.folder = os.path.expanduser(row.get_text())
        with open(self.settings_path, "w", encoding="utf-8") as settings:
            json.dump({"folder": self.folder}, settings)

    # A terminal keeps its file when it moves to another window.

    def write(self, terminal, data):
        file = self.files.get(terminal)
        if file is None:
            os.makedirs(self.folder, mode=0o700, exist_ok=True)
            name = time.strftime("%Y-%m-%d %H.%M.%S") + f" {len(self.files) + 1}.log"
            file = self.files[terminal] = open(os.path.join(self.folder, name), "ab")
            os.chmod(file.name, 0o600)   # what is printed can be private
        file.write(data)
        file.flush()

    def end(self, terminal):
        file = self.files.pop(terminal, None)
        if file is not None:
            file.close()


class SessionLogAddin(GObject.Object, Flickterm.WindowAddin):
    def do_load(self, window):
        self.watches = {}   # terminal -> what watch_output() returned

    def do_terminal_added(self, window, terminal):
        self.watches[terminal] = self.watch_output(terminal, self.on_output)

    def do_terminal_removed(self, window, terminal):
        self.unwatch_output(self.watches.pop(terminal, 0))
        if Flickterm.terminal_get_window(terminal) is None:   # closed, not moved
            logs.end(terminal)

    def on_output(self, _addin, terminal, data, *_args):
        logs.write(terminal, data.get_data())
