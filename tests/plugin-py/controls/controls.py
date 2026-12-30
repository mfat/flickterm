# SPDX-License-Identifier: GPL-3.0-or-later
"""For tests/plugin_controls.py: the theme button, Snippets, Broadcast and Folders,
used with real keys from inside flickterm."""

import gc
import json
import os
import sys
import time

import gi

gi.require_version("Adw", "1")
gi.require_version("Gdk", "4.0")
gi.require_version("Graphene", "1.0")
gi.require_version("GdkX11", "4.0")
gi.require_version("Gtk", "4.0")
gi.require_version("Flickterm", "1")
from gi.repository import Adw, Flickterm, Gdk, GdkX11, Gio, GLib, GObject, Graphene, Gtk  # noqa: E402,F401


def say(text):
    print(f"probe {text}", flush=True)


def keys(*args):
    """Press keys; returns whether they are all released again."""
    process = Gio.Subprocess.new(["xdotool", *args], Gio.SubprocessFlags.NONE)
    return lambda: process.get_identifier() is None


def walk(widget):
    yield widget
    child = widget.get_first_child()
    while child:
        yield from walk(child)
        child = child.get_next_sibling()


def find(root, kind, **props):
    return next((w for w in walk(root) if isinstance(w, kind)
                 and all(w.get_property(k) == v for k, v in props.items())), None)


class ControlsAddin(GObject.Object, Flickterm.WindowAddin):
    def do_load(self, window):
        self.window = window
        self.steps = self.run()
        self.condition = next(self.steps)
        self.deadline = time.monotonic() + 10
        GLib.timeout_add(20, self.tick)

    def do_unload(self, window):
        pass

    def tick(self):
        name, met = self.condition
        try:
            ok = bool(met())
            if not ok and time.monotonic() < self.deadline:
                return GLib.SOURCE_CONTINUE
            say(f"{'ok' if ok else 'FAIL'}: {name}")
            if not ok:
                self.say_where()
            self.condition = next(self.steps)
        except StopIteration:
            say("done")
            return GLib.SOURCE_REMOVE
        except Exception as error:   # a failed step can leave nothing to go on with
            say(f"FAIL: after {name}: {error!r}")
            say("done")
            return GLib.SOURCE_REMOVE
        self.deadline = time.monotonic() + 5
        return GLib.SOURCE_CONTINUE

    def say_where(self):
        """After a failure: what has the keyboard, and what is typed where."""
        focus = self.window.get_focus()
        typed = [w.get_text() for w in walk(self.window) if isinstance(w, Gtk.Text) and w.get_mapped()]
        say(f"  (the keyboard is in {focus.__gtype__.name if focus else None}, active: {self.window.is_active()}, fields: {typed})")

    def in_terminal(self):
        focus = self.window.get_focus()
        return focus is not None and focus == Flickterm.window_get_active_terminal(self.window)

    def focus_in(self, kind, root):
        """The focus is in a @kind of widget in @root, on the screen."""
        focus = self.window.get_focus()
        widget = focus and focus.get_ancestor(kind)
        return widget is not None and widget.get_mapped() and widget.is_ancestor(root)

    def run(self):
        window = self.window
        text = Flickterm.terminal_get_text
        yield "the window is ready", lambda: window.is_active() and self.in_terminal() \
            and "$" in text(Flickterm.window_get_active_terminal(window))
        first = Flickterm.window_get_active_terminal(window)
        snippets = window.flickterm_snippet_picker.__self__
        kind = sys.modules["broadcast"].BroadcastAddin
        broadcast = next(o for o in gc.get_objects() if isinstance(o, kind))

        # The buttons: at the right, with icons of their own, and hidden by the user.
        buttons = {"theme": find(window, Gtk.MenuButton, tooltip_text="Terminal Theme"),
                   "snippets": snippets.menu, "broadcast": broadcast.toggle}
        yield "the buttons are at the right", lambda: all(
            b.get_mapped() and b.compute_point(window, Graphene.Point())[1].x > window.get_width() / 2
            for b in buttons.values())
        yield "always in the same order", lambda: buttons["theme"].get_next_sibling() == buttons["broadcast"] \
            and buttons["broadcast"].get_next_sibling() == buttons["snippets"]
        icons = Gtk.IconTheme.get_for_display(window.get_display())
        yield "their icons come with Flickterm", lambda: all(
            icons.lookup_icon(b.get_icon_name(), None, 16, 1, Gtk.TextDirection.LTR, 0).get_file().get_uri()
            .startswith("resource:///io/github/mfat/flickterm/") for b in buttons.values())
        for name, button in buttons.items():
            action = f"win.header-button.{name}"
            window.activate_action(action, None)
            yield f"{name} can be hidden", lambda: not button.get_mapped()
            yield "and the menu says so", lambda: not window.lookup_action(action[4:]).get_state().get_boolean()
        window.activate_action("win.plugin.snippets.show", None)
        yield "a hidden button's command works", lambda: snippets.popover.get_mapped()
        yield "its menu takes keys", lambda: self.focus_in(Gtk.SearchEntry, snippets.popover)
        snippets.popover.popdown()
        yield "closed, the button hides again", lambda: not snippets.menu.get_mapped() and self.in_terminal()
        broadcast.toggle.set_active(True)
        yield "Broadcast opens without its button", lambda: broadcast.bar.get_mapped()
        broadcast.toggle.set_active(False)
        for name, button in buttons.items():
            window.activate_action(f"win.header-button.{name}", None)
            yield f"{name} is back", button.get_mapped
        yield "the terminal has the focus still", self.in_terminal

        # The tab bar, with one tab.
        tabs = find(window, Adw.TabBar)
        settings = Gio.Settings.new("io.github.mfat.flickterm")
        header = find(window, Adw.HeaderBar)
        yield "one tab has a tab bar", tabs.get_tabs_revealed
        yield "and the header no title", lambda: not header.get_show_title() and window.get_title()
        settings.set_boolean("always-show-tab-bar", False)
        yield "it can be hidden", lambda: not tabs.get_tabs_revealed()
        yield "then the header has the title", header.get_show_title
        settings.reset("always-show-tab-bar")
        yield "and shown again", tabs.get_tabs_revealed

        # The theme button.
        clipboard = Gdk.Display.get_default().get_clipboard()
        clipboard.set_content(Gdk.ContentProvider.new_for_value("zenburn"))
        theme = find(window, Gtk.MenuButton, tooltip_text="Terminal Theme")
        theme.popup()
        yield "the theme search has the focus", lambda: isinstance(window.get_focus(), Gtk.Text)
        search = window.get_focus()
        keys("key", "ctrl+v")
        yield "text can be pasted there", lambda: search.get_text() == "zenburn"
        yield "not to the terminal", lambda: "zenburn" not in text(first)
        keys("key", "Escape")
        yield "Escape closes the themes", lambda: not theme.get_popover().get_visible()
        yield "and the terminal has the focus", self.in_terminal
        theme.popup()
        yield "the themes are listed", lambda: find(theme, Gtk.GridView) is not None \
            and find(theme, Gtk.GridView).get_height() > 0
        grid = find(theme, Gtk.GridView)
        yield "all of them", lambda: grid.get_model().get_n_items() > 100
        tiles = [w for w in walk(grid) if isinstance(w, Gtk.DrawingArea)]
        yield "without names, but for the tooltips", lambda: tiles and all(t.get_tooltip_text() for t in tiles) \
            and find(grid, Gtk.Label) is None
        # A real click: see let_go().
        popup, view = theme.get_popover(), grid.get_parent()
        middle = lambda w, of: w.compute_point(of, Graphene.Point().init(w.get_width() / 2, w.get_height() / 2))[1]   # noqa: E731
        shown = lambda: [t for t in tiles if t.get_mapped() and t.get_width() and   # noqa: E731
                         t.get_height() / 2 < middle(t, view).y < view.get_height() - t.get_height() / 2
                         and t.get_tooltip_text() != settings.get_string("theme-light")]
        yield "(one is in view)", lambda: popup.get_surface().get_mapped() and shown()
        tile = shown()[0]
        name, spot = tile.get_tooltip_text(), lambda: middle(tile, popup)
        dx, dy = popup.get_surface_transform()
        yield "(the pointer is on one)", keys("mousemove", "--window", str(popup.get_surface().get_xid()),
                                              str(int(spot().x + dx)), str(int(spot().y + dy)))
        yield "(clicked)", keys("click", "1")
        yield "a click chooses a theme", lambda: name in (settings.get_string("theme-light"), settings.get_string("theme-dark"))
        yield "a chosen theme closes the list", lambda: not theme.get_popover().get_visible()
        yield "and typing goes to the terminal", self.in_terminal
        pressed = []
        gesture = Gtk.GestureClick(propagation_phase=Gtk.PropagationPhase.CAPTURE)
        gesture.connect("pressed", lambda *_: pressed.append(True))
        window.add_controller(gesture)
        yield from self.let_go(first)
        yield "the next click is not lost", lambda: pressed
        window.remove_controller(gesture)

        yield from self.run_splits(first)
        yield from self.run_folders(first)

        yield from self.run_snippets(first, snippets, broadcast)

        # In full screen, with the bars hidden.
        if window.get_display().get_screen().get_window_manager_name() != "unknown":
            window.fullscreen()
            yield from self.run_fullscreen(snippets, buttons)
        else:
            say("no window manager: full screen left out")
        yield from self.run_broadcast(first, broadcast)

    def run_splits(self, first):
        """A split to each side, with the new terminal there and focused."""
        window = self.window
        at = lambda w: w.compute_point(window, Graphene.Point())[1]   # noqa: E731
        sides = {"right": lambda new: at(new).x > at(first).x and at(new).y == at(first).y,
                 "down": lambda new: at(new).y > at(first).y and at(new).x == at(first).x,
                 "left": lambda new: at(new).x < at(first).x and at(new).y == at(first).y,
                 "up": lambda new: at(new).y < at(first).y and at(new).x == at(first).x}
        for side, there in sides.items():
            window.activate_action(f"win.split-{side}", None)
            yield f"split {side} adds a terminal", lambda: len(Flickterm.window_list_terminals(window)) == 2
            new = next(t for t in Flickterm.window_list_terminals(window) if t != first)
            yield f"on that side ({side}), with half of the room", lambda: new.get_width() > 0 and there(new) \
                and abs(new.get_width() - first.get_width()) < 4 and abs(new.get_height() - first.get_height()) < 4
            yield "and the keyboard", lambda: window.get_focus() == new
            Flickterm.terminal_close(new)
            yield "(closed)", self.in_terminal

        yield from self.run_moves(first)

        # Submenus open beside their menu, which stays.
        def item(root, text):
            return next((w for w in walk(root) if w.get_css_name() == "modelbutton" and w.get_property("text") == text
                         and w.get_mapped()), None)
        main = find(window, Gtk.MenuButton, icon_name="open-menu-symbolic")
        for name, root, other, show in (("main menu", main, "Equalize Splits", main.popup),
                                        ("terminal's menu", first, "Maximize Terminal",
                                         lambda: window.activate_action("win.context-menu", None))):
            show()
            yield f"the {name} opens", lambda: item(root, "Split") and item(root, "Split").get_width() > 0
            item(root, "Split").activate()
            yield f"its Split opens beside the {name}", lambda: item(root, "Split Left") and item(root, other) \
                and item(root, "Split Left").get_width() > 0
            item(root, "Split Left").activate()
            yield "an item there works", lambda: len(Flickterm.window_list_terminals(window)) == 2
            yield "and closes both", lambda: item(root, "Split Left") is None and item(root, other) is None
            new = next(t for t in Flickterm.window_list_terminals(window) if t != first)
            yield "the new terminal has the keyboard", lambda: window.get_focus() == new
            Flickterm.terminal_close(new)
            yield "(closed again)", self.in_terminal

    def do_terminal_removed(self, window, terminal):
        self.gone = getattr(self, "gone", 0) + 1

    def let_go(self, terminal):
        """The pointer goes to @terminal as a hand moves it, and clicks. GTK
        4.18 on X11 keeps the mouse for a popover that has closed until it has
        moved for a bit: a click before that, on the spot, is lost."""
        width, height = terminal.get_width(), terminal.get_height()
        dx, dy = self.window.get_surface_transform()
        for step in range(12):
            _ok, spot = terminal.compute_point(self.window, Graphene.Point().init(width * (.3 + step * .02), height * .5))
            yield "(the pointer moves)", keys("mousemove", "--window", str(self.window.get_surface().get_xid()),
                                              str(int(spot.x + dx)), str(int(spot.y + dy)))
        yield "(clicked there)", keys("click", "1")
        yield "(it has the keyboard)", self.in_terminal

    def run_moves(self, first):
        """Splits moved by command and with a real drag."""
        window = self.window
        yield from self.let_go(first)
        listed = lambda: Flickterm.window_list_terminals(window)   # noqa: E731
        at = lambda w: w.compute_point(window, Graphene.Point())[1]   # noqa: E731
        left_of = lambda a, b: a.get_mapped() and at(a).x + a.get_width() <= at(b).x + 1 and at(a).y == at(b).y   # noqa: E731
        above = lambda a, b: a.get_mapped() and at(a).y + a.get_height() <= at(b).y + 1 and at(a).x == at(b).x   # noqa: E731
        move = lambda side: window.activate_action("win.move-split", GLib.Variant("s", side))   # noqa: E731
        window.activate_action("win.split-right", None)
        yield "(a second one)", lambda: len(listed()) == 2
        second = next(t for t in listed() if t != first)
        yield "(on the right, ready)", lambda: left_of(first, second) and window.get_focus() == second \
            and "$" in Flickterm.terminal_get_text(second)
        Flickterm.terminal_run_command(second, "echo kept-$((40 + 4)); cat")
        yield "(a program runs in it)", lambda: "kept-44" in Flickterm.terminal_get_text(second) \
            and Flickterm.terminal_is_busy(second)
        gone = getattr(self, "gone", 0)
        move("left")
        yield "a command moves it to the left", lambda: left_of(second, first) and window.get_focus() == second
        yield "half of the room each", lambda: abs(first.get_width() - second.get_width()) < 4
        move("left")
        yield "at the side it stays", lambda: left_of(second, first)
        move("right")
        yield "and back to the right", lambda: left_of(first, second)
        window.activate_action("win.split-down", None)
        yield "(a third, below it)", lambda: len(listed()) == 3
        third = next(t for t in listed() if t not in (first, second))
        yield "(there, ready)", lambda: above(second, third) and "$" in Flickterm.terminal_get_text(third)
        move("up")
        yield "one can go up", lambda: above(third, second) and window.get_focus() == third

        # With the mouse: by the title of the third, to the left of the first.
        def title_of(terminal):
            pane = terminal
            while pane.__gtype__.name != "FlickPane":
                pane = pane.get_parent()
            return next(w for w in walk(pane) if isinstance(w, Gtk.Label) and w.get_mapped()), pane

        def pointer(widget, x, y):
            _ok, spot = widget.compute_point(window, Graphene.Point().init(widget.get_width() * x, widget.get_height() * y))
            dx, dy = window.get_surface_transform()
            return ["mousemove", "--window", str(window.get_surface().get_xid()), str(int(spot.x + dx)), str(int(spot.y + dy))]
        log = lambda: open(os.path.join(os.environ["XDG_CONFIG_HOME"], "..", "log"), errors="replace").read()   # noqa: E731
        moves = [lambda: True]

        def moving(widget, x, y, there):
            """Keeps the pointer on the move, as a hand does, until @there."""
            if moves[-1]() and there():
                return True
            if moves[-1]():
                moves.append(keys(*pointer(widget, x + (.02 if len(moves) % 2 else 0), y)))
            return False
        for name, dragged, target, spot, there in (
                ("to the left of another", third, first, (.1, .5), lambda: left_of(third, first)),
                ("below another", third, second, (.5, .9), lambda: above(second, third) and left_of(first, second)),
                ("above another", second, first, (.5, .15), lambda: above(second, first))):
            begun, moved = log().count("split drag begins"), log().count("split moved")
            title, _pane = title_of(dragged)
            yield "(the pointer is on its title)", keys(*pointer(title, .3, .5))
            yield "(pressed)", keys("mousedown", "1")
            yield "its title starts a drag", lambda: moving(title, .45, .5, lambda: log().count("split drag begins") > begun)
            _title, pane = title_of(target)
            before = len(moves)
            yield "(over the other)", lambda: moving(pane, *spot, lambda: len(moves) > before + 4)
            yield "(dropped)", keys("mouseup", "1")
            yield f"dragged {name}, it goes there", lambda: log().count("split moved") > moved and there()
            yield "with the keyboard", lambda: window.get_focus() == dragged
        for name, target, spot in (("on itself", third, (.8, .5)), ("on the tab bar", find(window, Adw.TabBar), (.5, .5))):
            begun, ended = log().count("split drag begins"), log().count("split drag ends")
            title, _pane = title_of(third)
            yield "(on a title once more)", keys(*pointer(title, .3, .5))
            yield "(pressed again)", keys("mousedown", "1")
            yield "(dragged)", lambda: moving(title, .45, .5, lambda: log().count("split drag begins") > begun)
            moved, before = log().count("split moved"), len(moves)
            yield f"({name})", lambda: moving(target, *spot, lambda: len(moves) > before + 4)
            yield "(let go)", keys("mouseup", "1")
            yield f"dropped {name}, nothing moves", lambda: log().count("split drag ends") > ended \
                and log().count("split moved") == moved and above(second, first)

        yield "what ran goes on", lambda: Flickterm.terminal_is_busy(second) and "kept-44" in Flickterm.terminal_get_text(second)
        yield "for plugins no terminal has gone", lambda: getattr(self, "gone", 0) == gone and len(listed()) == 3
        Flickterm.terminal_send_input(second, GLib.Bytes.new(b"\x03"))
        yield "(it ends)", lambda: not Flickterm.terminal_is_busy(second)
        Flickterm.terminal_close(second)
        Flickterm.terminal_close(third)
        yield "(both closed)", lambda: listed() == [first] and self.in_terminal()

    def run_folders(self, first):
        window, folders, text = self.window, sys.modules["folders_menu"], Flickterm.terminal_get_text
        menu = find(window, Gtk.MenuButton, tooltip_text="Folders")
        new_tab = find(window, Gtk.Button, tooltip_text="New Tab")
        left = lambda w: w.compute_point(window, Graphene.Point())[1].x   # noqa: E731
        yield "Folders is right after New Tab", lambda: 0 < left(menu) - left(new_tab) < 80
        listed = lambda: [w for w in walk(menu.get_popover()) if isinstance(w, folders.Row)]   # noqa: E731
        rows = lambda: [row.path for row in listed()]   # noqa: E731
        there = os.path.join(Flickterm.get_config_dir("controls"), "a folder")
        os.mkdir(there)
        Flickterm.terminal_run_command(first, "cd /usr/share")
        yield "a visited folder is remembered", lambda: folders.read_folders()["recent"][:1] == ["/usr/share"]
        Flickterm.terminal_run_command(first, f"cd '{there}'")
        yield "the last one first", lambda: folders.read_folders()["recent"][:2] == [there, "/usr/share"]
        Flickterm.terminal_run_command(first, "cd /usr/share")
        yield "each once", lambda: folders.read_folders()["recent"][:2] == ["/usr/share", there]
        menu.popup()
        yield "they are listed, but for the current one", lambda: rows()[:1] == [there]
        yield "that is above them", lambda: find(menu.get_popover(), Gtk.Label, label="/usr/share").get_mapped()
        find(listed()[0], Gtk.Button, tooltip_text="Add to Favorites").emit("clicked")
        yield "a favorite is kept", lambda: folders.read_folders()["favorites"] == [there]
        yield "and listed first, once", lambda: rows()[0] == there and rows().count(there) == 1
        clear = lambda: find(menu.get_popover(), Gtk.Label, label="Clear")   # noqa: E731
        folders.change_folders(lambda kept: kept.update(recent=["/usr"]))
        menu.popdown()
        yield "(closed, to list it)", lambda: not menu.get_popover().get_visible()
        menu.popup()
        yield "(one more is listed)", lambda: rows() == [there, "/usr"]
        clear().get_parent().emit("clicked")
        yield "the recent ones can be cleared", lambda: folders.read_folders() == {"favorites": [there], "recent": []}
        find(menu.get_popover(), Gtk.Label, label="Undo").get_parent().emit("clicked")
        yield "and be had back", lambda: "/usr" in folders.read_folders()["recent"] and rows() == [there, "/usr"]
        clear().get_parent().emit("clicked")
        yield "(cleared)", lambda: rows() == [there]
        favorite = there
        yield from self.run_folder_list(folders, menu, listed, rows)
        folders.set_favorite(favorite, False)
        folders.set_favorite(there, True)
        folders.set_favorite(there + "/", True)
        yield "one folder is one favorite", lambda: folders.read_folders()["favorites"] == [there]
        menu.popdown()
        yield "(closed)", lambda: not menu.get_popover().get_visible()
        menu.popup()
        yield "it is listed", lambda: rows() == [there]
        # In this tab: what was typed and not entered must not become part of it.
        before = set(Flickterm.window_list_terminals(window))
        Flickterm.terminal_send_text(first, "touch typed-before ")
        yield "(typed)", lambda: "touch typed-before" in Flickterm.terminal_get_text(first)
        listed()[0].go.emit("clicked")
        yield "a click goes there", lambda: Flickterm.terminal_get_directory(first) == there
        yield "in the same tab", lambda: set(Flickterm.window_list_terminals(window)) == before and self.in_terminal()
        Flickterm.terminal_run_command(first, "echo here-$((40 + 2)); ls /usr/share/cd typed-before 2>&1 | wc -l")
        yield "and runs nothing else", lambda: "here-42" in Flickterm.terminal_get_text(first) \
            and not Flickterm.terminal_is_busy(first) \
            and not os.path.exists(os.path.join(there, "typed-before")) and not os.path.exists("/usr/share/typed-before") \
            and not os.path.exists(os.path.join(there, "cd"))
        menu.popup()
        here = lambda title: find(menu.get_popover(), Gtk.Label, label=title)   # noqa: E731
        yield "the current folder is a favorite already", lambda: here("Added") and here("Added").get_mapped()
        menu.popdown()
        yield "(closed once more)", self.in_terminal
        Flickterm.terminal_run_command(first, "cd ~")
        home = GLib.get_home_dir()
        yield "(home)", lambda: Flickterm.terminal_get_directory(first) == home
        menu.popup()
        yield "it can be added, home too", lambda: here("Add") and here("Add").get_mapped()
        here("Add").get_ancestor(Gtk.Button).emit("clicked")
        yield "then it is the last one", lambda: folders.read_folders()["favorites"] == [there, home] and here("Added")
        folders.set_favorite(home, False)
        menu.popdown()
        yield "(closed, after home)", self.in_terminal

        # Bash rings the bell for an empty line it is told to clear.
        bash = Flickterm.window_open_terminal(window, Flickterm.Place.TAB, ["bash", "--norc", "--noprofile"], None,
                                              ["PS1=ready> "], None)
        yield "(bash is ready)", lambda: "ready>" in text(bash)
        written = []
        watch = self.watch_output(bash, lambda _a, _t, data: written.append(data.get_data()))
        yield "bash goes there", lambda: Flickterm.terminal_change_directory(bash, there)
        yield "(it has)", lambda: Flickterm.terminal_get_directory(bash) == there \
            and b"".join(written).count(b"ready>") >= 1
        yield "without the bell", lambda: b"\x07" not in b"".join(written)
        self.unwatch_output(watch)
        Flickterm.terminal_close(bash)
        yield "(bash is closed)", self.in_terminal

        # Beside it, or where a program runs: a new tab.
        menu.popup()
        yield "(listed for a new tab)", lambda: rows()[:1] == [there]
        find(menu.get_popover(), Gtk.Button, tooltip_text="Open in New Tab").emit("clicked")
        yield "its button opens a new tab", lambda: len(Flickterm.window_list_terminals(window)) == len(before) + 1
        Flickterm.terminal_close(next(t for t in Flickterm.window_list_terminals(window) if t not in before))
        yield "(closed, the new tab)", self.in_terminal
        menu.popup()
        yield "(listed for a middle click)", lambda: rows()[:1] == [there]
        yield "(drawn)", lambda: listed()[0].go.get_width() > 0
        row = listed()[0].go
        next(c for c in row.observe_controllers() if isinstance(c, Gtk.GestureClick)
             and c.get_button() == Gdk.BUTTON_MIDDLE).emit("released", 1, 5, 5)
        yield "so does a middle click", lambda: len(Flickterm.window_list_terminals(window)) == len(before) + 1
        Flickterm.terminal_close(next(t for t in Flickterm.window_list_terminals(window) if t not in before))
        yield "(closed, that one too)", self.in_terminal
        Flickterm.terminal_run_command(first, "cat")
        yield "(a program runs)", lambda: Flickterm.terminal_is_busy(first)
        menu.popup()
        yield "(listed for a busy one)", lambda: rows()[:1] == [there]
        listed()[0].go.emit("clicked")
        yield "while a program runs, a click opens a new tab", lambda: len(Flickterm.window_list_terminals(window)) == len(before) + 1
        opened = next(t for t in Flickterm.window_list_terminals(window) if t not in before)
        yield "there", lambda: Flickterm.terminal_get_directory(opened) == there
        yield "with the keyboard", lambda: window.get_focus() == opened
        Flickterm.terminal_close(opened)
        yield "(back in the first)", self.in_terminal
        yield "the program got nothing", lambda: "cd " not in Flickterm.terminal_get_text(first).rsplit("cat", 1)[1]
        Flickterm.terminal_send_input(first, GLib.Bytes.new(b"\x03"))
        yield "(it ends)", lambda: not Flickterm.terminal_is_busy(first)
        os.rmdir(there)
        menu.popup()
        yield "(listed again)", lambda: rows()[:1] == [there]
        yield "one that is gone says so", lambda: listed()[0].missing \
            and find(listed()[0], Gtk.Label, label="Not found").get_mapped()
        listed()[0].go.emit("clicked")
        yield "a click on it does nothing", lambda: menu.get_popover().get_visible() \
            and len(Flickterm.window_list_terminals(window)) == len(before)
        find(listed()[0], Gtk.Button, label="Remove").emit("clicked")
        yield "it can be removed, for good", lambda: there not in rows() \
            and there not in sum(folders.read_folders().values(), [])
        menu.popdown()
        yield "(closed again)", self.in_terminal

        # Paths of other systems.
        real, ask, getxattr = folders.real_path, folders.get_host_paths, os.getxattr
        folders.get_host_paths = lambda document: b"/home/me/My Work\0" if document == "ab12" else b""
        os.getxattr = lambda path, name: b"/srv/older\0" if path == "/run/user/1000/doc/cd34/older" else b""
        try:
            yield "a folder picked in a sandbox is shown where it is", \
                lambda: real("/run/user/1000/doc/ab12/My Work", True) == "/home/me/My Work"
            yield "and one below it", lambda: real("/run/user/1000/doc/ab12/My Work/a/b", True) == "/home/me/My Work/a/b"
            yield "also by an older portal", lambda: real("/run/user/1000/doc/cd34/older/x", True) == "/srv/older/x"
            yield "one nobody knows stays as it is", \
                lambda: real("/run/user/1000/doc/ef56/x", True) == "/run/user/1000/doc/ef56/x"
        finally:
            folders.get_host_paths, os.getxattr = ask, getxattr
        yield "the system's folders, too", lambda: real("/run/host/usr/share", True) == "/usr/share"
        yield "outside a sandbox they are what they are", lambda: real("/run/host/x", False) == "/run/host/x"
        shown = lambda *args: (folders.name_of(args[0], args[2]), folders.place_of(*args))   # noqa: E731
        yield "the home folder is ~", lambda: shown("/home/me/a/b", "/home/me", False) == ("b", "~/a/b") \
            and shown("/home/me2", "/home/me", False) == ("me2", "/home/me2") and shown("/", "/home/me", False) == ("/", "/")
        yield "Windows' folders are shown as there", lambda: \
            shown("C:\\Users\\me\\Work", "C:\\Users\\me", True) == ("Work", "C:\\Users\\me\\Work") \
            and shown("C:\\", "C:\\Users\\me", True) == ("C:\\", "C:\\")
        yield "whatever their case and slashes", lambda: folders.key("c:/users/ME/", True) == folders.key("C:\\Users\\me", True)

    def run_snippets(self, first, snippets, broadcast):
        window, text = self.window, Flickterm.terminal_get_text
        store, popover = sys.modules["snippets"], snippets.popover
        yield from self.let_go(first)
        snippets.menu.popup()
        yield "without snippets it says so", lambda: find(popover, Gtk.Label, label="No snippets yet")
        menu = snippets.menus[popover]
        saved = lambda: [item["name"] for item in store.read_commands()]   # noqa: E731
        press = lambda title: find(menu.form, Gtk.Button, label=title).emit("clicked")   # noqa: E731
        menu.new.emit("clicked")
        yield "the editor takes keys", lambda: self.focus_in(Gtk.Entry, popover) and menu.name.get_mapped()
        press("Save")
        yield "it asks for a name", lambda: find(menu.form, Gtk.Label, label="Enter a name.").get_mapped()
        keys("type", "--delay", "20", "Draft")
        yield "until one is typed", lambda: menu.name.get_text() == "Draft" and not menu.name_problem.get_visible()
        press("Save")
        yield "and for a command", lambda: menu.command_problem.get_mapped() and window.get_focus() == menu.command
        keys("key", "Escape")
        yield "Escape closes the editor", lambda: not popover.get_visible()
        yield "and the terminal has the focus again", self.in_terminal
        snippets.menu.popup()
        yield "what was typed is still there", lambda: menu.name.get_mapped() and menu.name.get_text() == "Draft"
        # Another window saves one meanwhile.
        other = dict(name="Other", folder="Shared", command="echo other")
        store.save_commands([other])
        menu.command.get_buffer().set_text("echo draft")
        press("Save")
        yield "both snippets are saved", lambda: saved() == ["Other", "Draft"]
        yield "the list is back", lambda: menu.page.get_mapped() and [r.item["name"] for r in menu.rows] == ["Draft", "Other"]
        find(menu.rows[0], Gtk.Button, tooltip_text="Edit").emit("clicked")
        yield "(the editor, with folders)", lambda: list(menu.folders) == ["Shared"] and menu.name.get_text() == "Draft"
        menu.folders["Shared"].emit("clicked")
        yield "a folder can be chosen", lambda: menu.folder.get_text() == "Shared"
        menu.folder.set_text("New one")
        yield "or typed", lambda: not menu.folders["Shared"].get_active()
        store.save_commands([other])   # "Draft" is deleted elsewhere
        press("Save")
        yield "one changed elsewhere is not overwritten", lambda: store.read_commands() == [other]
        yield "and the editor stays", lambda: menu.problem.get_mapped()
        press("Cancel")
        yield "Cancel goes back to the list", lambda: menu.page.get_mapped() and len(menu.rows) == 1

        find(menu.rows[0], Gtk.Button, tooltip_text="Edit").emit("clicked")
        press("Delete")
        yield "one can be deleted", lambda: saved() == [] and menu.rows == []
        find(menu.notice, Gtk.Label, label="Undo").get_parent().emit("clicked")
        yield "and be had back", lambda: store.read_commands() == [other] and len(menu.rows) == 1 \
            and not menu.notice.get_visible()

        # Search and keys.
        some = [dict(name="Zebra", folder="", command="echo typed-$((40 + 1))"), dict(name="Many", folder="", command="echo\n  zebra 2\ntrue"),
                dict(name="long " * 60, folder="far " * 40, command="echo " + "x" * 900)]
        store.save_commands(some)
        menu.show()
        yield "long ones make it no wider", lambda: len(menu.rows) == 3 \
            and menu.rows[0].get_width() == menu.box.get_width() == store.WIDTH
        yield "(it has the keyboard)", lambda: self.focus_in(Gtk.SearchEntry, popover)
        keys("type", "--delay", "20", "zebra")
        yield "names are found first, then commands", lambda: menu.search.get_text() == "zebra" \
            and [r.item["name"] for r in menu.rows] == ["Zebra", "Many"]
        yield "with the line that has it", lambda: menu.rows[1].command.get_label() == "<b>zebra</b> 2" \
            and menu.rows[1].note.get_label() == "3 lines"
        yield "the first is chosen, with its buttons", lambda: menu.rows[0].active and menu.rows[0].actions.get_mapped()
        keys("key", "Down")
        yield "the arrows choose another", lambda: menu.rows[1].active and not menu.rows[0].actions.get_visible()
        keys("key", "Escape")
        yield "Escape clears the search", lambda: len(menu.rows) == 3 and popover.get_visible()
        keys("type", "--delay", "20", "zebra")
        yield "(searched again)", lambda: menu.search.get_text() == "zebra" and len(menu.rows) == 2
        keys("key", "Return")
        yield "Enter inserts it", lambda: "echo typed-$((" in text(first) and not popover.get_visible() and self.in_terminal()
        yield "and does not run it", lambda: "typed-41" not in text(first)
        Flickterm.terminal_send_input(first, GLib.Bytes.new(b"\x03"))
        snippets.menu.popup()
        yield "(listed again)", lambda: self.focus_in(Gtk.SearchEntry, popover) and len(menu.rows) == 3
        keys("type", "--delay", "20", "zebra")
        yield "(searched once more)", lambda: menu.search.get_text() == "zebra" and len(menu.rows) == 2
        keys("key", "ctrl+Return")
        yield "Ctrl+Enter runs it", lambda: "typed-41" in text(first) and self.in_terminal()
        yield "(Ctrl is released)", lambda: not store.control_held(window)   # a click with it runs one

        # While another program runs, in a new tab, once for each.
        run_button = lambda: next(r for r in menu.rows if r.item["name"] == "Zebra").actions.get_last_child()   # noqa: E731
        active = lambda: Flickterm.window_get_active_terminal(window)   # noqa: E731
        snippets.menu.popup()
        yield "at the prompt it runs here", lambda: run_button().get_tooltip_text() == "Run now in this terminal"
        popover.popdown()
        yield "(closed, for another shell)", self.in_terminal
        Flickterm.terminal_run_command(first, "cd /usr && sh")
        yield "(a shell in the shell)", lambda: Flickterm.terminal_get_program(first) in ("sh", "dash", "bash")
        snippets.menu.popup()
        yield "it runs in a shell started from the shell, too", \
            lambda: run_button().get_tooltip_text() == "Run now in this terminal"
        popover.popdown()
        Flickterm.terminal_run_command(first, "exec cat")
        yield "(another program)", lambda: Flickterm.terminal_get_program(first) == "cat"
        snippets.menu.popup()
        yield "with that, it says that it opens a tab", lambda: run_button().get_tooltip_text() == "Run in a new tab" \
            and menu.hint.get_label().endswith("in a new tab")
        ran = text(first).count("typed-")
        run_button().emit("clicked")
        yield "a tab opens and has the keyboard", lambda: active() not in (None, first) and self.in_terminal()
        opened = active()
        yield "the snippet runs there", lambda: "typed-41" in text(opened)
        yield "once", lambda: text(opened).count("typed-41") == 1 and not menu.waiting
        yield "not in the program", lambda: text(first).count("typed-") == ran
        yield "in the same folder", lambda: Flickterm.terminal_get_directory(opened) == "/usr"
        yield "and the tab stays", lambda: not Flickterm.terminal_is_busy(opened)
        Flickterm.terminal_close(opened)
        yield "(back in the first)", lambda: active() == first and self.in_terminal()
        snippets.menu.popup()
        yield "(listed, to insert)", lambda: len(menu.rows) == 3
        next(r for r in menu.rows if r.item["name"] == "Zebra").go.emit("clicked")
        yield "a click still inserts it where it is", lambda: text(first).count("typed-") == ran + 1 and active() == first
        Flickterm.terminal_send_input(first, GLib.Bytes.new(b"\x03"))
        yield "(the shell again)", lambda: not Flickterm.terminal_is_busy(first)
        Flickterm.terminal_run_command(first, "cd")

        # One that cannot be sent.
        snippets.menu.popup()
        yield "(listed, to fail)", lambda: len(menu.rows) == 3
        paste, Flickterm.terminal_paste = Flickterm.terminal_paste, lambda *_: False
        try:
            next(r for r in menu.rows if r.item["name"] == "Zebra").go.emit("clicked")
        finally:
            Flickterm.terminal_paste = paste
        yield "what cannot be sent is said", lambda: find(menu.notice, Gtk.Label, label="Could not send the command.").get_mapped()
        find(menu.notice, Gtk.Label, label="Copy It").get_parent().emit("clicked")
        copied = []
        window.get_clipboard().read_text_async(None, lambda c, result: copied.append(c.read_text_finish(result)))
        yield "and can be copied", lambda: copied == [some[0]["command"]]
        store.STORE.write_text("not snippets")
        menu.show()
        yield "what cannot be read is said", lambda: find(popover, Gtk.Label, label="Could not read saved snippets.") \
            and not menu.new.get_sensitive()
        store.save_commands(some)
        popover.popdown()
        yield "(closed)", self.in_terminal

        # In Broadcast.
        broadcast.toggle.set_active(True)
        broadcast.snippets.popup()
        yield "Broadcast has a picker", lambda: broadcast.picker.get_mapped() and len(snippets.menus[broadcast.picker].rows) == 3
        picker = snippets.menus[broadcast.picker]
        yield "without what changes or runs them", lambda: not picker.new.get_visible() and all(r.actions is None for r in picker.rows)
        next(r for r in picker.rows if r.item["name"] == "Zebra").go.emit("clicked")
        yield "it fills in the command", lambda: broadcast.entry.get_buffer().props.text == some[0]["command"] \
            and window.get_focus() == broadcast.entry
        broadcast.entry.get_buffer().set_text("")
        broadcast.toggle.set_active(False)
        yield "(closed, the bar)", self.in_terminal

    def run_folder_list(self, folders, menu, listed, rows):
        """The menu's search, order and menus, with real keys and a real drag."""
        window, popover = self.window, menu.get_popover()
        there, *_ = kept = folders.read_folders()["favorites"]
        some = ["/usr/share", "/usr/lib", "/usr/bin", "/etc"]
        folders.change_folders(lambda now: now.update(favorites=list(some), recent=["/var/lib", "/usr", "/nowhere/at all"]))
        favorites = lambda: folders.read_folders()["favorites"]   # noqa: E731
        menu.popdown()
        yield "(closed, to list others)", lambda: not popover.get_visible()
        menu.popup()
        yield "(others are listed)", lambda: rows() == [*some, "/var/lib", "/usr", "/nowhere/at all"]
        yield "the one that is gone is marked", lambda: [r.path for r in listed() if r.missing] == ["/nowhere/at all"]
        search = find(popover, Gtk.SearchEntry)
        yield "the search has the keyboard", lambda: self.focus_in(Gtk.SearchEntry, popover) and popover.get_mapped()
        active = lambda: [r.path for r in listed() if r.active]   # noqa: E731
        keys("type", "--delay", "20", "LIB")
        yield "it finds names first", lambda: search.get_text() == "LIB" and rows() == ["/usr/lib", "/var/lib"]
        yield "the first is chosen", lambda: active() == ["/usr/lib"]
        yield "what fits is bold", lambda: listed()[0].name.get_label() == "<b>lib</b>"
        keys("key", "Down")
        yield "the arrows choose another", lambda: active() == ["/var/lib"]
        keys("type", "--delay", "20", "xyz")
        yield "nothing found is said", lambda: search.get_text() == "LIBxyz" and rows() == [] and find(popover, Gtk.Label, label="No matches")
        keys("key", "Escape")
        yield "Escape clears the search", lambda: len(rows()) == 7 and popover.get_visible()
        keys("key", "Escape")
        yield "then closes the menu", lambda: not popover.get_visible() and self.in_terminal()
        first, before = Flickterm.window_get_active_terminal(window), len(Flickterm.window_list_terminals(window))
        menu.popup()
        yield "(listed for the keys)", lambda: self.focus_in(Gtk.SearchEntry, popover)
        keys("type", "--delay", "20", "bin")
        yield "(found)", lambda: search.get_text() == "bin" and rows() == ["/usr/bin"]
        keys("key", "ctrl+Return")
        yield "Ctrl+Enter opens a new tab", lambda: len(Flickterm.window_list_terminals(window)) == before + 1 \
            and Flickterm.terminal_get_directory(Flickterm.window_get_active_terminal(window)) == "/usr/bin"
        Flickterm.terminal_close(Flickterm.window_get_active_terminal(window))
        yield "(closed, that tab)", lambda: Flickterm.window_get_active_terminal(window) == first and self.in_terminal()

        # The order.
        menu.popup()
        yield "(listed for a drag)", lambda: rows()[:4] == some and listed()[3].get_height() > 0 and popover.get_mapped()

        def on_screen(widget, down=0):
            _ok, at = widget.compute_point(window, Graphene.Point().init(widget.get_width() / 2, widget.get_height() / 2))
            x, y = window.get_surface_transform()
            return ["mousemove", "--window", str(window.get_surface().get_xid()), str(int(at.x + x)), str(int(at.y + y + down))]
        yield "(the pointer is on one)", keys(*on_screen(listed()[3]))
        yield "the pointer shows what can be done with it", lambda: active() == ["/etc"] and listed()[3].actions.get_mapped()
        keys("mousedown", "1")
        yield "(pressed)", lambda: listed()[3].go.get_state_flags() & Gtk.StateFlags.ACTIVE
        source, target, moves = listed()[3], listed()[1], [lambda: True]

        def moving(widget, there):
            """Keeps the pointer on the move, as a hand does, until @there:
            GTK can take a few moves for one."""
            if there():
                return True
            if moves[-1]():
                moves.append(keys(*on_screen(widget, -14 if len(moves) % 2 else -10)))
            return False
        yield "it is dragged", lambda: moving(source, lambda: source.has_css_class("dragged"))
        yield "a line shows where it goes", lambda: moving(target, lambda: target.has_css_class("drop-above"))
        yield "(the last move is made)", lambda: moves[-1]()
        yield "(dropped)", keys("mouseup", "1")
        yield "a favorite can be dragged to another place", lambda: favorites() == ["/usr/share", "/etc", "/usr/lib", "/usr/bin"]
        yield "and is listed there", lambda: rows()[:4] == favorites() and popover.get_visible()
        theirs = next(o for o in gc.get_objects() if isinstance(o, folders.FoldersMenu) and o.button == menu)
        theirs.search.get_delegate().grab_focus_without_selecting()

        # The menu of a right click, by its key.
        presses = [lambda: True]

        def pressing(there):
            """An arrow at a time until @there: the drag had the keyboard, and
            can still be giving it back."""
            if presses[-1]() and there():
                return True
            if presses[-1]():
                low = active() and rows().index(active()[0]) > 1
                presses.append(keys("key", "Up" if low else "Down"))
            return False
        yield "the arrows work after a drag", lambda: pressing(lambda: active() == ["/etc"])
        keys("key", "shift+F10")
        labels = lambda: [w.get_property("text") for w in walk(theirs.menu) if w.get_css_name() == "modelbutton"]   # noqa: E731
        yield "a row has a menu", lambda: theirs.menu and theirs.menu.get_mapped() and labels() == [
            "Open in New Tab", "Open in Split", "Move Up", "Move Down", "Copy Path", "Remove from Favorites"]
        item = lambda title: next(w for w in walk(theirs.menu) if w.get_css_name() == "modelbutton"   # noqa: E731
                                  and w.get_property("text") == title)
        yield "for the chosen one", lambda: active() == ["/etc"]
        item("Move Down").activate()
        yield "that moves it", lambda: favorites() == ["/usr/share", "/usr/lib", "/etc", "/usr/bin"] and theirs.menu is None
        yield "and leaves the list open", lambda: popover.get_visible() and self.focus_in(Gtk.SearchEntry, popover)
        theirs.show_menu(listed()[2], 5, 5)
        yield "(its menu)", lambda: theirs.menu.get_mapped()
        item("Remove from Favorites").activate()
        yield "it takes one off", lambda: "/etc" not in favorites() and rows()[3] == "/etc"
        find(popover, Gtk.Label, label="Undo").get_parent().emit("clicked")
        yield "which goes back to its place", lambda: favorites() == ["/usr/share", "/usr/lib", "/etc", "/usr/bin"] \
            and "/etc" not in folders.read_folders()["recent"]
        theirs.show_menu(listed()[1], 5, 5)
        yield "(its menu, once more)", lambda: theirs.menu.get_mapped()
        item("Open in Split").activate()
        yield "it opens beside the terminal", lambda: len(Flickterm.window_list_terminals(window)) == before + 1 \
            and Flickterm.terminal_get_directory(Flickterm.window_get_active_terminal(window)) == "/usr/lib"
        Flickterm.terminal_close(Flickterm.window_get_active_terminal(window))
        yield "(closed, that split)", self.in_terminal
        folders.change_folders(lambda now: now.update(favorites=[], recent=[]))
        menu.popup()
        yield "none at all is said, too", lambda: find(popover, Gtk.Label, label="No folders yet")
        menu.popdown()
        yield "(closed, to list long ones)", self.in_terminal
        long = "/nowhere" + "/a rather long name for a folder" * 6
        folders.change_folders(lambda now: now.update(favorites=[long, "/usr"], recent=[long + "/more"]))
        menu.popup()
        yield "long paths make it no wider", lambda: rows() == [long, "/usr", long + "/more"] \
            and listed()[0].get_width() == theirs.box.get_width() == folders.WIDTH
        folders.change_folders(lambda now: now.update(favorites=kept, recent=[]))

    def run_fullscreen(self, snippets, buttons):
        window = self.window
        yield "the bars hide", lambda: window.is_fullscreen() and not snippets.menu.get_mapped()
        window.activate_action("win.plugin.snippets.show", None)
        yield "the snippets show in full screen", lambda: snippets.popover.get_mapped() and snippets.menu.get_mapped()
        yield "and take keys", lambda: self.focus_in(Gtk.SearchEntry, snippets.popover)
        keys("key", "Escape")
        yield "closed, the bars hide again", lambda: self.in_terminal() and not snippets.menu.get_mapped()
        window.activate_action("win.header-button.snippets", None)
        window.activate_action("win.plugin.snippets.show", None)
        yield "with its button hidden, too", lambda: self.focus_in(Gtk.SearchEntry, snippets.popover)
        keys("key", "Escape")
        yield "(closed again)", lambda: self.in_terminal() and not buttons["theme"].get_mapped()
        window.activate_action("win.header-button.snippets", None)
        window.unfullscreen()
        yield "(out of full screen)", lambda: not window.is_fullscreen() and snippets.menu.get_mapped()

    def run_broadcast(self, first, broadcast):
        window, text = self.window, Flickterm.terminal_get_text
        second = Flickterm.window_open_terminal(window, Flickterm.Place.SPLIT_RIGHT, None, None, None, None)
        yield "a second terminal opens", lambda: "$" in text(second)
        label = broadcast.rows[second][0].get_child()
        Flickterm.terminal_run_command(second, "printf '\\033]7;file://localhost/usr/share\\007'")
        yield "the list follows the folder", lambda: label.get_label().endswith(": /usr/share")
        yield "all start selected", lambda: set(broadcast.selected()) == {first, second}
        # A stand-in for ssh, which goes by its file's name.
        ssh = os.path.join(Flickterm.get_config_dir("controls"), "ssh")
        with open(ssh, "w") as script:
            script.write("#!/bin/sh\nread line\n")
        os.chmod(ssh, 0o700)
        Flickterm.terminal_run_command(second, f"'{ssh}'")
        yield "ssh runs", lambda: Flickterm.terminal_get_program(second) == "ssh"
        broadcast.toggle.set_active(True)
        yield "it starts selected", lambda: set(broadcast.selected()) == {first, second}
        broadcast.toggle.set_active(False)
        Flickterm.terminal_run_command(second, "")
        yield "ssh ends", lambda: not Flickterm.terminal_is_busy(second)
        Flickterm.terminal_run_command(second, "sleep 60")
        yield "a program runs", lambda: Flickterm.terminal_is_busy(second)
        broadcast.toggle.set_active(True)
        yield "a busy terminal starts unselected", lambda: broadcast.selected() == [first]
        broadcast.toggle.set_active(False)
        Flickterm.terminal_send_input(second, GLib.Bytes.new(b"\x03"))
        yield "it ends", lambda: not Flickterm.terminal_is_busy(second)
        broadcast.toggle.set_active(True)
        yield "then it is selected again", lambda: set(broadcast.selected()) == {first, second}
        broadcast.rows[second][0].set_active(False)
        broadcast.toggle.set_active(False)
        broadcast.toggle.set_active(True)
        yield "the user's own choice stays", lambda: broadcast.selected() == [first]
        third = Flickterm.window_open_terminal(window, Flickterm.Place.TAB, None, None, None, None)
        yield "one opened meanwhile is selected", lambda: set(broadcast.selected()) == {first, third}
        Flickterm.terminal_close(third)
        yield "and gone from the list when it closes", lambda: broadcast.selected() == [first]
        broadcast.entry.grab_focus()
        yield "the command has the focus", lambda: window.get_focus() == broadcast.entry
        buffer = broadcast.entry.get_buffer()
        height = broadcast.send.get_height()
        whole = broadcast.send.measure(Gtk.Orientation.VERTICAL, -1)[0]   # with its padding
        yield "the bar is one line high", lambda: broadcast.bar.get_height() <= whole + 4
        buffer.set_text("one\ntwo\nthree")
        yield "it grows with the command", lambda: broadcast.bar.get_height() > whole + 10
        yield "its buttons do not", lambda: broadcast.send.get_height() == height
        buffer.set_text("")
        keys("type", "--delay", "30", "echo ")
        yield "it takes text", lambda: buffer.props.text == "echo "
        released = keys("key", "--delay", "60", "ctrl+shift+u", "4", "1", "Return")   # composes an A
        yield "Enter ends a composition", lambda: buffer.props.text == "echo A"
        yield "(Enter is released)", released
        keys("key", "Return")
        yield "and then sends", lambda: buffer.props.text == "" and "echo A" in text(first)
        yield "only where selected", lambda: "echo A" not in text(second)

        # A program that starts while the bar is open does not get the command.
        broadcast.rows[second][0].set_active(True)
        got = os.path.join(Flickterm.get_config_dir("controls"), "got")
        received = lambda: open(got).read() if os.path.exists(got) else None   # noqa: E731
        yield "both are selected again", lambda: set(broadcast.selected()) == {first, second}
        yield "(the keys are up)", keys("type", "--delay", "30", "echo $((40+2))")
        yield "a command is typed", lambda: buffer.props.text == "echo $((40+2))"
        Flickterm.terminal_run_command(second, f"cat >'{got}'")
        yield "a program starts meanwhile", lambda: Flickterm.terminal_get_program(second) == "cat" and received() == ""
        yield "(Enter is pressed)", keys("key", "Return")
        yield "the shell gets the command", lambda: buffer.props.text == "" and "\n42" in text(first)
        Flickterm.terminal_run_command(second, "end")
        yield "the program does not", lambda: received() == "end\n"
        yield "it is left out, and the bar says so", lambda: broadcast.selected() == [first] \
            and broadcast.skipped.get_mapped() and broadcast.skipped.get_label() == "Skipped 1 busy terminal"
        broadcast.rows[second][0].set_active(True)
        yield "(the keys are up again)", keys("type", "--delay", "30", "wanted")
        yield "one the user adds stays", lambda: buffer.props.text == "wanted" and set(broadcast.selected()) == {first, second} \
            and not broadcast.skipped.get_visible()
        yield "(Enter is pressed again)", keys("key", "Return")
        yield "and gets the command", lambda: received() == "end\nwanted\n"
        # With nothing but busy terminals, the command is kept.
        broadcast.toggle.set_active(False)
        broadcast.toggle.set_active(True)
        yield "opened again, it is left out", lambda: broadcast.selected() == [first]
        broadcast.rows[first][0].set_active(False)
        buffer.set_text("echo $((50+3))")
        Flickterm.terminal_send_input(second, GLib.Bytes.new(b"\x03"))
        yield "the program ends", lambda: not Flickterm.terminal_is_busy(second)
        yield "it can be looked at again", broadcast.send.get_sensitive
        broadcast.send.emit("clicked")
        yield "which selects it, and sends nothing yet", lambda: broadcast.selected() == [second] \
            and buffer.props.text == "echo $((50+3))"
        broadcast.send.emit("clicked")
        yield "then it is sent", lambda: buffer.props.text == "" and "\n53" in text(second)
