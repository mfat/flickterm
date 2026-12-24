# SPDX-License-Identifier: GPL-3.0-or-later
import os
from pathlib import Path
import time

import gi
gi.require_version("Gtk", "4.0")
gi.require_version("Flickterm", "1")
from gi.repository import Flickterm, Gio, GLib, GObject, Gtk


def walk(widget):
    yield widget
    child = widget.get_first_child()
    while child:
        yield from walk(child)
        child = child.get_next_sibling()


class Programs(GObject.Object, Flickterm.WindowAddin):
    def do_load(self, window):
        self.window = window
        self.steps = self.run()
        self.name, self.test = next(self.steps)
        self.deadline = time.monotonic() + 10
        self.watch_program(["sleep"], "Sleeper", self.sleep)
        GLib.timeout_add(50, self.tick)

    def sleep(self, addin, terminal, pid, session):
        self.token = session
        if terminal:
            self.action = self.add_program_command(session, "Mark", None, True, False, self.mark)

    def mark(self, addin):
        self.count += 1

    def tick(self):
        try:
            if not self.test():
                if time.monotonic() < self.deadline:
                    return True
                raise TimeoutError(self.name)
            print("probe ok:", self.name, flush=True)
            self.name, self.test = next(self.steps)
            self.deadline = time.monotonic() + 5
            return True
        except StopIteration:
            pass
        except Exception as error:
            print(Flickterm.terminal_get_text(Flickterm.window_get_active_terminal(self.window))[-1200:])
            print("probe FAIL:", self.name, repr(error), flush=True)
        print("probe done", flush=True)
        return False

    def menu(self, title):
        return next((w for w in walk(self.window) if isinstance(w, Gtk.MenuButton)
                     and w.get_label() == title and w.get_mapped()), None)

    def buttons(self):
        return [w for w in walk(self.window) if isinstance(w, Gtk.Button)
                and (w.get_action_name() or "").startswith("win.program.") and w.get_mapped()]

    def run(self):
        window = self.window
        self.count = 0
        yield "ready", lambda: window.is_active() and Flickterm.window_get_active_terminal(window)
        shell = Flickterm.window_get_active_terminal(window)
        job = Flickterm.window_open_terminal(window, Flickterm.Place.SPLIT_RIGHT,
                                             ["sleep", "60"], None, None, None)
        yield "direct launch", lambda: self.menu("Sleeper") and self.buttons()
        old = self.action
        token = self.token
        self.buttons()[0].emit("clicked")
        yield "button invokes action", lambda: self.count == 1
        Flickterm.terminal_focus(shell)
        old.activate(None)
        yield "stale action rejected", lambda: not self.menu("Sleeper") and self.count == 1
        yield "expired token", lambda: self.add_program_command(token, "Old", None, True, False, self.mark) is None
        Flickterm.terminal_focus(job)
        yield "new session", lambda: self.menu("Sleeper") and self.action != old
        app = window.get_application()
        app.activate_action("program-controls", GLib.Variant("s", "header"))
        yield "header only", lambda: self.menu("Sleeper") and not self.buttons()
        app.activate_action("program-controls", GLib.Variant("s", "hidden"))
        yield "hidden", lambda: not self.menu("Sleeper") and not self.buttons()
        window.activate_action("win.command-palette", None)
        yield "palette opened", lambda: isinstance(window.get_focus(), Gtk.Text)
        entry = window.get_focus()
        entry.set_text("Sleeper")
        entry.emit("activate")
        yield "palette with controls hidden", lambda: self.count == 2
        app.activate_action("program-controls", GLib.Variant("s", "bottom"))
        yield "bottom only", lambda: self.menu("Sleeper") and self.buttons()
        app.activate_action("program-controls", GLib.Variant("s", "both"))
        Flickterm.terminal_close(job)
        yield "closed", lambda: not self.menu("Sleeper") and Flickterm.window_get_active_terminal(window) == shell
        if not os.environ.get("TEST_VIM"):
            return

        def send(keys):
            Flickterm.terminal_send_input(shell, GLib.Bytes.new(keys))

        from vimcontrols import VimSetup
        preferences = VimSetup().do_create_preferences()
        setup = preferences.get_last_child()
        companion = Path(os.environ["HOME"]) / ".vim/plugin/flickterm.vim"
        setup.emit("clicked")
        yield "setup", lambda: companion.is_file()
        path = Path(os.environ["HOME"]) / "notes"
        path.write_text("one\n")
        Flickterm.terminal_run_command(shell, 'vim -N -i NONE "$HOME/notes"')
        yield "Vim connected", lambda: self.menu("Vim") and len(self.buttons()) == 4
        send(b"A two")
        yield "Insert mode", lambda: all(not b.is_sensitive() for b in self.buttons())
        send(b"\x1b")
        yield "Normal mode", lambda: self.buttons()[0].is_sensitive()
        self.buttons()[0].emit("clicked")
        yield "saved", lambda: path.read_text() == "one two\n" and self.buttons()[1].is_sensitive()
        self.buttons()[1].emit("clicked")
        yield "undo", lambda: self.buttons()[2].is_sensitive()
        self.buttons()[2].emit("clicked")
        yield "redo", lambda: self.buttons()[1].is_sensitive() and not self.buttons()[0].is_sensitive()
        self.buttons()[3].emit("clicked")
        yield "toggle", lambda: self.buttons()[3].get_active() and self.buttons()[3].is_sensitive()
        other = Flickterm.window_open_terminal(window, Flickterm.Place.SPLIT_RIGHT, None, None, None, None)
        yield "shell split", lambda: not self.menu("Vim")
        Flickterm.terminal_focus(shell)
        yield "reconnected", lambda: self.menu("Vim") and self.buttons()[3].get_active()
        Flickterm.terminal_close(other)
        send(b":file missing-folder/notes\rA more\x1b")
        yield "another edit", lambda: self.buttons()[0].is_sensitive()
        self.buttons()[0].emit("clicked")
        yield "failed save keeps edits", lambda: self.buttons()[0].is_sensitive() and (
            "E212" in Flickterm.terminal_get_text(shell) and path.read_text() == "one two\n")
        send(b":q!\r")
        yield "shell after Vim", lambda: not self.menu("Vim") and not self.buttons()
        Flickterm.terminal_run_command(shell, 'vim -N -i NONE "$HOME/notes"')
        yield "new Vim session", lambda: self.menu("Vim") and len(self.buttons()) == 4
        self.menu("Vim").popup()
        yield "open menu", lambda: self.menu("Vim").get_active()
        settings = Gio.Settings.new("io.github.mfat.flickterm")
        settings.set_strv("enabled-plugins", ["programs"])
        yield "unload with open menu", lambda: not self.menu("Vim") and not self.buttons()
        setup.emit("clicked")
        yield "removed companion", lambda: not companion.exists()
