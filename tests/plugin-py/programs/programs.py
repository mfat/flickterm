# SPDX-License-Identifier: GPL-3.0-or-later
import os
from pathlib import Path
import shutil
import subprocess
import time

import gi
gi.require_version("Gtk", "4.0")
gi.require_version("Adw", "1")
gi.require_version("GdkX11", "4.0")
gi.require_version("Flickterm", "1")
from gi.repository import Adw, Flickterm, GdkX11, Gio, GLib, GObject, Gtk  # noqa: F401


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
        self.watch_program(["a-program-with-a-long-name"], "Long", self.long)
        GLib.timeout_add(50, self.tick)

    def sleep(self, addin, terminal, pid, session):
        self.token = session
        if terminal:
            self.action = self.add_program_command(session, "Mark", None, True, False, self.mark)

    def long(self, addin, terminal, pid, session):
        if terminal:
            self.add_program_command(session, "Mark", None, False, False, self.mark)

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

    def rows(self):
        """The open menu's: what each says beside its name, and its button."""
        found = {}
        for w in walk(self.menu("Vim").get_popover()):
            if isinstance(w, Gtk.Button) and w.get_mapped() and (w.get_action_name() or "").startswith("win.program."):
                texts = [x.get_label() for x in walk(w) if isinstance(x, Gtk.Label)]
                found[texts[0]] = (texts[-1], w)
        return found

    def marked(self):
        return [name for name, (_, row) in self.rows().items() if row.get_state_flags() & Gtk.StateFlags.SELECTED]

    def full_screen(self):
        """There is no window manager here: xprop says what one would."""
        window = self.window
        if not shutil.which("xprop"):
            return
        xid = str(window.get_surface().get_xid())
        view = self.buttons()[0].get_ancestor(Adw.ToolbarView)

        def state(value):
            subprocess.run(["xprop", "-id", xid, "-f", "_NET_WM_STATE", "32a", "-set", "_NET_WM_STATE", value], check=True)

        def pointer(y):
            y += window.get_surface_transform().y   # the frame, which can stay in full screen
            subprocess.run(["xdotool", "mousemove", "--window", xid, "200", str(int(y))], check=True)

        state("_NET_WM_STATE_FULLSCREEN")
        yield "full screen", window.is_fullscreen
        height = window.get_height()
        pointer(height // 2)
        yield "full screen hides the bar", lambda: not view.get_reveal_bottom_bars()
        pointer(window.get_surface().get_height() - window.get_surface_transform().y - 1)   # the very edge
        yield "bottom edge shows only the bar", lambda: view.get_reveal_bottom_bars() and not view.get_reveal_top_bars()
        bar = self.buttons()[0].get_ancestor(Gtk.ScrolledWindow).get_parent()
        yield "the bar is in", lambda: bar.compute_bounds(window)[1].get_y() + bar.get_height() <= height
        pointer(height - bar.get_height() // 2)
        # The pointer has arrived once the button under it is the one it is over.
        yield "the bar stays under the pointer", lambda: view.get_reveal_bottom_bars() and any(
            w.get_state_flags() & Gtk.StateFlags.PRELIGHT for w in walk(bar))
        pointer(height // 2)
        yield "the bar goes again", lambda: not view.get_reveal_bottom_bars()
        pointer(1)
        yield "top edge shows the header", lambda: view.get_reveal_top_bars() and not view.get_reveal_bottom_bars()
        state("_NET_WM_STATE_FOCUSED")
        yield "back from full screen", lambda: not window.is_fullscreen() and view.get_reveal_bottom_bars()

    def vim_action(self, label):
        """What the menu has under that name."""
        button = self.menu("Vim")
        section = button and button.get_menu_model().get_item_link(0, Gio.MENU_LINK_SECTION)
        for i in range(section.get_n_items() if section else 0):
            if section.get_item_attribute_value(i, "label").get_string() == label:
                name = section.get_item_attribute_value(i, "action").get_string()
                return self.window.lookup_action(name.removeprefix("win."))
        return None

    def vim_menu(self, shell, send):
        """The commands only the menu has. Vim writes what it is doing to a file,
        put in place whole: one read while it is written would be empty."""
        home = Path(os.environ["HOME"])
        one, two, seen = home / "one", home / "two", home / "seen"
        one.write_text("cat\ndog\ncat\n")
        two.write_text("bird\n")
        with (home / ".vimrc").open("a") as vimrc:
            vimrc.write('''
func Seen(timer)
  call writefile([join([expand('%:t'), line('.'), winnr('$'), winnr(), mode(), v:hlsearch])], $HOME .. '/seen.new')
  call rename($HOME .. '/seen.new', $HOME .. '/seen')
endfunc
call timer_start(50, 'Seen', {'repeat': -1})
''')

        def can(label):
            action = self.vim_action(label)
            return action is not None and action.get_enabled()

        def run(label):
            self.vim_action(label).activate(None)

        def sees(text):
            return seen.exists() and seen.read_text().strip() == text

        Flickterm.terminal_run_command(shell, 'cd; vim -N -i NONE one two')
        yield "menu commands", lambda: can("Quit") and can("Next Buffer") and sees("one 1 1 1 n 1")
        yield "nothing to do", lambda: not any(can(label) for label in (
            "Write and Quit", "Next Match", "Previous Match", "No Highlight Search", "Next Window", "Yank"))
        run("Search")
        yield "search prompt", lambda: not can("Search") and seen.read_text().split()[4] == "c"
        send(b"cat\r")
        yield "searched", lambda: can("Next Match") and can("No Highlight Search") and sees("one 3 1 1 n 1")
        run("No Highlight Search")
        yield "highlighting cleared", lambda: not can("No Highlight Search") and can("Previous Match") and (
            sees("one 3 1 1 n 0"))
        run("Previous Match")
        yield "previous match", lambda: can("Next Match") and sees("one 1 1 1 n 1")
        run("Next Match")
        yield "next match", lambda: can("Next Buffer") and sees("one 3 1 1 n 1")
        run("Next Buffer")
        yield "next file", lambda: can("Next Buffer") and sees("two 1 1 1 n 1")
        run("Next Buffer")
        yield "first file again", lambda: can("Split") and seen.read_text().startswith("one ")
        run("Split")
        yield "split", lambda: can("Next Window") and seen.read_text().split()[2:4] == ["2", "1"]
        run("Next Window")
        yield "next window", lambda: can("Quit") and seen.read_text().split()[2:4] == ["2", "2"]
        run("Quit")
        yield "window closed", lambda: can("Quit") and not can("Next Window")
        run("Select All")
        yield "all selected", lambda: seen.read_text().split()[4] == "V" and not can("Quit")
        if self.vim_action("Yank"):
            yield "can copy", lambda: can("Yank")
            run("Yank")
            yield "copied", lambda: can("Put") and not can("Yank")
            run("Put")
            yield "pasted", lambda: can("Write and Quit")
        else:
            print("no clipboard in this Vim", flush=True)
            send(b"\x1bggyGP")
            yield "changed", lambda: can("Write and Quit")
        run("Quit")
        yield "close keeps unsaved changes", lambda: can("Quit") and (
            "E37" in Flickterm.terminal_get_text(shell) and one.read_text() == "cat\ndog\ncat\n")
        run("Write and Quit")
        yield "saved and closed", lambda: not self.menu("Vim") and one.read_text() == "cat\ndog\ncat\n" * 2

    def run(self):
        window = self.window
        self.count = 0
        yield "ready", lambda: window.is_active() and Flickterm.window_get_active_terminal(window)
        shell = Flickterm.window_get_active_terminal(window)
        job = Flickterm.window_open_terminal(window, Flickterm.Place.SPLIT_RIGHT,
                                             ["sleep", "60"], None, None, None)
        yield "header only by default", lambda: self.menu("Sleeper") and not self.buttons()
        app = window.get_application()
        app.activate_action("program-controls", GLib.Variant("s", "both"))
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
        yield from self.full_screen()
        app.activate_action("program-controls", GLib.Variant("s", "both"))
        Flickterm.terminal_close(job)
        yield "closed", lambda: not self.menu("Sleeper") and Flickterm.window_get_active_terminal(window) == shell
        program = Path(os.environ["HOME"]) / "a-program-with-a-long-name"
        shutil.copy("/bin/sh", program)   # not sleep: it can be one program with many names
        job = Flickterm.window_open_terminal(window, Flickterm.Place.SPLIT_RIGHT,
                                             [str(program), "-c", "read line"], None, None, None)
        yield "long program name", lambda: self.menu("Long")
        Flickterm.terminal_close(job)
        yield "long name closed", lambda: not self.menu("Long")
        if not os.environ.get("TEST_VIM"):
            return

        def send(keys):
            Flickterm.terminal_send_input(shell, GLib.Bytes.new(keys))

        from vimcontrols import VimSetup
        companion = Path(os.environ["HOME"]) / ".vim/plugin/flickterm.vim"
        yield "set up when turned on", companion.is_file
        current = companion.read_bytes()
        companion.write_text("mine")
        VimSetup().do_load(app)
        yield "someone else's file is kept", lambda: companion.read_text() == "mine"
        companion.write_bytes(current + b'" older')
        VimSetup().do_load(app)
        yield "older companion updated", lambda: companion.read_bytes() == current
        VimSetup().do_unload(app)
        done = []
        GLib.idle_add(lambda: done.append(True), priority=GLib.PRIORITY_LOW)
        yield "kept when only quitting", lambda: done and companion.is_file()
        # Vim's settings among the others': Vim then looks for plugins there, not in ~/.vim.
        config = Path(os.environ["XDG_CONFIG_HOME"]) / "vim"
        moved = config / "plugin/flickterm.vim"
        config.mkdir(parents=True)
        (config / "vimrc").write_text("set hlsearch\n")
        VimSetup().do_load(app)
        yield "set up where Vim's settings are", lambda: moved.is_file() and moved.read_bytes() == current and (
            not companion.exists())
        if os.environ.get("TEST_VIM_XDG"):
            Flickterm.terminal_run_command(shell, 'vim -N -i NONE "$HOME/there"')
            yield "Vim finds it there", lambda: self.menu("Vim") and len(self.buttons()) == 4
            send(b":q!\r")
            yield "shell after that Vim", lambda: not self.menu("Vim") and not self.buttons()
        else:
            print("this Vim has its settings in one place only", flush=True)
        (config / "vimrc").unlink()
        VimSetup().do_load(app)
        yield "and in Vim's own folder again", lambda: companion.is_file() and companion.read_bytes() == current and (
            not moved.exists())
        # A clipboard of our own, where Vim can have one without a display's.
        (Path(os.environ["HOME"]) / ".vimrc").write_text('''
if has('clipboard_provider')
  let g:clip = ['', 'v']
  func Copy(reg, type, lines)
    let g:clip = [a:lines, a:type]
  endfunc
  let v:clipproviders['test'] = {'available': {-> v:true},
        \\ 'copy': {'+': function('Copy'), '*': function('Copy')},
        \\ 'paste': {'+': {reg -> [g:clip[1], g:clip[0]]}, '*': {reg -> [g:clip[1], g:clip[0]]}}}
  set clipmethod=test
endif
set hlsearch
''')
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
        yield from self.vim_menu(shell, send)
        Flickterm.terminal_run_command(shell, 'vim -N -i NONE "$HOME/notes"')
        yield "new Vim session", lambda: self.menu("Vim") and len(self.buttons()) == 4
        yield "keys as tooltips", lambda: [b.get_tooltip_text() for b in self.buttons()] == [
            ":w", "u", "CTRL-R", ":set nu!"]
        yield "can turn numbers on", lambda: self.vim_action("Number").get_enabled()
        self.menu("Vim").popup()
        yield "keys in the menu", lambda: self.rows().get("Write", (None,))[0] == ":w" and (
            self.rows()["Yank" if self.vim_action("Yank") else "Quit"][0] in ('"+y', ":q"))
        yield "first row marked", lambda: self.marked() == ["Quit"]
        subprocess.run(["xdotool", "key", "Down"], check=True)
        yield "arrow keys move the mark", lambda: self.marked() == ["Select All"]
        self.rows()["Number"][1].emit("clicked")
        yield "a click acts and closes the menu", lambda: not self.menu("Vim").get_active() and (
            self.vim_action("Number").get_state().get_boolean() and self.vim_action("Number").get_enabled())
        window.activate_action("win.command-palette", None)
        yield "keys in the palette", lambda: isinstance(window.get_focus(), Gtk.Text) and any(
            isinstance(w, Gtk.Label) and w.get_label() == ":noh" for w in walk(window))
        window.get_visible_dialog().close()
        yield "palette closed", lambda: window.get_visible_dialog() is None
        self.menu("Vim").popup()
        yield "open menu", lambda: self.menu("Vim").get_active()
        settings = Gio.Settings.new("io.github.mfat.flickterm")
        settings.set_strv("enabled-plugins", ["programs"])
        yield "unload with open menu", lambda: not self.menu("Vim") and not self.buttons()
        yield "companion removed when turned off", lambda: not companion.exists()
