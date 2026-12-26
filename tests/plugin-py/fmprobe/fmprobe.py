# SPDX-License-Identifier: GPL-3.0-or-later
"""For tests/file_manager.py and file_manager_ssh.py: opens the File Browser plugin in each place
through its commands, looks at what is there, and closes it every way."""

import itertools
import os
import subprocess
import time

import gi

gi.require_version("Adw", "1")
gi.require_version("Gtk", "4.0")
gi.require_version("Flickterm", "1")
from gi.repository import Adw, Flickterm, GLib, GObject, Graphene, Gtk  # noqa: E402

DIR = os.environ["PROBE_DIR"]
PATIENCE = float(os.environ.get("PROBE_PATIENCE", 30))   # a busy machine can take 12 s to paint


def say(text):
    print(f"probe {text}", flush=True)


def find(widget, name):
    """The widgets of a type, by its name, below @widget."""
    found = [widget] if type(widget).__name__ == name or widget.get_css_name() == name else []
    child = widget.get_first_child()
    while child is not None:
        found += find(child, name)
        child = child.get_next_sibling()
    return found


class ProbeAddin(GObject.Object, Flickterm.WindowAddin):
    started = False

    def do_load(self, window):
        self.window, self.closed = window, []
        if not ProbeAddin.started:
            ProbeAddin.started = True
            self.steps = self.run_ssh() if "PROBE_SSH" in os.environ else self.run()
            self.condition = next(self.steps)
            self.deadline = time.monotonic() + PATIENCE
            # After the application's own work: looking through all widgets
            # takes longer than 20 ms, and would leave it no time.
            GLib.timeout_add(20, self.tick, priority=GLib.PRIORITY_LOW)

    def do_tab_closed(self, window, widget):
        self.closed.append(widget)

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
        except Exception as error:
            say(f"FAIL: after {name}: {error!r}")
            say("done")
            return GLib.SOURCE_REMOVE
        self.deadline = time.monotonic() + PATIENCE
        return GLib.SOURCE_CONTINUE

    def views(self):
        return find(self.window, "View")

    def menu_labels(self, model):
        labels = []
        for i in range(model.get_n_items()):
            section = model.get_item_link(i, "section") or model.get_item_link(i, "submenu")
            label = model.get_item_attribute_value(i, "label", None)
            labels += self.menu_labels(section) if section else [label.get_string().replace("_", "")] if label else []
        return labels

    def go(self, action, value=None):
        self.window.activate_action(f"win.{action}", value)

    def answer(self, response):
        dialog = self.window.get_visible_dialog()
        dialog.set_close_response(response)
        dialog.force_close() if response == "close" else dialog.close()

    def shows_folder(self, view):
        return view.left_pane.current_path == DIR and "inside.txt" in [e.name for e in view.left_pane._entries]

    def split(self, view):
        return view.get_ancestor(Gtk.Paned)

    def near_half(self, paned, orientation):
        size = paned.get_width() if orientation == Gtk.Orientation.HORIZONTAL else paned.get_height()
        return size > 0 and abs(paned.get_position() - min(size // 2, paned.props.max_position)) <= 1

    # With the mouse, by xdotool.

    def mouse(self, *what):
        subprocess.Popen(["xdotool", *map(str, what)])

    def nudge(self, x, y):
        """A step of the pointer, waited for. Not yet what is looked for."""
        subprocess.run(["xdotool", "mousemove", str(x), str(y)])
        return False

    def place(self, widget):
        """The middle of @widget on the screen."""
        ok, point = widget.compute_point(self.window, Graphene.Point().init(widget.get_width() / 2, widget.get_height() / 2))
        x, y = self.window.get_surface_transform()
        found = subprocess.run(["xdotool", "search", "--onlyvisible", "--class", "flickterm", "getwindowgeometry",
                                "--shell"], capture_output=True, text=True).stdout
        at = dict(line.split("=") for line in found.split())
        return int(int(at["X"]) + x + point.x), int(int(at["Y"]) + y + point.y)

    def controllers(self, widget, kind):
        found = widget.observe_controllers()
        return [c for c in (found.get_item(i) for i in range(found.get_n_items())) if isinstance(c, kind)]

    def drag(self, view, name, terminal):
        """Steps: the file @name of @view, to @terminal."""
        rows = lambda: [w for w in find(view.left_pane, "label") + find(view.left_pane, "Box") + find(view.left_pane, "box")   # noqa: E731
                        if self.controllers(w, Gtk.DragSource) and getattr(w, "drag_position", None) is not None
                        and w.get_mapped() and view.left_pane._entries[w.drag_position].name == name]
        yield f"{name} is in the list", rows
        row = rows()[0]
        source, target = self.controllers(row, Gtk.DragSource)[0], self.controllers(terminal, Gtk.DropTarget)[0]
        (x, y), (to_x, to_y) = self.place(row), self.place(terminal)
        # One thing at a time, each once GTK has seen the one before.
        self.mouse("mousemove", x, y)
        yield "the pointer is on it", lambda: row.get_state_flags() & Gtk.StateFlags.PRELIGHT
        self.mouse("mousedown", 1)
        yield "it is pressed", lambda: source.is_active()
        away = iter(range(10, 60, 5))
        yield "the drag begins", lambda: source.get_drag() is not None or self.nudge(x - next(away, 60), y)
        there = itertools.cycle((0, 4))
        yield "the terminal takes it", lambda: target.get_current_drop() is not None or self.nudge(to_x + next(there), to_y)
        self.mouse("mouseup", 1)
        yield "it ends", lambda: source.get_drag() is None

    def run(self):
        window, fm = self.window, "plugin.filemanager."
        active = lambda: Flickterm.window_get_active_terminal(window)   # noqa: E731
        focus = lambda: window.get_focus()   # noqa: E731
        yield "a terminal in the folder", lambda: active() and Flickterm.window_get_active_directory(window) == DIR
        first = active()
        tabs = first.get_ancestor(Adw.TabView)

        if os.environ.get("PROBE_QUIT"):
            self.go(fm + "open-beside")
            yield "it is open when flickterm quits", lambda: len(self.views()) == 1 and self.shows_folder(self.views()[0])
            self.go(fm + "open-tab")   # a tab closes in a way of its own
            yield "and one in a tab", lambda: len(self.views()) == 2 and tabs.get_n_pages() == 2
            if os.environ["PROBE_QUIT"] == "busy":
                from mfatfm.operations import Operation
                self.views()[1].operations_button.add(Operation("Copying", 1))
                self.window.close()
                yield "at work, closing the window asks", lambda: self.window.get_visible_dialog() is not None
                say("done")
                self.answer("close")
                return
            say("done")
            self.window.activate_action("app.quit", None)
            return

        # In the right-click menu, next to the splits and worded as they are.
        self.mouse("mousemove", *self.place(first), "click", 3)
        labels = lambda: self.menu_labels(first.get_property("context-menu-model"))   # noqa: E731
        yield "its commands are in the menu", lambda: "Split Right (File Browser)" in labels()
        splits = ["Split Left", "Split Right", "Split Up", "Split Down", "Split Left (File Browser)", "Split Right (File Browser)",
                  "Split Up (File Browser)", "Split Down (File Browser)", "New Tab (File Browser)"]
        after = labels().index(splits[0])
        yield "after the splits", lambda: labels()[after:after + 9] == splits
        main = next(ls for ls in (self.menu_labels(b.get_popover().get_menu_model()) for b in find(window, "MenuButton")
                               if hasattr(b.get_popover(), "get_menu_model") and b.get_popover().get_menu_model()) if splits[0] in ls)
        yield "in the main menu, too", lambda: main[main.index(splits[0]):][:9] == splits
        popover = [w for w in find(window, "PopoverMenu") if w.get_mapped()]
        for menu in popover:
            menu.popdown()
        yield "the menu closes", lambda: focus() == first

        for name, orientation in (("beside", Gtk.Orientation.HORIZONTAL), ("under", Gtk.Orientation.VERTICAL)):
            self.go(fm + "open-" + name)
            yield f"{name}: it opens in the terminal's tab", lambda: len(self.views()) == 1 and tabs.get_n_pages() == 1
            view = self.views()[0]
            yield f"{name}: on that side", lambda: self.split(view).get_orientation() == orientation \
                and view.is_ancestor(self.split(view).get_end_child()) \
                and first.is_ancestor(self.split(view).get_start_child())
            yield f"{name}: with the terminal's folder", lambda: self.shows_folder(view)
            yield f"{name}: one pane", lambda: view.left_pane.get_mapped() and not view.right_pane.get_mapped()
            yield f"{name}: it has the keyboard", lambda: focus() is not None and focus().is_ancestor(view)
            yield f"{name}: the terminal is still the active one", lambda: active() == first
            # Half each, or as near as what the file manager needs allows.
            yield f"{name}: the terminal keeps its half", lambda: self.near_half(self.split(view), orientation)
            print(f"probe shown {name}", flush=True)
            yield f"{name}: the picture is taken", lambda: os.path.exists(os.path.join(DIR, "..", f"seen-{name}"))
            if name == "beside":
                yield from self.drag(view, "it's here.txt", first)
                quoted = "'" + os.path.join(DIR, "it") + "'\\''s here.txt' "
                yield "dragged to the terminal, its path is typed there", \
                    lambda: quoted.strip() in Flickterm.terminal_get_text(first).replace("\n", "")
                yield "which has the keyboard", lambda: focus() == first
                Flickterm.terminal_send_input(first, GLib.Bytes.new(b"\x15"))   # the line is empty again
                view.grab_focus()
            self.go("focus", GLib.Variant("s", "left" if name == "beside" else "up"))
            yield f"{name}: the keyboard moves to the terminal", lambda: focus() == first
            dimmed = lambda w: next(p for p in find(w.get_ancestor(Gtk.Overlay).get_parent(), "DrawingArea")   # noqa: E731
                                    if p.has_css_class("pane-dim")).get_visible()
            yield f"{name}: it is dimmed then, not the terminal", lambda: dimmed(view) and not dimmed(first)
            self.go("focus", GLib.Variant("s", "right" if name == "beside" else "down"))
            yield f"{name}: and back", lambda: focus().is_ancestor(view)
            yield f"{name}: now the terminal is", lambda: dimmed(first) and not dimmed(view)
            self.go("zoom-pane")
            yield f"{name}: it can fill the tab", lambda: view.get_mapped() and not first.get_mapped()
            self.go("zoom-pane")
            yield f"{name}: and go back", lambda: view.get_mapped() and first.get_mapped()
            self.go("close-pane")
            yield f"{name}: the close command closes it, not the terminal", \
                lambda: not self.views() and first.get_mapped() and focus() == first

        # The other two sides: the same, with the terminal second.
        for name, orientation, way in (("left", Gtk.Orientation.HORIZONTAL, "right"), ("above", Gtk.Orientation.VERTICAL, "down")):
            self.go(fm + "open-" + name)
            yield f"{name}: it opens in the terminal's tab", lambda: len(self.views()) == 1 and tabs.get_n_pages() == 1
            view = self.views()[0]
            yield f"{name}: on that side", lambda: self.split(view).get_orientation() == orientation \
                and view.is_ancestor(self.split(view).get_start_child()) \
                and first.is_ancestor(self.split(view).get_end_child())
            yield f"{name}: with the terminal's folder and the keyboard", lambda: self.shows_folder(view) \
                and focus() is not None and focus().is_ancestor(view)
            self.go("move-split", GLib.Variant("s", way))
            yield f"{name}: it can be moved past the terminal", lambda: view.is_ancestor(self.split(view).get_end_child()) \
                and first.is_ancestor(self.split(view).get_start_child())
            yield f"{name}: with its folder, and the keyboard", lambda: self.shows_folder(view) and focus().is_ancestor(view)
            self.go("move-split", GLib.Variant("s", "left" if way == "right" else "up"))
            yield f"{name}: and back", lambda: view.is_ancestor(self.split(view).get_start_child()) and focus().is_ancestor(view)
            self.go("focus", GLib.Variant("s", way))
            yield f"{name}: the keyboard moves to the terminal", lambda: focus() == first
            view.grab_focus()
            yield f"{name}: (and back)", lambda: focus().is_ancestor(view)
            self.go("close-pane")
            yield f"{name}: it closes", lambda: not self.views() and focus() == first

        self.go(fm + "open-tab")
        yield "tab: it opens in one", lambda: len(self.views()) == 1 and tabs.get_n_pages() == 2
        view = self.views()[0]
        yield "tab: with the terminal's folder", lambda: self.shows_folder(view)
        yield "tab: one pane", lambda: view.left_pane.get_mapped() and not view.right_pane.get_mapped()
        yield "tab: it has the keyboard", lambda: focus().is_ancestor(view)
        view._open_terminal(view.left_pane, DIR)
        yield "its Open in Terminal opens one here", lambda: tabs.get_n_pages() == 3 and active() not in (None, first) \
            and Flickterm.window_get_active_directory(window) == DIR
        Flickterm.terminal_close(active())
        yield "which closes", lambda: tabs.get_n_pages() == 2
        tabs.close_page(tabs.get_page(view))
        yield "tab: it closes", lambda: tabs.get_n_pages() == 1 and view._closing

        # At work: asked about first.
        self.go(fm + "open-beside")
        yield "it opens again", lambda: len(self.views()) == 1 and self.shows_folder(self.views()[0])
        view = self.views()[0]
        from mfatfm.operations import Operation
        copy = Operation("Copying", 1)
        view.operations_button.add(copy)
        self.go("close-pane")
        yield "while it copies, closing asks", lambda: window.get_visible_dialog() is not None
        window.get_visible_dialog().close()
        yield "and Cancel keeps it", lambda: window.get_visible_dialog() is None and self.views() == [view]
        tabs.close_page(tabs.get_page(self.tab_child(view)))
        yield "closing the tab asks too", lambda: window.get_visible_dialog() is not None
        window.get_visible_dialog().close()
        yield "and keeps it too", lambda: window.get_visible_dialog() is None and tabs.get_n_pages() == 1

        # The terminal ends, the copy does not.
        Flickterm.terminal_run_command(first, "exit")
        yield "the terminal ends: it becomes a tab", lambda: tabs.get_n_pages() == 1 and self.tab_child(view) is None \
            and active() is None and view.get_mapped()
        yield "still at work", lambda: not view._closing and view.has_running_operations()
        yield "with the keyboard", lambda: focus() is not None and focus().is_ancestor(view)
        copy.finish(Operation.DONE)
        self.go(fm + "open-beside")
        yield "without a terminal to go beside, it opens in a tab", lambda: tabs.get_n_pages() == 2
        self.go("new-tab")
        yield "a terminal again", lambda: active() is not None
        for page in [tabs.get_page(v) for v in self.views()]:
            tabs.close_page(page)
        yield "done, it closes without a question", lambda: not self.views() and window.get_visible_dialog() is None

        # The plugin's own way, and what is left for Flickterm to take back.
        label = Gtk.Label(label="Notes", focusable=True)
        self.add_split(label, "Notes", Flickterm.Place.SPLIT_DOWN)
        yield "a plugin removes its split", lambda: Flickterm.window_remove_tab(window, label) and label.get_root() is None
        yield "and is not told", lambda: self.closed == []
        self.add_split(label, "Notes", Flickterm.Place.SPLIT_DOWN)
        self.go("close-pane")
        yield "but is told when the user does", lambda: self.closed == [label]
        self.go(fm + "open-beside")
        yield "one is left open", lambda: len(self.views()) == 1 and self.shows_folder(self.views()[0])

    def run_ssh(self):
        import json
        given = json.loads(os.environ["PROBE_SSH"])
        window, fm, secret = self.window, "plugin.filemanager.", given["passphrase"]
        active = lambda: Flickterm.window_get_active_terminal(window)   # noqa: E731
        text = lambda: Flickterm.terminal_get_text(active()) or ""   # noqa: E731
        asked = lambda: bool(window.get_visible_dialog() and find(window.get_visible_dialog(), "PasswordEntryRow"))   # noqa: E731

        def log_in():
            dialog = window.get_visible_dialog()
            find(dialog, "PasswordEntryRow")[0].set_text(secret)
            dialog.set_close_response("ok")
            dialog.close()

        yield "a terminal", lambda: active() and Flickterm.window_get_active_directory(window) == DIR
        first = active()
        Flickterm.terminal_run_command(first, given["command"])
        yield "ssh asks in the terminal", lambda: "passphrase" in text()
        Flickterm.terminal_run_command(first, secret)
        yield "and logs in", lambda: "logged-in" in text()
        self.go(fm + "open-beside")
        yield "the file manager connects by itself, and asks", asked
        view = self.views()[0]
        log_in()
        yield "it shows the folder the server's shell is in", \
            lambda: view.left_pane.backend.is_remote and view.left_pane.current_path == given["folder"]
        yield "with what is there", lambda: "on the server.txt" in [e.name for e in view.left_pane._entries]
        yield "one pane", lambda: view.left_pane.get_mapped() and not view.right_pane.get_mapped()
        yield "the other has the folder here", lambda: not view.right_pane.backend.is_remote and view.right_pane.current_path == DIR
        yield "the terminal goes on", lambda: Flickterm.terminal_get_program(first) == "ssh"
        say("shown ssh")
        yield "the picture is taken", lambda: os.path.exists(os.path.join(DIR, "..", "seen-ssh"))

        yield from self.drag(view, "on the server.txt", first)
        yield "a file dragged from the server: its path there", \
            lambda: "'" + os.path.join(given["folder"], "on the server.txt") + "'" in text().replace("\n", "")

        view._open_terminal(view.left_pane, given["other"])
        yield "Open in Terminal connects too", lambda: active() not in (None, first) and "passphrase" in text()
        second = active()
        Flickterm.terminal_run_command(second, secret)
        yield "to a shell", lambda: text().rstrip().endswith(("$", "#"))   # "#" for root, as in CI
        Flickterm.terminal_run_command(second, "echo at-$PWD")
        yield "in that folder", lambda: "at-" + given["other"] in text().replace("\n", "")
        self.go(fm + "open-tab")
        yield "from there it opens as well", asked
        log_in()
        last = self.views()[-1]
        yield "at home, as that shell does not say where it is", \
            lambda: last.left_pane.backend.is_remote and last.left_pane.current_path == given["home"]
        # Those that only have it in the title, as Debian's and Fedora's bash.
        for title, folder in (("me@far-away: ~/web site", given["folder"]),
                              ("me@far-away:" + given["other"], given["other"]),
                              ("me@far-away: ~/gone", given["home"]),
                              (f"me@{GLib.get_host_name()}: {DIR}", given["home"]),   # from here, before ssh
                              ("top: ~/web site 1", given["home"])):
            Flickterm.terminal_focus(second)
            octal = "".join(f"\\{ord(c):03o}" for c in f"\033]0;{title}\007")
            Flickterm.terminal_run_command(second, f"printf '{octal}'")
            yield f"title {title}", lambda: second.get_property("title") == title
            before = self.views()
            self.go(fm + "open-tab")
            yield "it connects", asked
            log_in()
            opened = [v for v in self.views() if v not in before][0]
            yield f"and opens {os.path.basename(folder)}", \
                lambda: opened.left_pane.backend.is_remote and opened.left_pane.current_path == folder
            tabs = opened.get_ancestor(Adw.TabView)
            tabs.close_page(tabs.get_page(opened))

        # Servers that report their folder as if it were on this computer.
        for name, uri, folder in (
                ("without a name", "file://" + given["folder"].replace(" ", "%20"), given["folder"]),
                ("with this computer's name", f"file://{GLib.get_host_name()}" + given["other"].replace(" ", "%20")
                 .replace("'", "%27").replace("$", "%24"), given["other"]),
                ("that is not there", "file:///no/such/folder", given["home"])):
            Flickterm.terminal_focus(second)
            octal = "".join(f"\\{ord(c):03o}" for c in f"\033]7;{uri}\033\\")
            Flickterm.terminal_run_command(second, f"printf '{octal}'")
            yield f"a folder {name} is reported", lambda: second.get_property("current-directory-uri") == uri
            before = self.views()
            self.go(fm + "open-tab")
            yield f"a folder {name}: it connects", asked
            log_in()
            opened = [v for v in self.views() if v not in before][0]
            yield f"a folder {name}: it opens " + ("there" if folder != given["home"] else "at home instead"), \
                lambda: opened.left_pane.backend.is_remote and opened.left_pane.current_path == folder
        Flickterm.terminal_close(second)

        # A command line that cannot be read.
        import sshcommand
        Flickterm.terminal_focus(first)
        yield "back in the first", lambda: active() == first
        read, sshcommand.read = sshcommand.read, lambda pid: sshcommand.parse(["ssh", "-Z", "x"])
        before = self.views()
        self.go(fm + "open-tab")
        yield "not understood: it asks for the server", lambda: window.get_visible_dialog() is not None \
            and type(window.get_visible_dialog()).__name__ == "ConnectDialog"
        sshcommand.read = read
        window.get_visible_dialog().close()
        new = [v for v in self.views() if v not in before][0]
        yield "over the folder here", lambda: not new.left_pane.backend.is_remote and new.left_pane.current_path == DIR

        Flickterm.terminal_focus(first)
        Flickterm.terminal_send_input(first, GLib.Bytes.new(b"\x03"))
        yield "ssh ends", lambda: active() == first and not Flickterm.terminal_is_busy(first)
        yield "the file manager stays connected", lambda: view.left_pane.backend.connected
        before = self.views()
        self.go(fm + "open-tab")
        yield "a new one is at the folder here again", lambda: len(self.views()) == len(before) + 1 and self.shows_local(
            [v for v in self.views() if v not in before][0])

    def shows_local(self, view):
        return not view.left_pane.backend.is_remote and view.left_pane.current_path == DIR

    def tab_child(self, view):
        return view.get_ancestor(GObject.type_from_name("FlickTab"))
