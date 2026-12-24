# SPDX-License-Identifier: GPL-3.0-or-later
"""Recent and favorite folders, shared by all windows; a click goes to one in
the current tab."""

import json
import ntpath
import os
import posixpath
import re
import tempfile
from pathlib import Path

import gi

gi.require_version("Gdk", "4.0")
gi.require_version("Gtk", "4.0")
gi.require_version("Flickterm", "1")
from gi.repository import Flickterm, Gdk, Gio, GLib, GObject, Gtk, Pango


STORE = Path(GLib.get_user_config_dir()) / "flickterm/plugins/folders/folders.json"
MAX_RECENT = 15
SANDBOX = os.path.exists("/.flatpak-info")
# A folder picked in a sandbox: .../doc/ID/its name[/below it].
PORTAL = re.compile(r"(/run/user/\d+|/run/flatpak)/doc/(?P<id>[^/]+)/(?P<name>[^/]+)(?P<below>/.*)?$")


def get_host_paths(document):
    """The documents portal's GetHostPaths: the path of one, as bytes."""
    bus = Gio.bus_get_sync(Gio.BusType.SESSION, None)
    reply = bus.call_sync("org.freedesktop.portal.Documents", "/org/freedesktop/portal/documents",
                          "org.freedesktop.portal.Documents", "GetHostPaths", GLib.Variant("(as)", ([document],)),
                          GLib.VariantType("(a{say})"), Gio.DBusCallFlags.NONE, 2000, None)
    return bytes(reply.unpack()[0].get(document, b""))


def portal_host_path(document, granted):
    """Where a document of the desktop's portal really is, or None."""
    raw = b""
    try:
        raw = get_host_paths(document)
    except GLib.Error:   # an older portal has no such call
        pass
    if not raw:
        try:
            raw = os.getxattr(granted, "user.document-portal.host-path")
        except (AttributeError, OSError):   # not Linux; no such document
            return None
    return os.fsdecode(raw.split(b"\0", 1)[0]) or None


def real_path(path, sandbox=SANDBOX):
    """The folder as the terminals know it: they run outside the sandbox."""
    match = PORTAL.match(path)
    if match:
        granted = path[:match.end("name")]
        host = portal_host_path(match["id"], granted)
        return host + (match["below"] or "") if host else path
    if sandbox and path.startswith("/run/host/"):
        return path[len("/run/host"):]
    return path


def key(path, windows=os.name == "nt"):
    """The same for two spellings of a folder."""
    return ntpath.normcase(ntpath.normpath(path)) if windows else posixpath.normpath(path)


def title_and_place(path, home=None, windows=os.name == "nt"):
    """A folder's name, and where it is: with ~ for the home folder, but as
    Windows shows it there."""
    module = ntpath if windows else posixpath
    path = module.normpath(path)
    home = module.normpath(home or GLib.get_home_dir())
    name = module.basename(path) or path   # "/" and "C:\\" have none
    if not windows and (path == home or path.startswith(home.rstrip("/") + "/")):
        path = "~" + path[len(home):]
    return name, path


def shown(path):
    return GLib.filename_display_name(path)


def read_folders():
    try:
        data = json.loads(STORE.read_text(encoding="utf-8"))
    except FileNotFoundError:
        data = {}
    if not isinstance(data, dict):
        raise ValueError("Invalid folders")
    folders = {kind: data.get(kind, []) for kind in ("favorites", "recent")}
    if not all(isinstance(paths, list) and all(isinstance(path, str) and path and "\0" not in path for path in paths)
               for paths in folders.values()):
        raise ValueError("Invalid folders")
    return folders


def change_folders(change):
    """Change what is saved now: another window may have, meanwhile."""
    folders = read_folders()
    before = json.dumps(folders)
    change(folders)
    if json.dumps(folders) == before:
        return
    STORE.parent.mkdir(parents=True, exist_ok=True, mode=0o700)
    with tempfile.NamedTemporaryFile(dir=STORE.parent, mode="w", encoding="utf-8", delete=False) as out:
        try:
            json.dump(folders, out, indent=2)
            out.close()
            os.replace(out.name, STORE)
        finally:
            Path(out.name).unlink(missing_ok=True)
    tell_path_bars()


def tell_path_bars():
    """The Path Bar plugin, where it is on, shows whether a folder is a favorite."""
    for window in Flickterm.list_windows():
        bar = getattr(window, "flickterm_path_bar", None)
        if bar:
            bar.update_star()


def without(paths, path):
    return [other for other in paths if key(other) != key(path)]


def remember(path):
    path = real_path(path)
    if key(path) == key(GLib.get_home_dir()):
        return   # every new terminal starts there

    def change(folders):
        folders["recent"] = [path, *without(folders["recent"], path)][:MAX_RECENT]
    try:
        change_folders(change)
    except (OSError, ValueError) as error:
        print(f"folders: not remembered: {error}")


def set_favorite(path, favorite):
    def change(folders):
        rest = without(folders["favorites"], path)
        if not favorite:
            folders["favorites"] = rest
        elif len(rest) == len(folders["favorites"]):
            rest.append(path)
            folders["favorites"] = sorted(rest, key=lambda p: (title_and_place(p)[0].casefold(), p))
    change_folders(change)


class SharedFolders:
    """What the Path Bar plugin uses, as window.flickterm_folders."""

    @staticmethod
    def recent():
        try:
            return read_folders()["recent"]
        except (OSError, ValueError):
            return []

    @staticmethod
    def favorites():
        try:
            return read_folders()["favorites"]
        except (OSError, ValueError):
            return []

    @staticmethod
    def is_favorite(path):
        return any(key(other) == key(path) for other in SharedFolders.favorites())

    @staticmethod
    def set_favorite(path, favorite):
        """Whether it could be saved."""
        try:
            set_favorite(path, favorite)
        except (OSError, ValueError):
            return False
        return True


class FoldersAddin(GObject.Object, Flickterm.WindowAddin):
    def do_load(self, window):
        self.window = window
        self.seen = {}   # the last folder of each terminal
        self.popover = Gtk.Popover()
        self.popover.connect("show", self.fill)
        self.menu = Gtk.MenuButton(icon_name="flickterm-folder-symbolic", tooltip_text="Folders", popover=self.popover)
        self.add_start_button(self.menu)
        self.add_action("show", "Show Folders", None, lambda *_: self.menu.popup())
        window.flickterm_folders = SharedFolders
        tell_path_bars()

    def do_unload(self, window):
        self.window = None
        del window.flickterm_folders
        tell_path_bars()

    def do_active_directory_changed(self, window, directory):
        terminal = Flickterm.window_get_active_terminal(window)
        # Only where a terminal goes, not each look at another tab.
        if terminal is None or not directory or self.seen.get(terminal) == directory:
            return
        self.seen[terminal] = directory
        remember(directory)

    def do_terminal_removed(self, window, terminal):
        self.seen.pop(terminal, None)

    def fill(self, *_):
        box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=6, width_request=360)
        self.popover.set_child(box)
        self.status = Gtk.Label(visible=False, wrap=True)
        try:
            folders = read_folders()
        except (OSError, ValueError):
            self.fail("Could not read your folders.")
            box.append(self.status)
            return
        rows = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=2)
        self.first = None
        starred = {key(path) for path in folders["favorites"]}
        if folders["favorites"]:
            rows.append(self.heading("Favorites"))
            for path in folders["favorites"]:
                rows.append(self.row(path, True))
        recent = [path for path in folders["recent"] if key(path) not in starred]
        if recent:
            clear = Gtk.Button(label="Clear")
            clear.add_css_class("flat")
            clear.connect("clicked", self.clear)
            rows.append(self.heading("Recent", clear))
            for path in recent:
                rows.append(self.row(path, False))
        if self.first is None:
            rows.append(Gtk.Label(label="Folders you visit show up here.", margin_top=12, margin_bottom=12))
        box.append(Gtk.ScrolledWindow(child=rows, propagate_natural_height=True, max_content_height=420,
                                      hscrollbar_policy=Gtk.PolicyType.NEVER))
        box.append(self.status)
        directory = Flickterm.window_get_active_directory(self.window)
        current = real_path(directory) if directory else None
        add = Gtk.Button(label="Add Current Folder", hexpand=True, tooltip_text=shown(current) if current else None,
                         sensitive=current is not None and key(current) not in starred)
        add.connect("clicked", lambda _: self.star(current, True))
        choose = Gtk.Button(label="Choose Folder…", hexpand=True)
        choose.connect("clicked", self.choose)
        actions = Gtk.Box(spacing=6, homogeneous=True)
        actions.append(add)
        actions.append(choose)
        box.append(actions)
        (self.first or choose).grab_focus()

    @staticmethod
    def heading(text, button=None):
        box = Gtk.Box(margin_top=4, margin_start=6)
        label = Gtk.Label(label=text, xalign=0, hexpand=True)
        label.add_css_class("heading")
        box.append(label)
        if button:
            box.append(button)
        return box

    def row(self, path, favorite):
        name, place = title_and_place(path)
        text = Gtk.Box(orientation=Gtk.Orientation.VERTICAL)
        text.append(Gtk.Label(label=shown(name), xalign=0, ellipsize=Pango.EllipsizeMode.END))
        where = Gtk.Label(label=shown(place), xalign=0, ellipsize=Pango.EllipsizeMode.MIDDLE)
        where.add_css_class("caption")
        where.add_css_class("dim-label")
        text.append(where)
        go = Gtk.Button(child=text, hexpand=True, tooltip_text=shown(path))
        go.add_css_class("flat")
        go.connect("clicked", lambda _: self.open(path))
        middle = Gtk.GestureClick(button=Gdk.BUTTON_MIDDLE)   # as links in a browser
        middle.connect("released", lambda _g, _n, x, y: go.contains(x, y) and self.open(path, True))
        go.add_controller(middle)
        self.first = self.first or go
        tab = Gtk.Button(icon_name="tab-new-symbolic", valign=Gtk.Align.CENTER, tooltip_text="Open in New Tab")
        tab.add_css_class("flat")
        tab.connect("clicked", lambda _: self.open(path, True))
        star = Gtk.Button(icon_name="starred-symbolic" if favorite else "non-starred-symbolic", valign=Gtk.Align.CENTER,
                          tooltip_text="Remove from Favorites" if favorite else "Add to Favorites")
        star.add_css_class("flat")
        star.connect("clicked", lambda _: self.star(path, not favorite))
        row = Gtk.Box(spacing=4)
        row.append(go)
        row.append(tab)
        row.append(star)
        return row

    def fail(self, text):
        self.status.set_text(text)
        self.status.set_visible(True)

    def open(self, path, new_tab=False):
        # The sandbox does not see the folders the terminals do.
        if not SANDBOX and not os.path.isdir(path):
            self.fail("This folder is not there anymore.")
            return
        self.popover.popdown()
        terminal = Flickterm.window_get_active_terminal(self.window)
        # Where a program runs, a command for the shell would go to it.
        if new_tab or terminal is None or not Flickterm.terminal_change_directory(terminal, path):
            Flickterm.window_open_terminal(self.window, Flickterm.Place.TAB, None, path, None, None)

    def change(self, change, *args):
        try:
            change(*args)
        except (OSError, ValueError):
            self.fail("Could not save your folders.")
            return
        self.fill()

    def star(self, path, favorite):
        self.change(set_favorite, path, favorite)

    def clear(self, _button):
        self.change(change_folders, lambda folders: folders.update(recent=[]))

    def choose(self, _button):
        self.popover.popdown()
        Gtk.FileDialog(title="Add Favorite").select_folder(self.window, None, self.chosen)

    def chosen(self, dialog, result):
        try:
            path = dialog.select_folder_finish(result).get_path()
        except GLib.Error:
            return   # cancelled
        if self.window is None:
            return   # turned off meanwhile
        self.menu.popup()
        if path is None:
            self.fail("This folder cannot be used in a terminal.")
        else:
            self.star(real_path(path), True)
