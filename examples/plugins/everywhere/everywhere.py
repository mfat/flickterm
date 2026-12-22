# SPDX-License-Identifier: GPL-3.0-or-later
"""An example plugin: a panel that runs a command in every terminal ticked.
Shows terminals as they come and go, their titles, and sending to the ones
chosen, whichever is active."""

import gi

gi.require_version("Gtk", "4.0")
gi.require_version("Flickterm", "1")
from gi.repository import Flickterm, GObject, Gtk, Pango  # noqa: E402


class EverywhereAddin(GObject.Object, Flickterm.WindowAddin):
    def do_load(self, window):
        self.window = window
        self.rows = {}   # terminal -> (check button, signal handler)
        self.entry = Gtk.Entry(placeholder_text="Command", hexpand=True)
        self.entry.connect("activate", self.on_run)
        run = Gtk.Button(label="Run")
        run.connect("clicked", self.on_run)
        bar = Gtk.Box(spacing=6)
        bar.append(self.entry)
        bar.append(run)
        self.list = Gtk.Box(orientation=Gtk.Orientation.VERTICAL)
        self.panel = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=6, margin_top=6, margin_bottom=6,
                             margin_start=6, margin_end=6)
        self.panel.append(bar)
        self.panel.append(self.list)
        self.add_panel(self.panel, "Run Everywhere", "view-grid-symbolic", Flickterm.PanelPosition.BOTTOM)
        self.add_action("focus", "Run a Command Everywhere", None, self.on_focus)

    def do_unload(self, window):
        # The panel goes by itself; handlers on the terminals do not.
        for terminal in list(self.rows):
            self.do_terminal_removed(window, terminal)

    def do_terminal_added(self, window, terminal):
        label = Gtk.Label(xalign=0, ellipsize=Pango.EllipsizeMode.END)
        check = Gtk.CheckButton(child=label, active=True)
        self.list.append(check)

        def update(*_args):
            label.set_label(Flickterm.terminal_get_title(terminal) or "")

        self.rows[terminal] = (check, terminal.connect("notify::title", update))
        update()

    def do_terminal_removed(self, window, terminal):
        check, handler = self.rows.pop(terminal, (None, None))
        if check is not None:
            terminal.disconnect(handler)
            self.list.remove(check)

    def on_focus(self, *_args):
        Flickterm.window_show_panel(self.window, self.panel, True)
        self.entry.grab_focus()

    def on_run(self, *_args):
        command = self.entry.get_text()
        if not command:
            return
        for terminal, (check, _handler) in self.rows.items():
            if check.get_active():
                Flickterm.terminal_run_command(terminal, command)
        self.entry.set_text("")
