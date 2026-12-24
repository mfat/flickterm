# SPDX-License-Identifier: GPL-3.0-or-later
"""Saved commands shared by all windows, with an optional picker for Broadcast."""

import json
import os
import tempfile
from pathlib import Path

import gi

gi.require_version("Gtk", "4.0")
gi.require_version("Flickterm", "1")
from gi.repository import Flickterm, GLib, GObject, Gtk, Pango


STORE = Path(GLib.get_user_config_dir()) / "flickterm/plugins/snippets/commands.json"


def read_commands():
    try:
        items = json.loads(STORE.read_text(encoding="utf-8"))
    except FileNotFoundError:
        return []
    if not isinstance(items, list) or not all(
        isinstance(item, dict) and all(isinstance(item.get(k), str) and "\0" not in item[k]
                                       for k in ("folder", "name", "command")) for item in items
    ):
        raise ValueError("Invalid snippets")
    return items


def save_commands(items):
    STORE.parent.mkdir(parents=True, exist_ok=True, mode=0o700)
    with tempfile.NamedTemporaryFile(dir=STORE.parent, mode="w", encoding="utf-8", delete=False) as out:
        try:
            json.dump(items, out, ensure_ascii=False, indent=2)
            out.close()
            os.replace(out.name, STORE)
        finally:
            Path(out.name).unlink(missing_ok=True)


def button(icon, title, callback):
    widget = Gtk.Button(icon_name=icon, tooltip_text=title)
    widget.add_css_class("flat")
    widget.connect("clicked", callback)
    return widget


def label(text):
    return Gtk.Label(label=text, xalign=0, hexpand=True, ellipsize=Pango.EllipsizeMode.END)


class SnippetsAddin(GObject.Object, Flickterm.WindowAddin):
    def do_load(self, window):
        self.window = window
        self.popover = Gtk.Popover()
        self.menu = Gtk.MenuButton(icon_name="flickterm-modifier-key-symbolic", tooltip_text="Snippets",
                                   popover=self.popover)
        self.editing = False
        self.popover.connect("show", self.on_show)
        self.add_controls(self.menu, None)
        self.add_action("show", "Show Snippets", None, lambda *_: self.menu.popup())
        window.flickterm_snippet_picker = self.show_list

    def do_unload(self, window):
        del window.flickterm_snippet_picker

    def on_show(self, popover):
        # A click elsewhere closes the editor too: what was typed stays.
        if not self.editing:
            self.show_list(popover)

    def show_list(self, popover, insert=None):
        if popover == self.popover:
            self.editing = False
        box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=6, width_request=340)
        popover.set_child(box)
        try:
            items = read_commands()
        except (OSError, ValueError):
            box.append(Gtk.Label(label="Could not read saved snippets."))
            return
        search = Gtk.SearchEntry(placeholder_text="Search snippets")
        box.append(search)
        rows = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=4)
        box.append(Gtk.ScrolledWindow(child=rows, propagate_natural_height=True, max_content_height=300,
                                      hscrollbar_policy=Gtk.PolicyType.NEVER))

        def use(item, run=False):
            if insert:
                popover.popdown()
                insert(item["command"])
            else:
                terminal = Flickterm.window_get_active_terminal(self.window)
                send = Flickterm.terminal_run_command if run else Flickterm.terminal_paste
                if terminal is None or not send(terminal, item["command"]):
                    status.set_text("Could not send the command.")
                    status.show()
                    return
                popover.popdown()
                Flickterm.terminal_focus(terminal)

        def fill(*_):
            while rows.get_first_child():
                rows.remove(rows.get_first_child())
            query = search.get_text().casefold()
            folder = None
            for item in sorted(items, key=lambda i: (i["folder"].casefold(), i["name"].casefold())):
                if query not in " ".join(item[k] for k in ("name", "folder", "command")).casefold():
                    continue
                if item["folder"] != folder:
                    folder = item["folder"]
                    if folder:
                        heading = label(folder)
                        heading.add_css_class("heading")
                        rows.append(heading)
                row = Gtk.Box(spacing=4)
                pick = Gtk.Button(child=label(item["name"]), tooltip_text="Insert snippet", hexpand=True)
                pick.add_css_class("flat")
                pick.connect("clicked", lambda _, i=item: use(i))
                row.append(pick)
                if not insert:
                    row.append(button("media-playback-start-symbolic", "Run snippet", lambda _, i=item: use(i, True)))
                    row.append(button("document-edit-symbolic", "Edit snippet",
                                      lambda _, i=item: self.edit(i)))
                rows.append(row)
            if not rows.get_first_child():
                rows.append(Gtk.Label(label="No matches" if items else "No saved snippets"))

        search.connect("search-changed", fill)
        search.connect("stop-search", lambda _: popover.popdown())   # it keeps Escape to itself
        fill()
        status = Gtk.Label(visible=False)
        box.append(status)
        if not insert:
            new = Gtk.Button(label="New Snippet")
            new.connect("clicked", lambda _: self.edit())
            box.append(new)
        search.grab_focus()

    def edit(self, original=None):
        self.editing = True
        item = original or dict(name="", folder="", command="")
        box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=6, width_request=340)
        name = Gtk.Entry(placeholder_text="Name", text=item["name"])
        folder = Gtk.Entry(placeholder_text="Folder (optional)", text=item["folder"])
        command = Gtk.TextView(monospace=True, wrap_mode=Gtk.WrapMode.CHAR)
        command.get_buffer().set_text(item["command"])
        box.append(name)
        box.append(folder)
        box.append(label("Command"))
        box.append(Gtk.ScrolledWindow(child=command, height_request=120))
        error = Gtk.Label(visible=False, wrap=True)
        box.append(error)
        actions = Gtk.Box(spacing=6)
        box.append(actions)

        def commit(_, remove=False):
            if not remove:
                value = dict(name=name.get_text().strip(), folder=folder.get_text().strip(),
                             command=command.get_buffer().props.text)
                if not value["name"] or not value["command"].strip():
                    error.set_text("Enter a name and a command.")
                    error.show()
                    return
            try:
                items = read_commands()   # as they are now: another window may have saved some
                if original is None:
                    items.append(value)
                elif original not in items:
                    error.set_text("This snippet was changed or deleted in another window.")
                    error.show()
                    return
                else:
                    index = items.index(original)
                    items[index:index + 1] = [] if remove else [value]
                save_commands(items)
            except (OSError, ValueError):
                error.set_text("Could not save snippets.")
                error.show()
                return
            self.show_list(self.popover)

        if original is not None:
            delete = Gtk.Button(label="Delete")
            delete.add_css_class("destructive-action")
            delete.connect("clicked", commit, True)
            actions.append(delete)
        cancel = Gtk.Button(label="Cancel", hexpand=True)
        cancel.connect("clicked", self.show_list_from_editor)
        actions.append(cancel)
        save = Gtk.Button(label="Save", hexpand=True)
        save.add_css_class("suggested-action")
        save.connect("clicked", commit)
        actions.append(save)
        self.popover.set_child(box)
        name.grab_focus()

    def show_list_from_editor(self, _button):
        self.show_list(self.popover)
