# SPDX-License-Identifier: GPL-3.0-or-later
"""The current folder below the tabs, part by part: a click goes to one, the
arrow after it lists the folders inside, and a path can be typed. At the end,
favorite and recent folders: the same as the Folders plugin's, which it does
not need."""

import json
import ntpath
import os
import posixpath
import re
import tempfile
import threading
from pathlib import Path

import gi

gi.require_version("Gdk", "4.0")
gi.require_version("Gtk", "4.0")
gi.require_version("Flickterm", "1")
from gi.repository import Flickterm, Gdk, Gio, GLib, GObject, Gtk, Pango


WINDOWS = os.name == "nt"
# The terminals run outside the sandbox: it does not see their folders.
SANDBOX = os.path.exists("/.flatpak-info")
# Also the Folders plugin's: what changes here (or its form) changes there.
STORE = Path(GLib.get_user_config_dir()) / "flickterm/plugins/folders/folders.json"
MAX_RECENT = 15
# A folder picked in a sandbox: .../doc/ID/its name[/below it].
PORTAL = re.compile(r"(/run/user/\d+|/run/flatpak)/doc/(?P<id>[^/]+)/(?P<name>[^/]+)(?P<below>/.*)?$")
MAX_ROWS = 200        # of a menu: the filter finds the others
FILTER_FROM = 8       # folders in a menu, for it to have a filter
BUSY_CHECK_MS = 300   # after the terminal's contents change
SAID_MS = 3000
CSS = """
.path-bar { min-height: 28px; padding: 3px 6px 3px 5px;
  border-top: 1px solid alpha(currentColor, .09); }
.path-bar .repainted { background: alpha(currentColor, .004); }
.path-bar button { min-height: 28px; min-width: 0; padding: 0 7px; border-radius: 7px; font-weight: normal; }
.path-bar button.crumb { color: alpha(currentColor, .84); }
.path-bar button.crumb.now { color: currentColor; font-weight: 600; }
.path-bar button.crumb.ahead { color: alpha(currentColor, .6); }
.path-bar .chevron > button { padding: 0 1px; }
.path-bar .chevron, .path-bar image.chevron { color: alpha(currentColor, .65); }
.path-bar image.chevron { min-width: 18px; }
.path-bar button.path-star, .path-bar button.path-close { min-width: 28px; padding: 0; }
.path-bar button.path-note { font-size: .9em; color: alpha(currentColor, .65); }
.path-bar button.path-note:not(:focus-visible) { background: none; }
.path-bar entry { min-height: 28px; border-radius: 7px; }
.path-menu button { min-height: 34px; padding: 0 10px; font-weight: normal; }
.path-menu button.path-tab { min-width: 30px; min-height: 30px; padding: 0; }
.path-menu .path-row { border-radius: 7px; }
.path-menu .path-row.on-path { background: alpha(currentColor, .14); }
.path-menu .path-row.on-path label { font-weight: 600; }
.path-menu list { background: none; }
.path-menu row { min-height: 34px; padding: 0 10px; border-radius: 7px; }
"""


# Paths. @windows says whose they are.

def paths(windows=WINDOWS):
    return ntpath if windows else posixpath


def key(path, windows=WINDOWS):
    """The same for two spellings of a folder."""
    module = paths(windows)
    return module.normcase(module.normpath(path))


def is_within(path, folder, windows=WINDOWS):
    """@path is @folder or in it."""
    path, folder = key(path, windows), key(folder, windows)
    separator = paths(windows).sep
    return path == folder or path.startswith(folder.rstrip(separator) + separator)


def split(path, top=None, windows=WINDOWS):
    """The folders from @top (or the root, where it is not in it) to @path."""
    module = paths(windows)
    parts = [module.normpath(path)]
    while not (top and key(parts[0], windows) == key(top, windows)):
        parent = module.dirname(parts[0])
        if parent == parts[0]:
            break
        parts.insert(0, parent)
    return parts


def name_of(path, windows=WINDOWS):
    return paths(windows).basename(path) or path   # "/" and "C:\\" have none


def place_of(path, home=None, windows=WINDOWS):
    """With ~ for the home folder, but as Windows shows it there."""
    path, home = paths(windows).normpath(path), home or GLib.get_home_dir()
    if not windows and is_within(path, home, windows):
        return "~" + path[len(posixpath.normpath(home)):]
    return path


def is_path(text, windows=WINDOWS):
    """What was typed names a folder, rather than looks for one."""
    return text.startswith("~") or "/" in text or text == ".." \
        or windows and ("\\" in text or text[1:2] == ":")


def resolve(text, here, home=None, windows=WINDOWS):
    module = paths(windows)
    if text == "~" or text[:2] in ("~/", "~\\" if windows else "~/"):
        text = module.join(home or GLib.get_home_dir(), text[2:])
    return module.normpath(module.join(here, text))


def typed_folder(text, windows=WINDOWS):
    """What was typed, as the folder to look in and the start of a name
    there; None if it is not a path."""
    if text == "~":
        return "~", ""
    cut = max(text.rfind("/"), text.rfind("\\") if windows else -1) + 1
    return (text[:cut], text[cut:]) if cut else None


def shown(path):
    return GLib.filename_display_name(path)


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


# What is kept.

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
    """Each window's star."""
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
        print(f"pathbar: not remembered: {error}")


def set_favorite(path, favorite):
    def change(folders):
        rest = without(folders["favorites"], path)
        if not favorite:
            folders["favorites"] = rest
        elif len(rest) == len(folders["favorites"]):
            rest.append(path)
            folders["favorites"] = sorted(rest, key=lambda p: (name_of(paths().normpath(p)).casefold(), p))
    change_folders(change)


def kept(kind):
    """The "favorites" or the "recent" ones; none if they cannot be read."""
    try:
        return read_folders()[kind]
    except (OSError, ValueError):
        return []


def is_favorite(path):
    return any(key(other) == key(path) for other in kept("favorites"))


def list_folders(path):
    """The names of the folders in @path."""
    names = []
    try:
        with os.scandir(path) as entries:
            for entry in entries:
                try:
                    if entry.is_dir():
                        names.append(entry.name)
                except OSError:
                    pass
    except (OSError, ValueError):   # ValueError: a zero byte in it
        pass
    return sorted(names, key=lambda name: (name.casefold(), name))


def matching(names, text, start=False):
    """Hidden folders only for who asks for them, with a dot."""
    text = text.casefold()
    return [name for name in names if (name.casefold().startswith(text) if start else text in name.casefold())
            and (not name.startswith(".") or text.startswith("."))]


def in_background(work, done):
    """A disk or a network can be slow: @done gets what @work returns."""
    def run():
        result = work()
        GLib.idle_add(lambda: done(result) and False)
    threading.Thread(target=run, daemon=True).start()


# Widgets.

def flat_button(icon=None, tooltip=None, child=None, css=()):
    button = Gtk.Button(focus_on_click=False)
    if icon:
        button.set_icon_name(icon)
    else:
        button.set_child(child)
    if tooltip:
        button.set_tooltip_text(tooltip)
        button.update_property([Gtk.AccessibleProperty.LABEL], [tooltip])
    for name in ("flat", *css):
        button.add_css_class(name)
    return button


def on_middle_click(widget, callback):
    """As links in a browser."""
    click = Gtk.GestureClick(button=Gdk.BUTTON_MIDDLE)
    click.connect("released", lambda _g, _n, x, y: widget.contains(x, y) and callback())
    widget.add_controller(click)


def control_held(widget):
    keyboard = widget.get_display().get_default_seat().get_keyboard()
    return bool(keyboard and keyboard.get_modifier_state() & (Gdk.ModifierType.CONTROL_MASK
                                                             | Gdk.ModifierType.META_MASK))


def clear(box):
    while child := box.get_first_child():
        box.remove(child)


def place(child, x, width, height):
    area = Gdk.Rectangle()
    area.x, area.y, area.width, area.height = x, 0, width, height
    child.size_allocate(area, -1)


class CrumbsLayout(Gtk.LayoutManager):
    """As many parts of the path as fit. Left out first are those after the
    current folder, from the end, then those before it, from the second on;
    these go to a menu."""

    def do_get_request_mode(self, _widget):
        return Gtk.SizeRequestMode.CONSTANT_SIZE

    def do_measure(self, widget, orientation, _for_size):
        crumbs = widget.crumbs
        sizes = [crumb.measure(orientation, -1)[:2] for crumb in crumbs]
        fold = widget.fold.measure(orientation, -1)[:2]
        if orientation == Gtk.Orientation.VERTICAL:
            return max(s[0] for s in [fold, *sizes]), max(s[1] for s in [fold, *sizes]), -1, -1
        if not crumbs:
            return 0, 0, -1, -1
        least = sizes[widget.now][0] + (sizes[0][0] if widget.now else 0) + (fold[1] if widget.now > 1 else 0)
        return least, max(least, sum(s[1] for s in sizes)), -1, -1

    def do_allocate(self, widget, width, height, _baseline):
        crumbs = widget.crumbs
        sizes = [crumb.measure(Gtk.Orientation.HORIZONTAL, -1)[:2] for crumb in crumbs]
        fold = widget.fold.measure(Gtk.Orientation.HORIZONTAL, -1)[1]
        shows, folded = list(range(len(crumbs))), []

        def too_wide():
            return sum(sizes[i][1] for i in shows) + (fold if folded else 0) > width
        while shows and shows[-1] > widget.now and too_wide():
            shows.pop()
        while len(shows) > 2 and too_wide():
            folded.append(shows.pop(1))
        widget.folded = folded
        widget.fold.set_child_visible(bool(folded))
        x = 0
        for i, crumb in enumerate(crumbs):
            crumb.set_child_visible(i in shows)
            if i not in shows:
                continue
            rest = sum(sizes[j][0] for j in shows if j > i) + (fold if folded and i == 0 else 0)
            size = max(sizes[i][0], min(sizes[i][1], width - x - rest))
            place(crumb, x, size, height)
            x += size
            if folded and i == 0:
                place(widget.fold, x, fold, height)
                x += fold



class BrowserLayout(Gtk.LayoutManager):
    """The path, what is said, and the favorites at the end. What is said has its
    room before the path, which can fold, but at most half."""

    def do_get_request_mode(self, _widget):
        return Gtk.SizeRequestMode.CONSTANT_SIZE

    def do_measure(self, widget, orientation, _for_size):
        sizes = [child.measure(orientation, -1)[:2] for child in widget if child.get_visible()]
        combine = max if orientation == Gtk.Orientation.VERTICAL else sum
        return combine(s[0] for s in sizes), combine(s[1] for s in sizes), -1, -1

    def do_allocate(self, widget, width, height, _baseline):
        path, note, favorites = widget
        across = Gtk.Orientation.HORIZONTAL
        end = favorites.measure(across, -1)[1] if favorites.get_visible() else 0
        width -= end
        path_least, path_whole = path.measure(across, -1)[:2]
        note_least, note_whole = note.measure(across, -1)[:2]
        said = max(note_least, min(note_whole, width // 2, width - path_least))
        size = max(path_least, min(path_whole, width - said))
        place(path, 0, size, height)
        place(note, size, max(width - size, note_least), height)
        if end:
            place(favorites, width, end, height)


class Crumbs(Gtk.Box):
    def __init__(self, fold):
        super().__init__()
        self.set_layout_manager(CrumbsLayout())
        self.fold = fold
        self.crumbs, self.now, self.folded = [], 0, []
        self.append(fold)

    def replace(self, crumbs, now):
        for crumb in self.crumbs:
            self.remove(crumb)
        self.crumbs, self.now, self.folded = crumbs, now, []
        for crumb in crumbs:
            self.append(crumb)


class PathBar(Gtk.Box):
    def __init__(self, window):
        super().__init__()
        self.add_css_class("path-bar")
        self.window = window
        self.terminal = self.here = None
        self.trails = {}     # terminal: the deepest folder of the way it went
        self.seen = {}       # terminal: the last folder it was in
        self.drawn = None
        self.program = None  # what runs in the terminal, "" if that is not known
        self.said = self.said_id = self.busy_id = self.terminal_handler = 0
        self.leaving = 0     # until when the focus is kept out of the bar
        self.menu = None     # the open context menu

        fold_menu = self.menu_button("view-more-horizontal-symbolic", "Show Hidden Folders", self.fill_fold)
        fold = Gtk.Box()
        fold.append(fold_menu)
        fold.append(self.separator())
        self.crumbs = Crumbs(fold)
        self.note = Gtk.Label(xalign=1, hexpand=True, ellipsize=Pango.EllipsizeMode.END)
        self.edit_button = flat_button(child=self.note, css=("path-note",))
        self.edit_button.set_hexpand(True)
        self.edit_button.set_size_request(24, -1)
        self.edit_button.set_cursor_from_name("text")
        self.edit_button.update_property([Gtk.AccessibleProperty.LABEL], ["Edit Path"])
        self.edit_button.set_has_tooltip(True)
        self.edit_button.connect("query-tooltip", self.edit_tooltip)
        self.edit_button.connect("clicked", lambda _: self.start_edit())
        self.star = flat_button("non-starred-symbolic", "Add to Favorites", css=("path-star",))
        self.star.connect("clicked", lambda _: self.toggle_favorite(self.here))
        self.favorites_menu = self.menu_button("pan-down-symbolic", "Favorite and Recent Folders", self.fill_favorites)
        self.favorites_menu.get_popover().set_halign(Gtk.Align.END)
        self.favorites = Gtk.Box()
        self.favorites.append(self.star)
        self.favorites.append(self.favorites_menu)
        self.browser = Gtk.Box(hexpand=True)
        self.browser.set_layout_manager(BrowserLayout())
        for widget in (self.crumbs, self.edit_button, self.favorites):
            self.browser.append(widget)
        self.append(self.browser)
        self.build_editor()
        self.focus_handler = window.connect("notify::focus-widget", self.on_focus)

    def close(self):
        """The plugin goes, or its window."""
        self.window.disconnect(self.focus_handler)
        self.follow(None)
        self.drop_menu()
        self.matches.unparent()
        for source in (self.said_id, self.busy_id):
            if source:
                GLib.source_remove(source)
        self.said_id = self.busy_id = 0
        self.window = None

    # The terminal.

    def follow(self, terminal):
        if terminal == self.terminal:
            return
        self.stop_edit()
        if self.terminal is not None and self.terminal_handler:
            self.terminal.disconnect(self.terminal_handler)
        self.terminal, self.terminal_handler, self.program = terminal, 0, None
        self.set_visible(terminal is not None)
        # What runs is asked for when something has happened there. Not in the
        # sandbox: it would have to ask the system each time.
        if terminal is not None and not SANDBOX:
            self.terminal_handler = terminal.connect("contents-changed", self.on_contents)
            self.check_busy()
        self.show_note()

    def on_contents(self, _terminal):
        if not self.busy_id:
            self.busy_id = GLib.timeout_add(BUSY_CHECK_MS, self.on_busy_check)

    def on_busy_check(self):
        self.busy_id = 0
        self.check_busy()
        return GLib.SOURCE_REMOVE

    def check_busy(self):
        busy = self.terminal is not None and Flickterm.terminal_is_busy(self.terminal)
        program = (Flickterm.terminal_get_program(self.terminal) or "") if busy else None
        if program != self.program:
            self.program = program
            self.show_note()

    def show_folder(self, directory):
        self.here = directory
        if not directory or self.terminal is None:
            return
        trail = self.trails.get(self.terminal)
        if trail is None or not is_within(trail, directory):
            self.trails[self.terminal] = directory
        # Only where a terminal goes, not each look at another tab.
        if self.seen.get(self.terminal) != directory:
            self.seen[self.terminal] = directory
            remember(directory)
        self.draw()

    def forget(self, terminal):
        self.trails.pop(terminal, None)
        self.seen.pop(terminal, None)

    def to_terminal(self):
        """GTK gives the focus back to a closed menu's button, a moment
        later: it is kept out of the bar for that long."""
        self.leaving = GLib.get_monotonic_time() + 200_000
        if self.window is None:
            return
        terminal = Flickterm.window_get_active_terminal(self.window)
        if terminal is not None:
            Flickterm.terminal_focus(terminal)

    def on_focus(self, window, _pspec):
        focus = window.get_focus()
        if focus is None:
            return
        inside = focus == self or focus.is_ancestor(self)
        if self.editor.get_visible():
            if focus.is_ancestor(self.editor):
                return
            if inside and GLib.get_monotonic_time() < self.leaving:
                self.entry.grab_focus()
            else:
                self.stop_edit()
        elif inside and focus.get_ancestor(Gtk.Popover) is None and GLib.get_monotonic_time() < self.leaving:
            self.to_terminal()

    def go(self, path, new_tab=False):
        """In this tab, or a new one where a program runs: a command for the
        shell would go to that."""
        if not SANDBOX and not os.path.isdir(path):
            self.say("This folder is not there anymore.")
            if self.terminal in self.trails and is_within(self.trails[self.terminal], path):
                self.trails[self.terminal] = self.here
                self.draw()
            self.to_terminal()
            return
        self.stop_edit()
        terminal = Flickterm.window_get_active_terminal(self.window)
        stays = not new_tab and self.here is not None and key(path) == key(self.here)
        if stays or not new_tab and terminal is not None and Flickterm.terminal_change_directory(terminal, path):
            self.to_terminal()
        else:
            Flickterm.window_open_terminal(self.window, Flickterm.Place.TAB, None, path, None, None)

    def repaint(self):
        """All of it, with a tint nobody can see: GTK paints only what it finds
        changed, and leaves the top of letters that were there before."""
        if self.browser.has_css_class("repainted"):
            self.browser.remove_css_class("repainted")
        else:
            self.browser.add_css_class("repainted")

    # The path.

    def draw(self):
        home = GLib.get_home_dir()
        folders = split(self.trails[self.terminal], home if is_within(self.here, home) else None)
        now = next(i for i, path in enumerate(folders) if key(path) == key(self.here))
        self.update_star()
        if (folders, now) == self.drawn:
            return
        self.drawn = (folders, now)
        self.drop_menu()
        crumbs = [self.crumb(path, i, now, i == len(folders) - 1) for i, path in enumerate(folders)]
        self.crumbs.replace(crumbs, now)
        self.repaint()

    def crumb(self, path, index, now, last):
        place = shown(place_of(path))
        if key(path) == key(GLib.get_home_dir()):
            child, name = Gtk.Image(icon_name="go-home-symbolic"), "Home"
        else:
            name = shown(name_of(path))
            child = Gtk.Label(label=name, ellipsize=Pango.EllipsizeMode.MIDDLE, max_width_chars=40)
        css = ("crumb", "now") if index == now else ("crumb", "ahead") if index > now else ("crumb",)
        button = flat_button(child=child, tooltip=place, css=css)
        button.update_property([Gtk.AccessibleProperty.LABEL], [name])
        button.connect("clicked", lambda b: self.go(path, control_held(b)))
        on_middle_click(button, lambda: self.go(path, True))
        right = Gtk.GestureClick(button=Gdk.BUTTON_SECONDARY)
        right.connect("pressed", lambda *_: self.show_menu(button, path))
        button.add_controller(right)
        keys = Gtk.EventControllerKey()
        keys.connect("key-pressed", lambda _c, value, _code, state: self.show_menu(button, path)
                     if value == Gdk.KEY_Menu or value == Gdk.KEY_F10 and state & Gdk.ModifierType.SHIFT_MASK else False)
        button.add_controller(keys)
        box = Gtk.Box()
        box.path = path
        box.append(button)
        if SANDBOX:
            if not last:
                box.append(self.separator())
            return box
        inside = self.menu_button("pan-end-symbolic", f"Folders in {place}", lambda popover: self.fill_folders(popover, path))
        inside.set_visible(not last)
        box.append(inside)
        if last:   # the others have the next one
            in_background(lambda: bool(matching(list_folders(path), "")), inside.set_visible)
        return box

    @staticmethod
    def separator():
        image = Gtk.Image(icon_name="pan-end-symbolic")
        image.add_css_class("chevron")
        return image

    # Menus.

    def menu_button(self, icon, tooltip, fill):
        popover = Gtk.Popover(has_arrow=False, halign=Gtk.Align.START)
        popover.add_css_class("path-menu")
        button = Gtk.MenuButton(icon_name=icon, tooltip_text=tooltip, popover=popover, has_frame=False)
        button.add_css_class("chevron")
        button.update_property([Gtk.AccessibleProperty.LABEL], [tooltip])
        popover.connect("show", fill)
        popover.connect("closed", lambda _: self.to_terminal())
        if icon == "pan-end-symbolic":
            button.connect("notify::active", lambda b, _: b.set_icon_name("pan-down-symbolic" if b.get_active() else icon))
        return button

    def folder_row(self, popover, path, starred=None):
        name = "Home" if key(path) == key(GLib.get_home_dir()) else shown(name_of(path))
        text = Gtk.Box(spacing=9)
        icon = Gtk.Image(icon_name="folder-symbolic")
        icon.add_css_class("dim-label")
        text.append(icon)
        label = Gtk.Label(label=name, xalign=0, ellipsize=Pango.EllipsizeMode.END)
        if starred is not None:   # a favorite or a recent one, from anywhere
            both = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, valign=Gtk.Align.CENTER, margin_top=4, margin_bottom=4)
            where = Gtk.Label(label=shown(place_of(path)), xalign=0, ellipsize=Pango.EllipsizeMode.MIDDLE)
            where.add_css_class("caption")
            where.add_css_class("dim-label")
            both.append(label)
            both.append(where)
            label = both
        text.append(label)

        def open_it(new_tab):
            popover.popdown()
            self.go(path, new_tab)
        go = flat_button(child=text)
        go.set_hexpand(True)
        go.path = path
        go.connect("clicked", lambda b: open_it(control_held(b)))
        on_middle_click(go, lambda: open_it(True))
        tab = flat_button("tab-new-symbolic", "Open in New Tab", css=("path-tab",))
        tab.set_valign(Gtk.Align.CENTER)
        tab.connect("clicked", lambda _: open_it(True))
        row = Gtk.Box()
        row.add_css_class("path-row")
        row.append(go)
        row.append(tab)
        if starred is not None:
            star = flat_button("starred-symbolic" if starred else "non-starred-symbolic",
                               "Remove from Favorites" if starred else "Add to Favorites", css=("path-tab",))
            star.set_valign(Gtk.Align.CENTER)
            star.connect("clicked", lambda _: self.toggle_favorite(path) and self.fill_favorites(popover))
            row.append(star)
        return row

    @staticmethod
    def rows_box(popover, above=None, below=None, width=236, height=300):
        rows = Gtk.Box(orientation=Gtk.Orientation.VERTICAL)
        scroll = Gtk.ScrolledWindow(child=rows, propagate_natural_height=True, max_content_height=height,
                                    hscrollbar_policy=Gtk.PolicyType.NEVER)
        box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=6, width_request=width)
        for part in (above, scroll, below):
            if part:
                box.append(part)
        popover.set_child(box)
        return rows

    def fill_fold(self, popover):
        rows = self.rows_box(popover)
        for i in self.crumbs.folded:
            rows.append(self.folder_row(popover, self.crumbs.crumbs[i].path))
        rows.child_focus(Gtk.DirectionType.TAB_FORWARD)

    def fill_favorites(self, popover):
        choose = Gtk.Button(label="Choose Folder…", tooltip_text="Add another folder to your favorites")
        choose.connect("clicked", lambda _: self.choose(popover))
        rows = self.rows_box(popover, below=choose, width=320, height=420)
        try:
            folders = read_folders()
        except (OSError, ValueError):
            choose.set_sensitive(False)
            rows.append(Gtk.Label(label="Could not read your folders.", margin_top=12, margin_bottom=12))
            return

        def section(title, some, starred, button=None):
            heading = Gtk.Box(margin_start=10, margin_top=4, margin_bottom=2)
            label = Gtk.Label(label=title, xalign=0, hexpand=True)
            label.add_css_class("caption-heading")
            label.add_css_class("dim-label")
            heading.append(label)
            if button:
                heading.append(button)
            rows.append(heading)
            for path in some:
                row = self.folder_row(popover, path, starred)
                if self.here and key(path) == key(self.here):
                    row.add_css_class("on-path")
                rows.append(row)
        starred = {key(path) for path in folders["favorites"]}
        recent = [path for path in folders["recent"] if key(path) not in starred]
        if starred:
            section("Favorites", folders["favorites"], True)
        if recent:
            forget = flat_button(child=Gtk.Label(label="Clear"))
            forget.connect("clicked", lambda _: self.clear_recent(popover))
            section("Recent", recent, False, forget)
        if not starred and not recent:
            rows.append(Gtk.Label(label="Folders you visit show up here.", margin_top=12, margin_bottom=12))
        first = next((row for row in rows if row.has_css_class("path-row")), None)
        (first.get_first_child() if first else choose).grab_focus()

    def fill_folders(self, popover, path):
        popover.set_child(Gtk.Box(width_request=236))
        in_background(lambda: list_folders(path), lambda names: self.window and popover.get_visible()
                      and self.list_in(popover, path, names))

    def list_in(self, popover, path, names):
        trail = self.trails.get(self.terminal, "")
        join = paths().join
        # The one on the way is listed, a hidden one too.
        on_path = next((n for n in names if trail and is_within(trail, join(path, n))), None)
        plain = [n for n in names if not n.startswith(".") or n == on_path]
        search = Gtk.SearchEntry(placeholder_text="Filter folders") if len(plain) >= FILTER_FROM else None
        rows = self.rows_box(popover, search)

        def fill(*_):
            clear(rows)
            text = search.get_text().strip() if search else ""
            found = matching(names, text) if text else plain
            for name in found[:MAX_ROWS]:
                row = self.folder_row(popover, join(path, name))
                if name == on_path:
                    row.add_css_class("on-path")
                rows.append(row)
            if len(found) > MAX_ROWS or not found:
                more = Gtk.Label(label="Filter to find the others" if found else "No folders match", xalign=0,
                                 margin_top=8, margin_bottom=8, margin_start=10)
                more.add_css_class("dim-label")
                rows.append(more)

        def first(*_):
            row = rows.get_first_child()
            if isinstance(row, Gtk.Box):
                popover.popdown()
                self.go(row.get_first_child().path, control_held(self))
        fill()
        if search:
            search.connect("changed", fill)   # not "search-changed": Enter can come before that
            search.connect("activate", first)
            search.connect("stop-search", lambda _: popover.popdown())
            search.grab_focus()
        else:
            rows.child_focus(Gtk.DirectionType.TAB_FORWARD)

    def show_menu(self, button, path):
        self.drop_menu()
        group, menu, last = Gio.SimpleActionGroup(), Gio.Menu(), Gio.Menu()

        def item(section, name, title, act, accel=None):
            action = Gio.SimpleAction.new(name, None)
            action.connect("activate", lambda *_: act())
            group.add_action(action)
            entry = Gio.MenuItem.new(title, f"path.{name}")
            if accel:
                entry.set_attribute_value("accel", GLib.Variant("s", accel))
            section.append_item(entry)
        item(menu, "new-tab", "Open in New Tab", lambda: self.go(path, True))
        item(menu, "copy", "Copy Path", lambda: self.copy(path))
        item(menu, "star", "Remove from Favorites" if is_favorite(path) else "Add to Favorites",
             lambda: self.toggle_favorite(path))
        trigger = self.edit_trigger()
        item(last, "edit", "Edit Path", self.start_edit, trigger and trigger.to_string().split("|")[0])
        menu.append_section(None, last)
        self.menu = Gtk.PopoverMenu.new_from_model(menu)
        self.menu.set_has_arrow(False)
        self.menu.set_halign(Gtk.Align.START)
        self.menu.insert_action_group("path", group)
        self.menu.set_parent(button)
        self.menu.connect("closed", self.on_menu_closed)
        self.menu.popup()
        return True

    def on_menu_closed(self, menu):
        # Its action comes after this.
        GLib.idle_add(lambda: menu == self.menu and self.drop_menu() and False)
        if not self.editor.get_visible():
            self.to_terminal()

    def drop_menu(self):
        if self.menu is not None:
            menu, self.menu = self.menu, None
            menu.unparent()

    def copy(self, path):
        self.window.get_clipboard().set(shown(path))
        self.say("Path copied")

    # What is said at the right.

    def say(self, text):
        if self.said_id:
            GLib.source_remove(self.said_id)
        self.said = text
        self.said_id = GLib.timeout_add(SAID_MS, self.said_enough)
        self.show_note()

    def said_enough(self):
        self.said = self.said_id = 0
        self.show_note()
        return GLib.SOURCE_REMOVE

    def show_note(self):
        busy = "" if self.program is None else \
            f"{shown(self.program) or 'A program'} is running. Folders open in a new tab."
        if self.note.get_label() != (self.said or busy):
            self.note.set_label(self.said or busy)
            self.repaint()

    # Favorites.

    def update_star(self):
        if not self.here:
            return
        starred = is_favorite(self.here)
        title = "Remove from Favorites" if starred else "Add to Favorites"
        self.star.set_icon_name("starred-symbolic" if starred else "non-starred-symbolic")
        self.star.set_tooltip_text(title)
        self.star.update_property([Gtk.AccessibleProperty.LABEL], [title])

    def toggle_favorite(self, path):
        """Whether it could."""
        if not path:
            return False
        favorite = not is_favorite(path)
        try:
            set_favorite(path, favorite)
        except (OSError, ValueError):
            self.say("Could not save your folders.")
            return False
        self.say("Added to Favorites" if favorite else "Removed from Favorites")
        return True

    def show_favorites(self):
        if self.terminal is not None:
            self.stop_edit()
            self.favorites_menu.popup()

    def clear_recent(self, popover):
        try:
            change_folders(lambda folders: folders.update(recent=[]))
        except (OSError, ValueError):
            self.say("Could not save your folders.")
            return
        self.fill_favorites(popover)

    def choose(self, popover):
        popover.popdown()
        Gtk.FileDialog(title="Add Favorite").select_folder(self.window, None, self.chosen)

    def chosen(self, dialog, result):
        try:
            path = dialog.select_folder_finish(result).get_path()
        except GLib.Error:
            return   # cancelled
        if self.window is None:
            return   # turned off meanwhile
        if path is None:
            self.say("This folder cannot be used in a terminal.")
        elif is_favorite(real_path(path)) or self.toggle_favorite(real_path(path)):
            self.show_favorites()

    # Typing a path.

    def edit_trigger(self):
        """The keys for it now: the user can have changed them."""
        for controller in self.window.observe_controllers():
            if isinstance(controller, Gtk.ShortcutController):
                for shortcut in controller:
                    action = shortcut.get_action()
                    if isinstance(action, Gtk.NamedAction) and action.get_action_name() == "win.plugin.pathbar.edit":
                        return shortcut.get_trigger()
        return None

    def edit_tooltip(self, _button, _x, _y, _keyboard, tooltip):
        trigger = self.edit_trigger()
        tooltip.set_text(f"Edit Path ({trigger.to_label(self.get_display())})" if trigger else "Edit Path")
        return True

    def build_editor(self):
        self.editor = Gtk.Box(spacing=6, hexpand=True, visible=False)
        self.entry = Gtk.Entry(hexpand=True)
        self.entry.update_property([Gtk.AccessibleProperty.LABEL], ["Path"])
        self.entry.connect("changed", self.on_typed)
        self.entry.connect("activate", lambda _: self.when_listed(self.enter))
        keys = Gtk.EventControllerKey(propagation_phase=Gtk.PropagationPhase.CAPTURE)
        keys.connect("key-pressed", self.on_edit_key)
        self.entry.add_controller(keys)
        cancel = flat_button("window-close-symbolic", "Cancel", css=("path-close",))
        cancel.connect("clicked", lambda _: self.cancel_edit())
        self.editor.append(self.entry)
        self.editor.append(cancel)
        self.append(self.editor)

        self.heading = Gtk.Label(xalign=0, margin_start=10, margin_top=4)
        self.heading.add_css_class("caption-heading")
        self.heading.add_css_class("dim-label")
        self.list = Gtk.ListBox(can_focus=False)
        self.list.connect("row-activated", lambda _, row: self.go(row.path, control_held(self)))
        self.view = Gtk.Viewport(child=self.list)
        self.scroll = Gtk.ScrolledWindow(child=self.view, propagate_natural_height=True, max_content_height=180,
                                         hscrollbar_policy=Gtk.PolicyType.NEVER, can_focus=False)
        self.problem = Gtk.Label(xalign=0, margin_start=10, visible=False)
        self.problem.add_css_class("error")
        hints = Gtk.Box(spacing=16, margin_start=10, margin_end=10, margin_top=4, margin_bottom=4)
        for text in ("Tab completes", "Enter goes there", "Ctrl+Enter new tab"):
            if SANDBOX and text.startswith("Tab"):
                continue
            hint = Gtk.Label(label=text, ellipsize=Pango.EllipsizeMode.END)
            hint.add_css_class("caption")
            hint.add_css_class("dim-label")
            hints.append(hint)
        box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=6)
        for widget in (self.heading, self.scroll, self.problem, Gtk.Separator(), hints):
            box.append(widget)
        self.matches = Gtk.Popover(child=box, autohide=False, has_arrow=False, halign=Gtk.Align.START, can_focus=False)
        self.matches.add_css_class("path-menu")
        self.matches.set_parent(self.editor)
        self.listed = None      # (a folder, the names in it)
        self.wanted = None      # the folder being read
        self.waiting = None     # a key that came before its names

    def start_edit(self):
        if self.window is None or self.terminal is None or not self.here:
            return
        self.matches.set_size_request(min(400, self.browser.get_width()), -1)
        self.browser.set_visible(False)
        self.editor.set_visible(True)
        place = shown(place_of(self.here))
        separator = paths().sep
        self.listed = self.wanted = self.waiting = None
        self.entry.set_text("")
        self.entry.set_text(place if place.endswith(separator) else place + separator)
        self.entry.grab_focus()   # all of it selected
        self.matches.popup()

    def stop_edit(self):
        if self.editor.get_visible():
            self.matches.popdown()
            self.wanted = self.waiting = None
            self.editor.set_visible(False)
            self.browser.set_visible(True)

    def cancel_edit(self):
        self.stop_edit()
        self.to_terminal()

    def on_typed(self, _entry):
        self.problem.set_visible(False)
        self.waiting = None
        typed = typed_folder(self.entry.get_text())
        folder = resolve(typed[0], self.here) if typed and not SANDBOX else None
        if folder is None or self.listed and self.listed[0] == folder:
            self.wanted = None
            self.show_matches()
        elif folder != self.wanted:
            self.wanted = folder
            in_background(lambda: list_folders(folder), lambda names: self.on_listed(folder, names))

    def on_listed(self, folder, names):
        if self.window is None or folder != self.wanted:
            return
        self.listed, self.wanted = (folder, names), None
        self.show_matches()
        if self.waiting:
            waiting, self.waiting = self.waiting, None
            waiting()

    def when_listed(self, act):
        if self.wanted is None:
            act()
        else:
            self.waiting = act

    def exact(self):
        """The folder typed, if it is one."""
        text = self.entry.get_text()
        if not is_path(text) or "\0" in text:
            return None
        path = resolve(text, self.here)
        return path if SANDBOX or os.path.isdir(path) else None

    def show_matches(self):
        text = self.entry.get_text()
        typed = typed_folder(text)
        if typed:
            folder, names = self.listed or ("", [])
            found = [(paths().join(folder, name), "") for name in matching(names, typed[1], True)]
            title = "" if SANDBOX else "Folders" if found else "No folders here"
        else:
            found = [(path, shown(place_of(path))) for path in kept("recent")
                     if text.casefold() in shown(place_of(path)).casefold()]
            title = "Visited" if found else "No visited folder matches"
        self.heading.set_label(title)
        self.heading.set_visible(bool(title))
        clear(self.list)
        for path, place in found[:MAX_ROWS]:
            box = Gtk.Box(spacing=10)
            box.append(Gtk.Label(label=shown(name_of(path)), xalign=0, ellipsize=Pango.EllipsizeMode.END))
            if place:
                where = Gtk.Label(label=place, xalign=0, ellipsize=Pango.EllipsizeMode.MIDDLE)
                where.add_css_class("caption")
                where.add_css_class("dim-label")
                box.append(where)
            row = Gtk.ListBoxRow(child=box)
            row.path = path
            self.list.append(row)
        self.scroll.set_visible(bool(found))
        # A folder that is typed in full is the one meant.
        self.select(None if self.exact() else self.list.get_row_at_index(0))

    def select(self, row):
        self.list.select_row(row)
        if row:
            self.view.scroll_to(row, None)

    def enter(self, new_tab=False):
        row = self.list.get_selected_row()
        path = row.path if row else self.exact()
        if path:
            self.go(path, new_tab)
        else:
            self.problem.set_label("There is no such folder.")
            self.problem.set_visible(True)

    def complete(self):
        row = self.list.get_selected_row() or self.list.get_row_at_index(0)
        if row:
            self.entry.set_text(shown(place_of(row.path)).rstrip(paths().sep) + paths().sep)
            self.entry.set_position(-1)

    def on_edit_key(self, _controller, value, _code, state):
        control = state & (Gdk.ModifierType.CONTROL_MASK | Gdk.ModifierType.META_MASK)
        if value == Gdk.KEY_Escape:
            self.cancel_edit()
        elif value in (Gdk.KEY_Return, Gdk.KEY_KP_Enter) and control:
            self.when_listed(lambda: self.enter(True))
        elif value == Gdk.KEY_Tab and not control:
            self.when_listed(self.complete)
        elif value in (Gdk.KEY_Down, Gdk.KEY_Up):
            row = self.list.get_selected_row()
            index = row.get_index() + (1 if value == Gdk.KEY_Down else -1) if row else 0
            self.select(self.list.get_row_at_index(max(index, 0)) or row)
        else:
            return False
        return True


class PathBarAddin(GObject.Object, Flickterm.WindowAddin):
    css = None

    def do_load(self, window):
        if PathBarAddin.css is None:
            PathBarAddin.css = Gtk.CssProvider()
            PathBarAddin.css.load_from_string(CSS)
            Gtk.StyleContext.add_provider_for_display(window.get_display(), PathBarAddin.css,
                                                      Gtk.STYLE_PROVIDER_PRIORITY_APPLICATION)
        self.bar = PathBar(window)
        self.add_bar(self.bar)
        self.add_action("edit", "Edit Path", "<Control><Shift>l", lambda *_: self.bar.start_edit())
        self.add_action("show", "Show Favorite and Recent Folders", None, lambda *_: self.bar.show_favorites())
        window.flickterm_path_bar = self.bar

    def do_unload(self, window):
        del window.flickterm_path_bar
        self.bar.close()

    def do_active_terminal_changed(self, window, terminal):
        self.bar.follow(terminal)
        if terminal is not None:
            self.bar.show_folder(Flickterm.terminal_get_directory(terminal))

    def do_active_directory_changed(self, window, directory):
        self.bar.show_folder(directory)

    def do_terminal_removed(self, window, terminal):
        self.bar.forget(terminal)
