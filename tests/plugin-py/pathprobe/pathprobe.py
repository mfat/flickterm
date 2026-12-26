# SPDX-License-Identifier: GPL-3.0-or-later
"""For tests/path_bar.py: the Path Bar plugin, used with real keys from inside
flickterm."""

import os
import sys
import threading
import time

import gi

gi.require_version("Gdk", "4.0")
gi.require_version("GdkX11", "4.0")
gi.require_version("Gtk", "4.0")
gi.require_version("Flickterm", "1")
from gi.repository import Flickterm, Gdk, GdkX11, Gio, GLib, GObject, Gtk  # noqa: E402,F401

BUSY = "cat is running. Folders open in a new tab."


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


class PathProbeAddin(GObject.Object, Flickterm.WindowAddin):
    def do_load(self, window):
        self.window = window
        self.steps = self.run()
        self.condition = next(self.steps)
        self.deadline = time.monotonic() + 20
        GLib.timeout_add(20, self.tick)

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
        self.deadline = time.monotonic() + 10
        return GLib.SOURCE_CONTINUE

    def terminals(self):
        return Flickterm.window_list_terminals(self.window)

    def active(self):
        return Flickterm.window_get_active_terminal(self.window)

    def in_terminal(self):
        return self.window.get_focus() is not None and self.window.get_focus() == self.active()

    def close_others(self, first):
        for terminal in self.terminals():
            if terminal != first:
                Flickterm.terminal_close(terminal)

    def run(self):
        window = self.window
        yield "the window is ready", lambda: window.is_active() and self.in_terminal() \
            and "$" in Flickterm.terminal_get_text(self.active())
        first = self.active()
        module = sys.modules["pathbar"]
        bar = window.flickterm_path_bar
        store = sys.modules["pathbar_menu"]
        with_folders = "folders" in sys.modules
        yield "the bar is there", bar.get_mapped
        yield from self.run_paths(module)

        top = os.path.join(GLib.get_home_dir(), "top")
        os.makedirs(os.path.join(top, "one", "deep", "deeper"))
        os.makedirs(os.path.join(top, "one", ".hidden"))
        os.makedirs(os.path.join(top, "two words"))
        where = lambda: Flickterm.terminal_get_directory(self.active())   # noqa: E731
        crumbs = lambda: [os.path.basename(c.path) for c in bar.crumbs.crumbs]   # noqa: E731
        crumb = lambda path: next(c for c in bar.crumbs.crumbs if c.path == path)   # noqa: E731
        go = lambda path: crumb(path).get_first_child().emit("clicked")   # noqa: E731
        arrow = lambda path: find(crumb(path), Gtk.MenuButton)   # noqa: E731
        rows = lambda popover: [w for w in walk(popover) if isinstance(w, Gtk.Button) and hasattr(w, "path")]   # noqa: E731
        names = lambda popover: [os.path.basename(w.path) for w in rows(popover)]   # noqa: E731
        here = lambda path: where() == path and bar.here == path   # noqa: E731
        deep = os.path.join(top, "one", "deep")
        home = [os.path.basename(path) for path in module.split(GLib.get_home_dir())]
        above = os.path.dirname(GLib.get_home_dir())

        Flickterm.terminal_run_command(first, f"cd {deep}")
        yield "it shows the way from the root", lambda: crumbs() == [*home, "top", "one", "deep"] \
            and bar.crumbs.now == len(home) + 2
        yield "the last one has an arrow, with a folder in it", lambda: arrow(deep).get_visible()
        go(top)
        yield "a click goes there", lambda: here(top)
        yield "in the same tab, with the keyboard", lambda: self.terminals() == [first] and self.in_terminal()
        yield "the way back stays", lambda: crumbs() == [*home, "top", "one", "deep"] and bar.crumbs.now == len(home)
        go(deep)
        yield "and leads back", lambda: here(deep) and bar.crumbs.now == len(home) + 2

        # An arrow's menu.
        menu = arrow(top)
        menu.popup()
        yield "an arrow lists the folders", lambda: names(menu.get_popover()) == ["one", "two words"]
        yield "the one on the way is marked", lambda: [r.get_parent().has_css_class("on-path")
                                                       for r in rows(menu.get_popover())] == [True, False]
        keys("key", "Escape")
        yield "Escape closes it", lambda: not menu.get_popover().get_visible() and self.in_terminal()
        menu.popup()
        yield "(listed again)", lambda: len(rows(menu.get_popover())) == 2
        rows(menu.get_popover())[1].emit("clicked")
        yield "a click in it goes there", lambda: here(os.path.join(top, "two words")) and self.in_terminal()
        yield "another way replaces the old", lambda: crumbs() == [*home, "top", "two words"]
        yield "an empty folder has no arrow", lambda: not arrow(os.path.join(top, "two words")).get_visible()
        for i in range(10):
            os.mkdir(os.path.join(top, f"more{i}"))
        menu = arrow(top)
        menu.popup()
        yield "many have a filter", lambda: isinstance(window.get_focus(), Gtk.Text) \
            and window.get_focus().is_ancestor(menu.get_popover())
        keys("type", "--delay", "20", "MORE7")
        yield "it finds one", lambda: names(menu.get_popover()) == ["more7"]
        keys("key", "Return")
        yield "Enter goes to it", lambda: here(os.path.join(top, "more7")) and self.in_terminal()

        # A new tab.
        yield "(drawn)", lambda: crumb(top).get_first_child().get_width() > 0
        next(c for c in crumb(top).get_first_child().observe_controllers() if isinstance(c, Gtk.GestureClick)
             and c.get_button() == Gdk.BUTTON_MIDDLE).emit("released", 1, 5, 5)
        yield "a middle click opens a new tab", lambda: len(self.terminals()) == 2 and here(top)
        yield "with a way of its own", lambda: crumbs() == [*home, "top"]
        self.close_others(first)
        yield "each tab has its own", lambda: self.active() == first and crumbs() == [*home, "top", "more7"]
        Flickterm.terminal_run_command(first, "cat")
        yield "it says what runs", lambda: bar.note.get_label() == BUSY
        go(top)
        yield "then a click opens a new tab, too", lambda: len(self.terminals()) == 2 and here(top)
        yield "where nothing runs", lambda: bar.note.get_label() == ""
        yield "the program got nothing", lambda: "cd " not in Flickterm.terminal_get_text(first).rsplit("cat", 1)[1]
        self.close_others(first)
        yield "(back in the first)", lambda: self.in_terminal() and bar.note.get_label() == BUSY
        Flickterm.terminal_send_input(first, GLib.Bytes.new(b"\x03"))
        yield "it says no more once that ends", lambda: bar.note.get_label() == ""

        # Typing a path.
        keys("key", "ctrl+shift+l")
        editing = lambda: bar.editor.get_mapped() and window.get_focus().is_ancestor(bar.entry)   # noqa: E731
        yield "a path can be typed", editing
        yield "it starts with this one", lambda: bar.entry.get_text() == "~/top/more7/"
        matches = lambda: [os.path.basename(r.path) for r in walk(bar.list) if isinstance(r, Gtk.ListBoxRow)]   # noqa: E731
        keys("type", "--delay", "20", "~/top/on")
        yield "it lists what fits", lambda: matches() == ["one"] and bar.matches.get_mapped()
        keys("key", "Tab")
        yield "Tab completes", lambda: bar.entry.get_text() == "~/top/one/" and matches() == ["deep"]
        keys("type", ".")
        yield "a dot shows the hidden ones", lambda: matches() == [".hidden"]
        keys("key", "BackSpace", "Return")
        yield "Enter goes to what is typed", lambda: here(os.path.join(top, "one")) and self.in_terminal()
        yield "and the bar is back", lambda: bar.browser.get_mapped() and not bar.matches.get_visible()
        keys("key", "ctrl+shift+l")
        yield "(typing again)", editing
        keys("type", "--delay", "20", "~/top/nowhere")
        yield "(typed)", lambda: bar.entry.get_text() == "~/top/nowhere"
        keys("key", "Return")
        yield "one that is not there says so", bar.problem.get_mapped
        keys("key", "ctrl+a")
        keys("type", "--delay", "20", "more7")
        yield "a name finds visited folders", lambda: matches() == ["more7"]
        keys("key", "ctrl+Return")
        yield "Ctrl+Enter opens a new tab", lambda: len(self.terminals()) == 2 and here(os.path.join(top, "more7"))
        self.close_others(first)
        yield "(closed, that one)", self.in_terminal
        keys("key", "ctrl+shift+l")
        yield "(typing once more)", editing
        keys("key", "Escape")
        yield "Escape leaves it", lambda: bar.browser.get_mapped() and self.in_terminal() and here(os.path.join(top, "one"))

        # The menu of a right click.
        bar.show_menu(crumb(top).get_first_child(), top)
        labels = lambda: [w.get_property("text") for w in walk(bar.menu) if w.get_css_name() == "modelbutton"]   # noqa: E731
        yield "a right click has a menu", lambda: bar.menu.get_mapped() and labels() == [
            "Open in New Tab", "Copy Path", "Add to Favorites", "Edit Path"]
        find(bar.menu, Gtk.Widget, css_name="modelbutton", text="Edit Path").activate()
        yield "Edit Path in it starts that", editing
        keys("key", "Escape")
        yield "(left)", self.in_terminal
        bar.copy(top)
        copied = []
        window.get_clipboard().read_text_async(None, lambda c, result: copied.append(c.read_text_finish(result)))
        yield "the path is copied", lambda: bar.note.get_label() == "Path copied" and copied == [top]

        # Favorite and recent folders.
        kept = store.read_folders
        one, two, more = (os.path.join(top, name) for name in ("one", "two words", "more7"))
        yield "visited folders are kept, the last one first", lambda: kept()["recent"] == [more, one, top, two, deep]
        menu = bar.favorites_menu.popover
        bar.star.activate()
        yield "the star lists them, with this one to add", lambda: menu.get_mapped() \
            and find(menu, Gtk.Label, label="Add").get_mapped() \
            and find(menu, Gtk.Label, label="Current Folder").get_mapped() and names(menu) == ["more7", "top", "two words", "deep"]
        bar.favorites_menu.here_button.emit("clicked")
        yield "Add makes this one a favorite", lambda: kept()["favorites"] == [one]
        yield "and the star shows it", lambda: bar.star.get_icon_name() == "starred-symbolic"
        menu.popdown()
        yield "(closed, the list)", lambda: not menu.get_visible() and self.in_terminal()
        window.activate_action("win.plugin.pathbar.show", None)
        yield "a command lists them, favorites first", lambda: menu.get_mapped() and names(menu) \
            == ["one", "more7", "top", "two words", "deep"]
        yield "with this one above", lambda: find(menu, Gtk.Label, label="Added").get_mapped() \
            and find(menu, Gtk.Label, label="~/top/one").get_mapped()
        stars = lambda title: [w for w in walk(menu) if isinstance(w, Gtk.Button) and w.get_tooltip_text() == title   # noqa: E731
                               and w.has_css_class("folder-act")]
        stars("Add to Favorites")[2].emit("clicked")
        yield "a recent one can be starred there", lambda: kept()["favorites"] == [one, two] \
            and names(menu) == ["one", "two words", "more7", "top", "deep"]
        stars("Remove from Favorites")[0].emit("clicked")
        yield "and this one taken off", lambda: kept()["favorites"] == [two] and bar.star.get_icon_name() == "non-starred-symbolic"
        forget = next(w for w in walk(menu) if isinstance(w, Gtk.Label) and w.get_label() == "Clear").get_parent()
        forget.emit("clicked")
        yield "the recent ones can be cleared", lambda: kept() == {"favorites": [two], "recent": []} and names(menu) == ["two words"]
        keys("key", "Escape")
        yield "Escape closes them", lambda: not menu.get_visible() and self.in_terminal()
        bar.star.popup()
        yield "(listed once more)", lambda: names(menu) == ["two words"]
        rows(menu)[0].emit("clicked")
        yield "a click goes there", lambda: here(two) and self.in_terminal()
        bar.star.popup()
        yield "(and again)", lambda: rows(menu)
        find(menu, Gtk.Button, tooltip_text="Open in New Tab").emit("clicked")
        yield "its button opens a new tab", lambda: len(self.terminals()) == 2 and here(two)
        self.close_others(first)
        yield "(back in the first tab)", self.in_terminal

        class Dialog:   # the desktop's, answered
            select_folder_finish = staticmethod(lambda _result: Gio.File.new_for_path(more))
        bar.favorites_menu.chosen(Dialog, None)
        yield "a chosen folder is a favorite, and listed", lambda: kept()["favorites"] == [two, more] \
            and menu.get_mapped() and names(menu) == ["two words", "more7"]
        menu.popdown()
        yield "(closed, the favorites)", self.in_terminal
        if with_folders:
            theirs = sys.modules["folders_menu"]
            yield "Folders has the same", lambda: theirs.read_folders() == kept() and theirs.STORE == store.STORE
            theirs.set_favorite(two, False)
            yield "a change there shows here", lambda: bar.star.get_icon_name() == "non-starred-symbolic"
            bar.toggle_favorite(bar.here)
            yield "and one here, there", lambda: two in theirs.read_folders()["favorites"]
        store.STORE.write_text("not folders")
        bar.star.popup()
        yield "what cannot be read is said", lambda: find(menu, Gtk.Label, label="Could not read your folders.") is not None
        menu.popdown()
        yield "(closed, unread)", self.in_terminal
        bar.toggle_favorite(bar.here)
        yield "and not overwritten", lambda: store.STORE.read_text() == "not folders" \
            and bar.note.get_label() == "Could not save your folders."
        store.STORE.unlink()
        Flickterm.terminal_run_command(first, "cd ../one")
        yield "(back in the first folder)", lambda: here(one)

        # One that is gone.
        gone = os.path.join(top, "one", "deep")
        Flickterm.terminal_run_command(first, "cd deep")
        yield "(in it)", lambda: here(gone)
        go(top)
        yield "(out of it)", lambda: here(top)
        os.rmdir(os.path.join(gone, "deeper"))
        os.rmdir(gone)
        go(gone)
        yield "a folder that is gone says so", lambda: bar.note.get_label() == "This folder is not there anymore."
        yield "and leaves the way", lambda: crumbs() == [*home, "top"]

        # One whose disk does not answer, as a network folder that is gone.
        # Waiting for it here would stop this probe too.
        stuck, answer, answered, is_dir = os.path.join(top, "stuck"), threading.Event(), [], os.path.isdir
        os.mkdir(stuck)

        def slow(path):
            if path != stuck:
                return is_dir(path)
            answer.wait()
            answered.append(path)
            return True

        def settled():
            """Once all that was queued before this has run."""
            done = []
            GLib.idle_add(lambda: done.append(True) and False, priority=GLib.PRIORITY_LOW)
            return lambda: bool(done)
        no_answer = "This folder is not answering."
        os.path.isdir, store.SLOW_MS = slow, 300
        try:
            bar.go(stuck)
            yield "a folder that does not answer is not waited for", lambda: bar.note.get_label() == no_answer \
                and here(top) and self.in_terminal()
            keys("key", "ctrl+shift+l")
            yield "(typing, with that one there)", editing
            keys("type", "--delay", "20", "~/top/stuck")
            yield "it can be typed", lambda: bar.entry.get_text() == "~/top/stuck" and matches() == ["stuck"]
            keys("key", "Return")
            yield "Enter says that it does not answer", lambda: bar.problem.get_mapped() \
                and bar.problem.get_label() == no_answer and editing()
            keys("key", "Escape")
            yield "(left, with nothing typed)", self.in_terminal
            store.set_favorite(stuck, True)
            bar.star.popup()
            yield "(listed, with that one)", lambda: menu.get_mapped() and "stuck" in names(menu)
            next(row for row in rows(menu) if row.path == stuck).emit("clicked")
            yield "the favorites say so too", lambda: (find(menu, Gtk.Label, label=no_answer) or menu).get_mapped() \
                and find(menu, Gtk.Label, label=no_answer) is not None
            menu.popdown()
            yield "(closed, those)", lambda: not menu.get_visible() and self.in_terminal()
            before = len(answered)
            answer.set()
            yield "(it answers at last)", lambda: len(answered) > before
            late = settled()
            yield "an answer that comes late goes nowhere", lambda: late() and here(top) and self.terminals() == [first]
        finally:
            answer.set()
            os.path.isdir, store.SLOW_MS = is_dir, 3000
        store.set_favorite(stuck, False)
        bar.go(stuck)
        yield "one that answers is gone to", lambda: here(stuck) and self.in_terminal()
        go(top)
        yield "(out of that one)", lambda: here(top)

        # Little room.
        far = os.path.join(top, *(f"a rather long name {i}" for i in range(9)))
        os.makedirs(far)
        Flickterm.terminal_run_command(first, f"cd '{far}'")
        yield "what does not fit is folded", lambda: here(far) and bar.crumbs.folded and bar.crumbs.folded[0] == 1
        yield "the root and this folder show", lambda: bar.crumbs.crumbs[0].get_child_visible() \
            and bar.crumbs.crumbs[-1].get_child_visible() and not bar.crumbs.crumbs[1].get_child_visible()
        yield "within the bar", lambda: bar.get_width() <= window.get_width() \
            and bar.crumbs.crumbs[-1].compute_bounds(bar)[1].get_width() > 60
        fold = find(bar.crumbs.fold, Gtk.MenuButton)
        fold.popup()
        yield "a menu has the others", lambda: names(fold.get_popover())[:len(home)] == [*home[1:], "top"]
        rows(fold.get_popover())[len(home) - 1].emit("clicked")
        yield "and goes to them", lambda: here(top) and self.in_terminal()
        yield "with the way back as far as it fits", lambda: bar.crumbs.crumbs[1].get_child_visible() \
            and not bar.crumbs.folded and not bar.crumbs.crumbs[-1].get_child_visible()
        go(above)
        yield "above home too", lambda: here(above) and bar.crumbs.now == len(home) - 2
        Flickterm.terminal_run_command(first, "cd /usr/share")
        yield "outside home too", lambda: [c.path for c in bar.crumbs.crumbs] \
            == ["/", "/usr", "/usr/share"]

        # A plugin's tab has no folder.
        page = Gtk.Label(label="A page")
        self.add_tab(page, "Page")
        yield "a plugin's tab has no bar", lambda: not bar.get_visible()
        Flickterm.window_remove_tab(window, page)
        yield "a terminal has it again", lambda: bar.get_mapped()

        # In full screen, with the bars hidden.
        if window.get_display().get_screen().get_window_manager_name() == "unknown":
            say("no window manager: full screen left out")
            return
        window.fullscreen()
        yield "the bar hides in full screen", lambda: window.is_fullscreen() and not bar.get_mapped()
        window.activate_action("win.plugin.pathbar.show", None)
        yield "the favorites show there", lambda: menu.get_mapped() and bar.get_mapped()
        keys("key", "Escape")
        yield "closed, the bar hides again", lambda: self.in_terminal() and not bar.get_mapped()
        window.activate_action("win.plugin.pathbar.edit", None)
        yield "a path can be typed there", lambda: editing() and bar.matches.get_mapped()
        keys("key", "Escape")
        yield "and left", lambda: self.in_terminal() and not bar.get_mapped()
        window.unfullscreen()
        yield "(out of full screen)", lambda: not window.is_fullscreen() and bar.get_mapped()

    def run_paths(self, m):
        yield "the way starts at the root", lambda: m.split("/", False) == ["/"] and m.split("/usr", False) == ["/", "/usr"]
        yield "Windows' at the drive", lambda: m.split("C:\\Users\\me", True) == ["C:\\", "C:\\Users", "C:\\Users\\me"]
        yield "a name that starts alike is another folder", lambda: not m.is_within("/home/me2", "/home/me", False) \
            and m.is_within("/x", "/", False) and m.is_within("c:/users/ME/x", "C:\\Users\\me", True)
        yield "typed paths are found from here", lambda: m.resolve("../x", "/a/b", "/h", False) == "/a/x" \
            and m.resolve("~/x", "/a", "/h", False) == "/h/x" and m.resolve("/y", "/a", "/h", False) == "/y" \
            and m.resolve("~\\x", "C:\\a", "C:\\h", True) == "C:\\h\\x"
        yield "and told from names", lambda: m.typed_folder("~/a/b", False) == ("~/a/", "b") \
            and m.typed_folder("name", False) is None and m.typed_folder("~", False) == ("~", "")
