# SPDX-License-Identifier: GPL-3.0-or-later
"""Favorite and recent folders: what is kept of them, and the menu that shows
them.

Two plugins have this file, as plugins cannot share any: folders/folders_menu.py
and pathbar/pathbar_menu.py. They are the same (a test looks), under two names,
as Python loads only one file of a name. Change both."""

import json
import ntpath
import os
import posixpath
import re
import sys
import tempfile
import threading
from pathlib import Path

import gi

gi.require_version("Adw", "1")
gi.require_version("Gdk", "4.0")
gi.require_version("Gtk", "4.0")
gi.require_version("Flickterm", "1")
from gi.repository import Adw, Flickterm, Gdk, Gio, GLib, GObject, Gtk, Pango


WINDOWS = os.name == "nt"
CTRL = "Cmd" if sys.platform == "darwin" else "Ctrl"
# The terminals run outside the sandbox: it does not see their folders.
SANDBOX = os.path.exists("/.flatpak-info")
STORE = Path(GLib.get_user_config_dir()) / "flickterm/plugins/folders/folders.json"
MAX_RECENT = 15
SLOW_MS = 3000   # for a folder's disk to answer
NO_ANSWER = "This folder is not answering."
WIDTH = 344
# A folder picked in a sandbox: .../doc/ID/its name[/below it].
PORTAL = re.compile(r"(/run/user/\d+|/run/flatpak)/doc/(?P<id>[^/]+)/(?P<name>[^/]+)(?P<below>/.*)?$")
# The path bar has rules for all buttons and entries in it: these say it all.
CSS = """
.folders-menu entry.search { min-height: 34px; border-radius: 9px; }
.folders-menu button { min-height: 0; min-width: 0; padding: 0 10px; border-radius: 7px; font-weight: normal; }
.folders-menu .folders-here { padding: 6px 4px 6px 10px; }
.folders-menu .folders-here-name { font-weight: 600; }
.folders-menu .folders-here button { min-height: 34px; padding: 0 12px; border-radius: 9px; font-weight: 700; }
.folders-menu .folders-here button.added { background: none; box-shadow: none; color: @accent_color; }
.folders-menu .folders-heading { min-height: 30px; padding-left: 10px; }
.folders-menu .folders-heading button { min-height: 26px; font-size: .82em; font-weight: 600; }
.folders-menu .folder-row { border-radius: 7px; }
.folders-menu .folder-row.active { background: alpha(currentColor, .09); }
.folders-menu .folder-row.dragged { opacity: .4; }
.folders-menu .folder-row.drop-above { border-radius: 0; box-shadow: 0 -2px 0 @accent_bg_color; }
.folders-menu .folder-row.drop-below { border-radius: 0; box-shadow: 0 2px 0 @accent_bg_color; }
.folders-menu .folder-row button.folder-go { min-height: 36px; background: none; }
.folders-menu .folder-row button.folder-act { min-height: 30px; min-width: 30px; padding: 0; }
.folders-menu .folder-row button.folder-remove { min-height: 28px; margin: 0 4px; font-size: .9em; font-weight: 600; }
.folders-menu .folder-row image.folder-icon { opacity: .7; }
.folders-menu .folder-row.missing .folder-name { opacity: .7; }
.folders-menu .folder-row.missing .folder-place { color: @warning_color; opacity: 1; }
.folders-menu .folders-notice { min-height: 36px; padding: 0 4px 0 10px; border-radius: 9px;
  background: alpha(currentColor, .06); font-size: .9em; }
.folders-menu .folders-notice button { min-height: 28px; font-weight: 700; color: @accent_color; }
.folders-menu .folders-hints { min-height: 28px; padding: 0 10px; }
.folders-menu button.folders-choose { min-height: 36px; }
.folder-dragged { min-height: 36px; min-width: 200px; padding: 0 10px; border-radius: 7px;
  background: @popover_bg_color; color: @popover_fg_color; border: 1px solid alpha(currentColor, .15); }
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


def is_home(path):
    return key(path) == key(GLib.get_home_dir())


def name_of(path, windows=WINDOWS):
    module = paths(windows)
    path = module.normpath(path)
    return module.basename(path) or path   # "/" and "C:\\" have none


def place_of(path, home=None, windows=WINDOWS):
    """With ~ for the home folder, but as Windows shows it there."""
    path, home = paths(windows).normpath(path), home or GLib.get_home_dir()
    if not windows and is_within(path, home, windows):
        return "~" + path[len(posixpath.normpath(home)):]
    return path


def shown(path):
    return GLib.filename_display_name(path)


def title_of(path):
    return "Home" if is_home(path) else shown(name_of(path))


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
    if not all(isinstance(some, list) and all(isinstance(path, str) and path and "\0" not in path for path in some)
               for some in folders.values()):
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
    """Where the Path Bar plugin is on, each window's star."""
    for window in Flickterm.list_windows():
        bar = getattr(window, "flickterm_path_bar", None)
        if bar:
            bar.update_star()


def without(some, path):
    return [other for other in some if key(other) != key(path)]


def remember(path):
    path = real_path(path)
    if is_home(path):
        return   # every new terminal starts there

    def change(folders):
        folders["recent"] = [path, *without(folders["recent"], path)][:MAX_RECENT]
    try:
        change_folders(change)
    except (OSError, ValueError) as error:
        print(f"folders: not remembered: {error}")


def set_favorite(path, favorite):
    """A new one goes last: their order is the user's."""
    def change(folders):
        rest = without(folders["favorites"], path)
        if not favorite:
            folders["favorites"] = rest
        elif len(rest) == len(folders["favorites"]):
            folders["favorites"].append(path)
    change_folders(change)


def move_favorite(path, target):
    """To where @target is, which makes room."""
    def change(folders):
        keys = [key(other) for other in folders["favorites"]]
        if key(path) in keys and key(target) in keys:
            index = keys.index(key(target))
            folders["favorites"].insert(index, folders["favorites"].pop(keys.index(key(path))))
    change_folders(change)


def kept(kind):
    """The "favorites" or the "recent" ones; none if they cannot be read."""
    try:
        return read_folders()[kind]
    except (OSError, ValueError):
        return []


def is_favorite(path):
    return any(key(other) == key(path) for other in kept("favorites"))


def search(text, some):
    """Those of @some with @text in their path: first where the name starts
    with it, then where it is in the name."""
    text, found, seen = text.casefold(), [], set()
    for path in some:
        if key(path) in seen or text not in shown(place_of(path)).casefold():
            continue
        seen.add(key(path))
        name = title_of(path).casefold()
        found.append((0 if name.startswith(text) else 1 if text in name else 2, path))
    return [path for _rank, path in sorted(found, key=lambda one: one[0])]


# Widgets.

def in_background(work, done):
    """A disk or a network can be slow: @done gets what @work returns."""
    def run():
        result = work()
        GLib.idle_add(lambda: done(result) and False)
    threading.Thread(target=run, daemon=True).start()


def check_folder(path, done):
    """Whether @path is a folder, for @done: None if nothing says so in time,
    as on a network disk that is gone. Waiting for that here would stop every
    window; an answer that comes later is left out."""
    waiting = []

    def answer(there):
        if waiting:
            timer = waiting.pop()
            if there is not None:
                GLib.source_remove(timer)
            done(there)

    def late():
        answer(None)
        return GLib.SOURCE_REMOVE
    waiting.append(GLib.timeout_add(SLOW_MS, late))
    in_background(lambda: os.path.isdir(path), answer)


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


def label(text="", css=(), **props):
    widget = Gtk.Label(label=text, **{"xalign": 0, "ellipsize": Pango.EllipsizeMode.END, **props})
    for name in css:
        widget.add_css_class(name)
    return widget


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


class Dragged(GObject.Object):
    """A favorite on its way to another place. A type of its own: nothing but
    this menu takes it."""


class Row(Gtk.Box):
    """A folder. What can be done with it shows while it is the active one."""

    def __init__(self, menu, path, favorite, text=""):
        super().__init__()
        self.add_css_class("folder-row")
        self.path, self.favorite, self.missing = path, favorite, False
        name = title_of(path)
        self.icon = Gtk.Image()
        self.icon.add_css_class("folder-icon")
        self.found = bool(text)
        self.name = label(name, ("folder-name",))
        at = name.lower().find(text.lower()) if text else -1
        if at >= 0:
            end = at + len(text)
            parts = [GLib.markup_escape_text(part) for part in (name[:at], name[at:end], name[end:])]
            self.name.set_markup(f"{parts[0]}<b>{parts[1]}</b>{parts[2]}")
        self.parent = shown(place_of(path if is_home(path) else paths().dirname(paths().normpath(path))))
        self.place = label("", ("folder-place", "caption", "dim-label"), xalign=1, hexpand=True,
                           ellipsize=Pango.EllipsizeMode.MIDDLE)
        inside = Gtk.Box(spacing=10)
        for part in (self.icon, self.name, self.place):
            inside.append(part)
        self.go = flat_button(child=inside, css=("folder-go",))
        self.go.set_tooltip_text(shown(path))
        self.go.set_hexpand(True)
        self.go.path = path
        self.go.connect("clicked", lambda b: menu.open(self, Flickterm.Place.TAB if control_held(b) else None))
        on_middle_click(self.go, lambda: menu.open(self, Flickterm.Place.TAB))

        self.actions = Gtk.Box(spacing=2, margin_end=3, visible=False)
        tab = flat_button("tab-new-symbolic", "Open in New Tab", css=("folder-act",))
        tab.connect("clicked", lambda _: menu.open(self, Flickterm.Place.TAB))
        star = flat_button("starred-symbolic" if favorite else "non-starred-symbolic",
                           "Remove from Favorites" if favorite else "Add to Favorites", css=("folder-act",))
        star.connect("clicked", lambda _: menu.toggle(path))
        for button in (tab, star):
            button.set_valign(Gtk.Align.CENTER)
            self.actions.append(button)
        self.remove_button = Gtk.Button(label="Remove", valign=Gtk.Align.CENTER, focus_on_click=False)
        self.remove_button.add_css_class("folder-remove")
        self.remove_button.connect("clicked", lambda _: menu.remove(path))
        for part in (self.go, self.actions, self.remove_button):
            self.append(part)

        right = Gtk.GestureClick(button=Gdk.BUTTON_SECONDARY)
        right.connect("pressed", lambda _g, _n, x, y: menu.show_menu(self, x, y))
        self.add_controller(right)
        focus = Gtk.EventControllerFocus()
        focus.connect("enter", lambda _: menu.activate(self))
        self.add_controller(focus)
        self.active = False
        self.set_missing(False)

    def set_active(self, active):
        self.active = active
        (self.add_css_class if active else self.remove_css_class)("active")
        self.actions.set_visible(active and not self.missing)

    def set_missing(self, missing):
        self.missing = missing
        (self.add_css_class if missing else self.remove_css_class)("missing")
        self.icon.set_from_icon_name("dialog-warning-symbolic" if missing else
                                     "starred-symbolic" if self.found and self.favorite else "flickterm-folder-symbolic")
        self.place.set_label("Not found" if missing else self.parent)
        self.remove_button.set_visible(missing)
        self.set_active(self.active)


class FoldersMenu:
    """What @button opens. @go takes a folder to go to in the current tab."""

    styled = False

    def __init__(self, window, button, go):
        self.window, self.button, self.go = window, button, go
        self.popover = Gtk.Popover()
        self.popover.connect("show", self.on_show)
        self.popover.connect("closed", lambda _: self.drop_menu())
        button.set_popover(self.popover)
        self.box = None      # built at the first use
        self.menu = None     # the open context menu
        self.rows, self.active = [], None
        self.missing = set()
        self.undo = None

    def close(self):
        """The plugin goes, or its window."""
        self.drop_menu()
        self.window = None

    def build(self):
        if not FoldersMenu.styled:
            FoldersMenu.styled = True
            provider = Gtk.CssProvider()
            provider.load_from_string(CSS)
            Gtk.StyleContext.add_provider_for_display(self.window.get_display(), provider,
                                                      Gtk.STYLE_PROVIDER_PRIORITY_APPLICATION)
        self.box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=6, width_request=WIDTH)
        self.box.add_css_class("folders-menu")
        self.search = Gtk.SearchEntry(placeholder_text="Search folders")
        self.search.update_property([Gtk.AccessibleProperty.LABEL], ["Search folders"])
        self.search.connect("changed", lambda _: self.fill())   # not "search-changed": Enter can come before that
        self.search.connect("activate", lambda _: self.enter())
        self.search.connect("stop-search", lambda _: self.popover.popdown())

        self.here = Gtk.Box(orientation=Gtk.Orientation.VERTICAL)
        self.here_row = Gtk.Box(spacing=10)
        self.here_row.add_css_class("folders-here")
        self.here_name = label(css=("folders-here-name",))
        self.here_path = label(css=("caption", "dim-label"), ellipsize=Pango.EllipsizeMode.MIDDLE)
        both = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, hexpand=True, valign=Gtk.Align.CENTER)
        both.append(self.here_name)
        both.append(self.here_path)
        self.here_icon, self.here_label = Gtk.Image(), Gtk.Label()
        inside = Gtk.Box(spacing=7)
        inside.append(self.here_icon)
        inside.append(self.here_label)
        self.here_button = Gtk.Button(child=inside, valign=Gtk.Align.CENTER, focus_on_click=False)
        self.here_button.connect("clicked", lambda _: self.toggle(self.current))
        for part in (Gtk.Image(icon_name="folder-open-symbolic"), both, self.here_button):
            self.here_row.append(part)
        self.here.append(self.heading_of("Current Folder"))
        self.here.append(self.here_row)

        self.list = Gtk.Box(orientation=Gtk.Orientation.VERTICAL)
        self.view = Gtk.Viewport(child=self.list)
        scroll = Gtk.ScrolledWindow(child=self.view, propagate_natural_height=True, max_content_height=428,
                                    hscrollbar_policy=Gtk.PolicyType.NEVER)

        self.notice = Gtk.Box(visible=False)
        self.notice.add_css_class("folders-notice")
        self.notice_label = label(hexpand=True)
        self.undo_button = flat_button(child=Gtk.Label(label="Undo"))
        self.undo_button.set_valign(Gtk.Align.CENTER)
        self.undo_button.connect("clicked", lambda _: self.do_undo())
        self.notice.append(self.notice_label)
        self.notice.append(self.undo_button)

        inside = Gtk.Box(spacing=10)
        inside.append(Gtk.Image(icon_name="list-add-symbolic"))
        inside.append(Gtk.Label(label="Choose Folder…"))
        self.choose_button = flat_button(child=inside, css=("folders-choose",))
        self.choose_button.connect("clicked", lambda _: self.choose())
        self.hints = Gtk.Box()
        self.hints.add_css_class("folders-hints")
        self.hints.append(label("Enter to go there", ("caption", "dim-label"), hexpand=True))
        self.hints.append(label(f"{CTRL}+Enter for a new tab", ("caption", "dim-label")))
        for part in (self.search, self.here, scroll, self.notice, Gtk.Separator(), self.choose_button, self.hints):
            self.box.append(part)

        keys = Gtk.EventControllerKey(propagation_phase=Gtk.PropagationPhase.CAPTURE)
        keys.connect("key-pressed", self.on_key)
        self.box.add_controller(keys)
        self.pointer = None
        motion = Gtk.EventControllerMotion()
        motion.connect("enter", lambda _c, x, y: self.on_motion(x, y))
        motion.connect("motion", lambda _c, x, y: self.on_motion(x, y))
        motion.connect("leave", lambda _: self.on_leave())
        self.box.add_controller(motion)
        # As wide with long paths, which are shortened.
        self.popover.set_child(Adw.Clamp(child=self.box, maximum_size=WIDTH, tightening_threshold=WIDTH))

    # What is listed.

    def on_show(self, _popover):
        if self.box is None:
            self.build()
        directory = Flickterm.window_get_active_directory(self.window)
        self.current = real_path(directory) if directory else None
        self.pointer = None
        self.say(None)
        self.search.set_text("")
        self.fill()
        self.check()

    def fill(self):
        self.drop_menu()
        self.search.get_delegate().grab_focus_without_selecting()   # a row that goes can have it
        clear(self.list)
        self.rows, self.active = [], None
        text = self.search.get_text().strip()
        try:
            folders = read_folders()
        except (OSError, ValueError):
            folders = None
        starred = {key(path) for path in folders["favorites"]} if folders else set()
        self.fill_here(bool(text), starred, folders is not None)
        self.choose_button.set_visible(not text)
        self.choose_button.set_sensitive(folders is not None)
        self.hints.set_visible(bool(text))
        if folders is None:
            self.message("Could not read your folders.")
        elif text:
            some = [*([self.current] if self.current else []), *folders["favorites"], *folders["recent"]]
            for path in search(text, some):
                self.add_row(path, key(path) in starred, text)
            if self.rows:
                self.activate(self.rows[0])
            else:
                self.message("No matches", f"No favorite or recent folder has “{text}” in its path.")
        else:
            recent = [path for path in folders["recent"] if key(path) not in starred
                      and not (self.current and key(path) == key(self.current))]   # that one is above
            if folders["favorites"]:
                self.heading("Favorites")
                for path in folders["favorites"]:
                    self.make_movable(self.add_row(path, True))
            if recent:
                forget = flat_button(child=Gtk.Label(label="Clear"))
                forget.set_valign(Gtk.Align.CENTER)
                forget.connect("clicked", lambda _: self.clear_recent())
                self.heading("Recent", forget)
                for path in recent:
                    self.add_row(path, False)
            if not self.rows:
                self.message("No folders yet", "Folders you visit show up here. Add the ones you want to keep.")

    def fill_here(self, searching, starred, readable):
        self.here.set_visible(self.current is not None and not searching)
        if self.current is None:
            return
        added = key(self.current) in starred
        self.here_name.set_label(title_of(self.current))
        self.here_path.set_label(shown(place_of(self.current)))
        self.here_row.set_tooltip_text(shown(self.current))
        self.here_icon.set_from_icon_name("starred-symbolic" if added else "non-starred-symbolic")
        self.here_label.set_label("Added" if added else "Add")
        title = "Remove from Favorites" if added else "Add to Favorites"
        self.here_button.set_tooltip_text(title)
        self.here_button.update_property([Gtk.AccessibleProperty.LABEL], [title])
        self.here_button.set_sensitive(readable)
        (self.here_button.add_css_class if added else self.here_button.remove_css_class)("added")

    @staticmethod
    def heading_of(text, button=None):
        box = Gtk.Box()
        box.add_css_class("folders-heading")
        box.append(label(text, ("caption-heading", "dim-label"), hexpand=True))
        if button:
            box.append(button)
        return box

    def heading(self, text, button=None):
        self.list.append(self.heading_of(text, button))

    def message(self, title, text=None):
        box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=4, margin_top=28, margin_bottom=28,
                      margin_start=24, margin_end=24)
        box.append(label(title, ("heading",), xalign=.5))
        if text:
            box.append(label(text, ("dim-label",), xalign=.5, wrap=True, wrap_mode=Pango.WrapMode.WORD_CHAR,
                             justify=Gtk.Justification.CENTER, max_width_chars=36, ellipsize=Pango.EllipsizeMode.NONE))
        self.list.append(box)

    def add_row(self, path, favorite, text=""):
        row = Row(self, path, favorite, text)
        row.set_missing(key(path) in self.missing)
        self.rows.append(row)
        self.list.append(row)
        return row

    def check(self):
        """Which ones are gone."""
        some = [row.path for row in self.rows]
        if some and not SANDBOX:
            in_background(lambda: {key(path) for path in some if not os.path.isdir(path)}, self.on_checked)

    def on_checked(self, missing):
        self.missing = missing
        for row in self.rows:
            if row.missing != (key(row.path) in missing):
                row.set_missing(not row.missing)

    # The active row: under the pointer, or the keyboard's.

    def activate(self, row):
        if row == self.active:
            return
        if self.active is not None:
            focus = self.window.get_focus()
            if focus is not None and focus.is_ancestor(self.active.actions):   # they hide
                self.search.get_delegate().grab_focus_without_selecting()
            self.active.set_active(False)
        self.active = row
        if row is not None:
            row.set_active(True)

    def on_motion(self, x, y):
        # Also told when the list moves below a pointer that stays.
        if self.menu is not None or self.pointer == (x, y):
            return
        self.pointer = (x, y)
        widget = self.box.pick(x, y, Gtk.PickFlags.DEFAULT)
        while widget is not None and not isinstance(widget, Row):
            widget = widget.get_parent()
        if widget is not None:
            self.activate(widget)
        else:
            self.on_leave()

    def on_leave(self):
        if self.menu is None and not self.search.get_text().strip():
            self.activate(None)

    def on_key(self, _controller, value, _code, state):
        if self.menu is not None:
            return False
        control = state & (Gdk.ModifierType.CONTROL_MASK | Gdk.ModifierType.META_MASK)
        if value == Gdk.KEY_Escape and self.search.get_text():
            self.search.set_text("")
        elif value in (Gdk.KEY_Down, Gdk.KEY_Up) and self.rows:
            index = -1 if self.active is None else self.rows.index(self.active)
            index = max(0, min(len(self.rows) - 1, index + (1 if value == Gdk.KEY_Down else -1)))
            self.search.get_delegate().grab_focus_without_selecting()
            self.activate(self.rows[index])
            self.view.scroll_to(self.rows[index], None)
        elif value in (Gdk.KEY_Return, Gdk.KEY_KP_Enter) and control:
            self.enter(Flickterm.Place.TAB)
        elif self.active is not None and (value == Gdk.KEY_Menu or value == Gdk.KEY_F10
                                          and state & Gdk.ModifierType.SHIFT_MASK):
            self.show_menu(self.active, 128, self.active.get_height())
        else:
            return False
        return True

    def enter(self, place=None):
        if self.rows:
            self.open(self.active or self.rows[0], place)

    def open(self, row, place=None):
        if SANDBOX:
            self.open_now(row, place)
        else:
            check_folder(row.path, lambda there: self.on_found(row, place, there))

    def on_found(self, row, place, there):
        if self.window is None or not self.popover.get_visible():
            return   # closed meanwhile: nothing goes anywhere behind the user's back
        if there is None:
            self.say(NO_ANSWER)
            return
        row.set_missing(not there)
        if there:
            self.open_now(row, place)
        else:
            self.missing.add(key(row.path))

    def open_now(self, row, place):
        self.popover.popdown()
        if place is None:
            self.go(row.path)
        else:
            Flickterm.window_open_terminal(self.window, place, None, row.path, None, None)

    # Changes.

    def say(self, text, undo=None):
        self.undo = undo
        self.notice_label.set_label(text or "")
        self.undo_button.set_visible(undo is not None)
        self.notice.set_visible(bool(text))

    def change(self, change, *args, said=None):
        """@said: what to say, with a way back."""
        try:
            before = read_folders()
            change(*args)
            after = read_folders()
        except (OSError, ValueError):
            self.say("Could not save your folders.")
            return
        self.say(said, (before, after) if said else None)
        self.fill()

    def do_undo(self):
        before, after = self.undo

        def back(folders):
            # What another window added since stays.
            for kind, some in before.items():
                known = {key(path) for path in (*some, *after[kind])}
                new = [path for path in folders[kind] if key(path) not in known]
                folders[kind] = [*new, *some][:MAX_RECENT] if kind == "recent" else [*some, *new]
        self.change(change_folders, back)

    def toggle(self, path):
        if is_favorite(path):
            self.remove(path)
        else:
            self.change(set_favorite, path, True)

    def remove(self, path):
        """A favorite goes to the recent ones, but one that is gone goes."""
        gone = key(path) in self.missing
        favorite = is_favorite(path)

        def change(folders):
            folders["favorites"] = without(folders["favorites"], path)
            rest = without(folders["recent"], path)
            if gone:
                folders["recent"] = rest
            elif len(rest) == len(folders["recent"]) and not is_home(path):
                folders["recent"] = [path, *rest][:MAX_RECENT]
        self.change(change_folders, change,
                    said=f"{title_of(path)} removed from {'favorites' if favorite else 'recent folders'}")

    def clear_recent(self):
        self.change(change_folders, lambda folders: folders.update(recent=[]), said="Recent folders cleared")

    def choose(self):
        self.popover.popdown()
        Gtk.FileDialog(title="Add Favorite").select_folder(self.window, None, self.chosen)

    def chosen(self, dialog, result):
        try:
            path = dialog.select_folder_finish(result).get_path()
        except GLib.Error:
            return   # cancelled
        if self.window is None:
            return   # turned off meanwhile
        self.button.popup()
        if path is None:
            self.say("This folder cannot be used in a terminal.")
        else:   # in a sandbox, the desktop is asked where it really is
            in_background(lambda: real_path(path), lambda real: self.window and self.change(set_favorite, real, True))

    # The order of the favorites.

    def make_movable(self, row):
        # Before the button in it, which would keep the pointer to itself.
        source = Gtk.DragSource(actions=Gdk.DragAction.MOVE, propagation_phase=Gtk.PropagationPhase.CAPTURE)
        source.connect("prepare", lambda *_: Gdk.ContentProvider.new_for_value(Dragged()))
        source.connect("drag-begin", self.on_drag_begin, row)
        source.connect("drag-end", self.on_drag_end)
        row.add_controller(source)
        target = Gtk.DropTarget.new(Dragged, Gdk.DragAction.MOVE)
        target.connect("enter", self.on_drag_over, row)
        target.connect("motion", self.on_drag_over, row)
        target.connect("leave", lambda _: self.unmark(row))
        target.connect("drop", self.on_drop, row)
        row.add_controller(target)

    @staticmethod
    def unmark(row):
        row.remove_css_class("drop-above")
        row.remove_css_class("drop-below")

    def on_drag_begin(self, _source, drag, row):
        self.activate(None)
        self.dragged, self.dropped = row, None
        row.add_css_class("dragged")
        picture = Gtk.Box(spacing=10)
        picture.add_css_class("folder-dragged")
        picture.append(Gtk.Image(icon_name="flickterm-folder-symbolic"))
        picture.append(label(title_of(row.path)))
        Gtk.DragIcon.get_for_drag(drag).set_child(picture)

    def on_drag_over(self, _target, _x, _y, row):
        if row != self.dragged:
            above = self.rows.index(self.dragged) > self.rows.index(row)
            row.add_css_class("drop-above" if above else "drop-below")
        return Gdk.DragAction.MOVE

    def on_drop(self, _target, _value, _x, _y, row):
        self.unmark(row)
        self.dropped = row
        return True

    def on_drag_end(self, *_):
        # Not at the drop: the rows are made anew, and the drag needs its own.
        dragged, dropped = self.dragged, self.dropped
        self.dragged = self.dropped = None
        dragged.remove_css_class("dragged")
        if dropped is not None and dropped != dragged:
            self.change(move_favorite, dragged.path, dropped.path)

    # The menu of a right click.

    def show_menu(self, row, x, y):
        self.drop_menu()
        self.activate(row)
        path = row.path
        group, menu = Gio.SimpleActionGroup(), Gio.Menu()

        def section(*items):
            part = Gio.Menu()
            for name, title, act, enabled in items:
                action = Gio.SimpleAction(name=name, enabled=enabled)
                action.connect("activate", lambda *_, act=act: act())
                group.add_action(action)
                part.append(title, f"folder.{name}")
            menu.append_section(None, part)
        section(("tab", "Open in New Tab", lambda: self.open(row, Flickterm.Place.TAB), not row.missing),
                ("split", "Open in Split", lambda: self.open(row, Flickterm.Place.SPLIT_RIGHT), not row.missing))
        if row.favorite and not self.search.get_text().strip():
            some = [other.path for other in self.rows if other.favorite]
            index = some.index(path)
            section(("up", "Move Up", lambda: self.change(move_favorite, path, some[index - 1]), index > 0),
                    ("down", "Move Down", lambda: self.change(move_favorite, path, some[index + 1]),
                     index < len(some) - 1))
        section(("copy", "Copy Path", lambda: self.copy(path), True),
                ("star", "Remove from Favorites" if row.favorite else "Add to Favorites",
                 lambda: self.toggle(path), True))
        self.menu = Gtk.PopoverMenu.new_from_model(menu)
        self.menu.set_has_arrow(False)
        self.menu.set_halign(Gtk.Align.START)
        self.menu.insert_action_group("folder", group)
        self.menu.set_parent(self.box)
        _ok, bounds = row.compute_bounds(self.box)
        area = Gdk.Rectangle()
        area.x, area.y, area.width, area.height = int(bounds.get_x() + x), int(bounds.get_y() + y), 1, 1
        self.menu.set_pointing_to(area)
        # Its action comes after this.
        self.menu.connect("closed", lambda menu: GLib.idle_add(lambda: menu == self.menu and self.drop_menu() and False))
        self.menu.popup()

    def drop_menu(self):
        if self.menu is not None:
            menu, self.menu = self.menu, None
            menu.unparent()
            if self.popover.get_visible():
                self.search.get_delegate().grab_focus_without_selecting()

    def copy(self, path):
        self.window.get_clipboard().set(shown(path))
        self.say("Path copied")
