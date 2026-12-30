# SPDX-License-Identifier: GPL-3.0-or-later
"""Saved commands shared by all windows, with an optional picker for Broadcast."""

import json
import os
import sys
import tempfile
from pathlib import Path

import gi

gi.require_version("Adw", "1")
gi.require_version("Gdk", "4.0")
gi.require_version("Gtk", "4.0")
gi.require_version("Flickterm", "1")
from gi.repository import Adw, Flickterm, Gdk, GLib, GObject, Gtk, Pango


STORE = Path(GLib.get_user_config_dir()) / "flickterm/plugins/snippets/commands.json"
WIDTH = 384
CTRL = "Cmd" if sys.platform == "darwin" else "Ctrl"
CSS = """
.snippets-menu entry.search { min-height: 34px; border-radius: 9px; }
.snippets-menu .snippets-heading { min-height: 30px; padding: 0 10px; }
.snippets-menu .snippet-row { border-radius: 9px; }
.snippets-menu .snippet-row.active { background: alpha(currentColor, .09); }
.snippets-menu .snippet-row button.snippet-go { min-height: 50px; padding: 0 10px; border-radius: 9px;
  background: none; font-weight: normal; }
.snippets-menu .snippet-row .snippet-command { font-size: .82em; }
.snippets-menu .snippet-row button.snippet-edit { min-height: 24px; min-width: 28px; padding: 0; border-radius: 7px; }
.snippets-menu .snippet-row button.snippet-run { min-height: 24px; padding: 0 11px; border-radius: 7px;
  font-size: .9em; font-weight: 700; }
.snippets-menu .snippets-notice { min-height: 36px; padding: 0 4px 0 10px; border-radius: 9px;
  background: alpha(currentColor, .06); font-size: .9em; }
.snippets-menu .snippets-notice button { min-height: 28px; padding: 0 10px; font-weight: 700; color: @accent_color; }
.snippets-menu .snippets-hints { min-height: 28px; padding: 0 10px; }
.snippets-menu button.snippets-new { min-height: 36px; padding: 0 10px; border-radius: 7px; font-weight: normal; }
.snippets-form { padding: 6px; }
.snippets-form .snippets-command { border-radius: 9px; background: alpha(currentColor, .06); }
.snippets-form .snippets-command textview, .snippets-form .snippets-command text { background: none; font-size: .9em; }
.snippets-form .snippets-command:focus-within { box-shadow: inset 0 0 0 2px alpha(@accent_color, .5); }
.snippets-form .snippets-command.error { box-shadow: inset 0 0 0 2px @error_color; }
.snippets-form button.snippets-folder { min-height: 28px; padding: 0 12px; border-radius: 14px; font-size: .9em;
  font-weight: 600; }
.snippets-form button.snippets-folder:checked { background: @accent_bg_color; color: @accent_fg_color; }
.snippets-form button.snippets-delete { color: @error_color; }
"""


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


def search(text, items):
    """Those with @text in them, by folder and name; first where the name has
    it."""
    text = text.casefold()
    found = [item for item in items if any(text in item[k].casefold() for k in ("name", "folder", "command"))]
    found.sort(key=lambda i: (i["folder"].casefold(), i["name"].casefold()))
    return sorted(found, key=lambda i: text not in i["name"].casefold())


def marked(text, part):
    """@text as markup, with @part of it bold."""
    at = text.lower().find(part.lower()) if part else -1
    if at < 0:
        return GLib.markup_escape_text(text)
    end = at + len(part)
    before, found, after = (GLib.markup_escape_text(some) for some in (text[:at], text[at:end], text[end:]))
    return f"{before}<b>{found}</b>{after}"


def label(text="", css=(), **props):
    widget = Gtk.Label(label=text, **{"xalign": 0, "ellipsize": Pango.EllipsizeMode.END, **props})
    for name in css:
        widget.add_css_class(name)
    return widget


def button(child, callback, css=("flat",), title=None):
    """@child: a widget, or an icon's name."""
    widget = Gtk.Button(focus_on_click=False)
    if isinstance(child, str):
        widget.set_icon_name(child)
    else:
        widget.set_child(child)
    if title:
        widget.set_tooltip_text(title)
    for name in css:
        widget.add_css_class(name)
    widget.connect("clicked", lambda _: callback())
    return widget


def icon_and_text(icon, text, spacing):
    box = Gtk.Box(spacing=spacing)
    box.append(Gtk.Image(icon_name=icon))
    box.append(Gtk.Label(label=text))
    return box


def clear(box):
    while child := box.get_first_child():
        box.remove(child)


# What a command can be run in: other shells, and what shows one, here or on
# another computer.
SHELLS = {"bash", "sh", "zsh", "fish", "dash", "ash", "ksh", "mksh", "tcsh", "csh", "nu", "elvish", "xonsh", "pwsh",
          "powershell", "cmd", "su", "ssh", "mosh", "mosh-client", "et", "tmux", "screen", "zellij"}


def takes_commands(terminal):
    """Whether a shell would get a command sent to @terminal, and not another
    program, such as an editor."""
    if not Flickterm.terminal_is_busy(terminal):
        return True
    program = (Flickterm.terminal_get_program(terminal) or "").lower()
    # "tmux: client", and a login shell's "-bash".
    return program.split(":")[0].lstrip("-").removesuffix(".exe") in SHELLS


class RunWhenReady:
    """Runs @command in a terminal that was just opened, once its shell shows
    its prompt. One without shell integration does not say so: then once it
    printed something and went quiet, or after a while."""

    PROMPT_MS, QUIET_MS, LATEST_MS = 100, 700, 5000

    def __init__(self, terminal, command, waiting):
        self.terminal, self.command, self.waiting = terminal, command, waiting
        self.prompt, self.timer = False, 0
        self.handlers = [terminal.connect("shell-prompt", self.on_prompt),
                         terminal.connect("contents-changed", self.on_contents)]
        self.wait(self.LATEST_MS)
        waiting.add(self)

    def wait(self, milliseconds):
        if self.timer:
            GLib.source_remove(self.timer)
        self.timer = GLib.timeout_add(milliseconds, self.run)

    def on_prompt(self, _terminal):
        self.prompt = True
        self.wait(self.PROMPT_MS)   # it reads its keys right after

    def on_contents(self, _terminal):
        if not self.prompt:
            self.wait(self.QUIET_MS)

    def run(self):
        self.timer = 0
        self.stop()
        Flickterm.terminal_run_command(self.terminal, self.command)
        return GLib.SOURCE_REMOVE

    def stop(self):
        self.waiting.discard(self)
        if self.timer:
            GLib.source_remove(self.timer)
            self.timer = 0
        for handler in self.handlers:
            self.terminal.disconnect(handler)
        self.handlers = []


def control_held(widget):
    keyboard = widget.get_display().get_default_seat().get_keyboard()
    return bool(keyboard and keyboard.get_modifier_state() & (Gdk.ModifierType.CONTROL_MASK
                                                             | Gdk.ModifierType.META_MASK))


class Row(Gtk.Overlay):
    """A snippet: its name, and below it the command, or its line with what is
    searched for. The active one has its buttons."""

    def __init__(self, menu, item, text):
        super().__init__()
        self.add_css_class("snippet-row")
        self.item = item
        lines = item["command"].strip("\n").split("\n")
        line = next((line for line in lines if text and text.casefold() in line.casefold()), lines[0])
        notes = [item["folder"] if text else "", f"{len(lines)} lines" if len(lines) > 1 else ""]
        self.name = label()
        self.name.set_markup(marked(item["name"], text))
        self.note = label(", ".join(note for note in notes if note), ("caption", "dim-label"), max_width_chars=20)
        self.command = label(css=("snippet-command", "monospace", "dim-label"))
        self.command.set_markup(marked(line.strip(), text))
        self.top = Gtk.Box(spacing=8)
        self.top.append(self.name)
        self.top.append(self.note)
        both = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, valign=Gtk.Align.CENTER)
        both.append(self.top)
        both.append(self.command)
        self.go = button(both, lambda: menu.use(self, control_held(self)), ("flat", "snippet-go"), item["command"])
        self.set_child(self.go)
        self.actions = None
        if menu.insert is None:
            self.actions = Gtk.Box(spacing=4, halign=Gtk.Align.END, valign=Gtk.Align.START, margin_top=4, margin_end=6,
                                   visible=False)
            self.actions.append(button("document-edit-symbolic", lambda: menu.edit(item), ("flat", "snippet-edit"), "Edit"))
            self.actions.append(button(icon_and_text("media-playback-start-symbolic", "Run", 6),
                                       lambda: menu.use(self, True), ("snippet-run",),
                                       "Run in a new tab" if menu.new_tab else "Run now in this terminal"))
            self.add_overlay(self.actions)
        focus = Gtk.EventControllerFocus()
        focus.connect("enter", lambda _: menu.activate(self))
        self.add_controller(focus)
        self.active = False

    def set_active(self, active):
        self.active = active
        (self.add_css_class if active else self.remove_css_class)("active")
        if self.actions is not None:
            self.actions.set_visible(active)
            # The name makes room for them, the command goes on below.
            self.top.set_margin_end(self.actions.measure(Gtk.Orientation.HORIZONTAL, -1)[1] if active else 0)


class SnippetsMenu:
    """What @popover shows. With @insert it is a picker, which gives that the
    command."""

    styled = False

    def __init__(self, window, popover, insert=None):
        self.window, self.popover, self.insert = window, popover, insert
        self.rows, self.active = [], None
        self.editing = False
        self.act = None       # what the notice's button does
        self.new_tab = False  # Run opens one: a program is in the way
        self.waiting = set()  # RunWhenReady
        self.build()

    def build(self):
        if not SnippetsMenu.styled:
            SnippetsMenu.styled = True
            provider = Gtk.CssProvider()
            provider.load_from_string(CSS)
            Gtk.StyleContext.add_provider_for_display(self.window.get_display(), provider,
                                                      Gtk.STYLE_PROVIDER_PRIORITY_APPLICATION)
        self.page = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=6)
        self.search = Gtk.SearchEntry(placeholder_text="Search names and commands")
        self.search.update_property([Gtk.AccessibleProperty.LABEL], ["Search snippets"])
        self.search.connect("changed", lambda _: self.fill())   # not "search-changed": Enter can come before that
        self.search.connect("activate", lambda _: self.enter(False))
        self.search.connect("stop-search", lambda _: self.popover.popdown())   # it keeps Escape to itself
        self.list = Gtk.Box(orientation=Gtk.Orientation.VERTICAL)
        self.view = Gtk.Viewport(child=self.list)
        scroll = Gtk.ScrolledWindow(child=self.view, propagate_natural_height=True, max_content_height=446,
                                    hscrollbar_policy=Gtk.PolicyType.NEVER)
        self.notice = Gtk.Box(spacing=10, visible=False)
        self.notice.add_css_class("snippets-notice")
        self.notice_icon = Gtk.Image(icon_name="dialog-warning-symbolic")
        self.notice_icon.add_css_class("warning")
        self.notice_label = label(hexpand=True)
        self.notice_action = Gtk.Label()
        self.notice_button = button(self.notice_action, lambda: self.act())
        self.notice_button.set_valign(Gtk.Align.CENTER)
        for part in (self.notice_icon, self.notice_label, self.notice_button):
            self.notice.append(part)
        self.new = button(icon_and_text("list-add-symbolic", "New Snippet…", 10), self.edit, ("flat", "snippets-new"))
        self.hints = Gtk.Box()
        self.hints.add_css_class("snippets-hints")
        hints = ["Enter to insert", f"{CTRL}+Enter to run"] if self.insert is None else ["Enter to insert in the broadcast"]
        for i, text in enumerate(hints):
            self.hint = label(text, ("caption", "dim-label"), hexpand=i == 0)
            self.hints.append(self.hint)
        for part in (self.search, scroll, self.notice, Gtk.Separator(), self.new, self.hints):
            self.page.append(part)
        keys = Gtk.EventControllerKey(propagation_phase=Gtk.PropagationPhase.CAPTURE)
        keys.connect("key-pressed", self.on_key)
        self.page.add_controller(keys)
        self.pointer = None
        motion = Gtk.EventControllerMotion()
        motion.connect("enter", lambda _c, x, y: self.on_motion(x, y))
        motion.connect("motion", lambda _c, x, y: self.on_motion(x, y))
        motion.connect("leave", lambda _: self.on_leave())
        self.page.add_controller(motion)

        self.form = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=12, visible=False)
        self.form.add_css_class("snippets-form")
        self.box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, width_request=WIDTH)
        self.box.add_css_class("snippets-menu")
        self.box.append(self.page)
        self.box.append(self.form)
        # As wide with long commands, which are shortened.
        self.popover.set_child(Adw.Clamp(child=self.box, maximum_size=WIDTH, tightening_threshold=WIDTH))

    # The list.

    def show(self):
        """The list as it is now, from its start."""
        self.editing = False
        self.pointer = None
        if self.insert is None:
            terminal = Flickterm.window_get_active_terminal(self.window)
            self.new_tab = terminal is None or not takes_commands(terminal)
            self.hint.set_label(f"{CTRL}+Enter to run" + (" in a new tab" if self.new_tab else ""))
        self.say(None)
        self.page.set_visible(True)
        self.search.set_text("")
        self.fill()
        self.form.set_visible(False)

    def focus_search(self):
        self.search.get_delegate().grab_focus_without_selecting()

    def fill(self):
        self.focus_search()   # a row that goes can have it
        clear(self.list)
        self.rows, self.active = [], None
        text = self.search.get_text().strip()
        try:
            items = read_commands()
        except (OSError, ValueError):
            items = None
        self.new.set_visible(self.insert is None and not text)
        self.new.set_sensitive(items is not None)
        self.hints.set_visible(self.insert is not None or bool(text))
        if items is None:
            self.message("Could not read saved snippets.")
            return
        folder = ""
        for item in search(text, items):
            if item["folder"] != folder and not text:
                folder = item["folder"]
                heading = label(folder, ("snippets-heading", "caption-heading", "dim-label"))
                self.list.append(heading)
            row = Row(self, item, text)
            self.rows.append(row)
            self.list.append(row)
        if self.rows:
            if text:
                self.activate(self.rows[0])
        elif text:
            self.message("No matches", f"No name, folder or command has “{text}” in it.")
        else:
            self.message("No snippets yet", "Save a command you use often, then insert or run it from here."
                         if self.insert is None else "Save the commands you use often in Snippets.")

    def message(self, title, text=None):
        box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=4, margin_top=28, margin_bottom=28,
                      margin_start=24, margin_end=24)
        box.append(label(title, ("heading",), xalign=.5))
        if text:
            box.append(label(text, ("dim-label",), xalign=.5, wrap=True, wrap_mode=Pango.WrapMode.WORD_CHAR,
                             justify=Gtk.Justification.CENTER, max_width_chars=38, ellipsize=Pango.EllipsizeMode.NONE))
        self.list.append(box)

    def say(self, text, action=None, act=None, warn=False):
        self.act = act
        self.notice_label.set_label(text or "")
        self.notice_action.set_label(action or "")
        self.notice_button.set_visible(act is not None)
        self.notice_icon.set_visible(warn)
        self.notice.set_visible(bool(text))

    # The active row: under the pointer, or the keyboard's.

    def activate(self, row):
        if row == self.active:
            return
        if self.active is not None:
            focus = self.window.get_focus()
            if focus is not None and self.active.actions is not None and focus.is_ancestor(self.active.actions):
                self.focus_search()   # they hide
            self.active.set_active(False)
        self.active = row
        if row is not None:
            row.set_active(True)

    def on_motion(self, x, y):
        # Also told when the list moves below a pointer that stays.
        if self.pointer == (x, y):
            return
        self.pointer = (x, y)
        widget = self.page.pick(x, y, Gtk.PickFlags.DEFAULT)
        while widget is not None and not isinstance(widget, Row):
            widget = widget.get_parent()
        if widget is not None:
            self.activate(widget)
        else:
            self.on_leave()

    def on_leave(self):
        if not self.search.get_text().strip():
            self.activate(None)

    def on_key(self, _controller, value, _code, state):
        control = state & (Gdk.ModifierType.CONTROL_MASK | Gdk.ModifierType.META_MASK)
        if value == Gdk.KEY_Escape and self.search.get_text():
            self.search.set_text("")
        elif value in (Gdk.KEY_Down, Gdk.KEY_Up) and self.rows:
            index = -1 if self.active is None else self.rows.index(self.active)
            index = max(0, min(len(self.rows) - 1, index + (1 if value == Gdk.KEY_Down else -1)))
            self.focus_search()
            self.activate(self.rows[index])
            self.view.scroll_to(self.rows[index], None)
        elif value in (Gdk.KEY_Return, Gdk.KEY_KP_Enter) and control:
            self.enter(True)
        else:
            return False
        return True

    def enter(self, run):
        if self.rows:
            self.use(self.active or self.rows[0], run)

    def use(self, row, run):
        command = row.item["command"]
        if self.insert is not None:
            self.popover.popdown()
            self.insert(command)
            return
        terminal = Flickterm.window_get_active_terminal(self.window)
        if run and (terminal is None or not takes_commands(terminal)):
            self.popover.popdown()
            # In the same folder; it stays, to read what the command says.
            terminal = Flickterm.window_open_terminal(self.window, Flickterm.Place.TAB, None, None, None, None)
            if terminal is not None:
                RunWhenReady(terminal, command, self.waiting)
            return
        send = Flickterm.terminal_run_command if run else Flickterm.terminal_paste
        if terminal is None or not send(terminal, command):
            self.say("Could not send the command.", "Copy It", lambda: self.copy(command), warn=True)
            return
        self.popover.popdown()
        Flickterm.terminal_focus(terminal)

    def copy(self, command):
        self.window.get_clipboard().set(command)
        self.say("Command copied")

    # The editor.

    def edit(self, original=None):
        self.editing = True
        self.original = original
        item = original or dict(name="", folder="", command="")
        clear(self.form)
        self.form.append(label("Edit Snippet" if original else "New Snippet", ("heading",)))

        def field(title, widget, target, error=None):
            box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=5)
            name = label(title, ("caption-heading", "dim-label"))
            name.set_mnemonic_widget(target)
            target.update_property([Gtk.AccessibleProperty.LABEL], [title])
            box.append(name)
            box.append(widget)
            problem = label(error or "", ("caption-heading", "error"), visible=False)
            box.append(problem)
            self.form.append(box)
            return box, problem

        self.name = Gtk.Entry(text=item["name"])
        _box, self.name_problem = field("Name", self.name, self.name, "Enter a name.")
        self.command = Gtk.TextView(monospace=True, wrap_mode=Gtk.WrapMode.CHAR, top_margin=9, bottom_margin=9,
                                    left_margin=10, right_margin=10)
        self.command.get_buffer().set_text(item["command"])
        self.command_box = Gtk.ScrolledWindow(child=self.command, height_request=112)
        self.command_box.add_css_class("snippets-command")
        _box, self.command_problem = field("Command or script", self.command_box, self.command, "Enter a command.")
        self.folder = Gtk.Entry(text=item["folder"])
        box, _problem = field("Folder (optional)", self.folder, self.folder)
        self.add_folders(box)
        self.form.append(label("Saved as plain text, so leave passwords out.", ("caption", "dim-label")))
        self.problem = label(css=("error",), visible=False, wrap=True, ellipsize=Pango.EllipsizeMode.NONE,
                             max_width_chars=40)
        self.form.append(self.problem)
        self.name.connect("changed", lambda _: self.show_problem(None))
        self.command.get_buffer().connect("changed", lambda _: self.show_problem(None))

        actions = Gtk.Box(spacing=8)
        if original is not None:
            delete = Gtk.Button(label="Delete")
            delete.add_css_class("snippets-delete")
            delete.connect("clicked", lambda _: self.delete())
            actions.append(delete)
        actions.append(Gtk.Box(hexpand=True))
        cancel = Gtk.Button(label="Cancel")
        cancel.connect("clicked", lambda _: self.show())
        actions.append(cancel)
        save = Gtk.Button(label="Save")
        save.add_css_class("suggested-action")
        save.connect("clicked", lambda _: self.save())
        actions.append(save)
        self.form.append(actions)
        self.form.set_visible(True)
        self.name.grab_focus()
        self.page.set_visible(False)

    def add_folders(self, box):
        """The folders there are, to choose one instead of typing it."""
        try:
            folders = sorted({item["folder"] for item in read_commands()} - {""}, key=str.casefold)
        except (OSError, ValueError):
            folders = []
        self.folders = {}
        if not folders:
            return
        chips = Adw.WrapBox(child_spacing=6, line_spacing=6, margin_top=3)
        for name in folders:
            chip = Gtk.ToggleButton(child=label(name, max_width_chars=24), focus_on_click=False)
            chip.add_css_class("snippets-folder")
            chip.connect("clicked", lambda chip, name=name: self.folder.set_text(name if chip.get_active() else ""))
            self.folders[name] = chip
            chips.append(chip)

        def show_chosen(*_):
            for name, chip in self.folders.items():
                chip.set_active(name == self.folder.get_text().strip())
        self.folder.connect("changed", show_chosen)
        show_chosen()
        box.append(chips)

    def show_problem(self, where, text=None):
        for name, widget, problem in (("name", self.name, self.name_problem),
                                      ("command", self.command_box, self.command_problem)):
            (widget.add_css_class if where == name else widget.remove_css_class)("error")
            problem.set_visible(where == name)
        self.problem.set_label(text or "")
        self.problem.set_visible(bool(text))
        if where:
            (self.name if where == "name" else self.command).grab_focus()

    def commit(self, value):
        """Replace the edited one with @value, or nothing; whether it could.
        What is saved can have changed: another window may have saved some."""
        try:
            items = read_commands()
            if self.original is None:
                items.append(value)
            elif self.original not in items:
                self.show_problem(None, "This snippet was changed or deleted in another window.")
                return None
            else:
                index = items.index(self.original)
                items[index:index + 1] = [value] if value else []
            save_commands(items)
        except (OSError, ValueError):
            self.show_problem(None, "Could not save snippets.")
            return None
        return True

    def save(self):
        value = dict(name=self.name.get_text().strip(), folder=self.folder.get_text().strip(),
                     command=self.command.get_buffer().props.text)
        if not value["name"]:
            self.show_problem("name")
        elif not value["command"].strip():
            self.show_problem("command")
        elif self.commit(value):
            self.show()

    def delete(self):
        deleted = self.original
        if self.commit(None):
            self.show()
            self.say(f"{deleted['name']} deleted", "Undo", lambda: self.restore(deleted))

    def restore(self, item):
        # Its place among the others does not matter: they are sorted.
        try:
            save_commands([*read_commands(), item])
        except (OSError, ValueError):
            self.say("Could not save snippets.")
            return
        self.say(None)
        self.fill()


class SnippetsAddin(GObject.Object, Flickterm.WindowAddin):
    def do_load(self, window):
        self.window = window
        self.popover = Gtk.Popover()
        self.menu = Gtk.MenuButton(icon_name="flickterm-modifier-key-symbolic", tooltip_text="Snippets",
                                   popover=self.popover)
        self.menus = {}   # each popover's, made at its first use
        self.popover.connect("show", self.on_show)
        self.add_controls(self.menu, None)
        self.add_action("show", "Show Snippets", None, lambda *_: self.menu.popup())
        window.flickterm_snippet_picker = self.show_list

    def do_unload(self, window):
        del window.flickterm_snippet_picker
        for menu in self.menus.values():
            for later in list(menu.waiting):
                later.stop()

    def on_show(self, popover):
        # A click elsewhere closes the editor too: what was typed stays.
        if popover not in self.menus or not self.menus[popover].editing:
            self.show_list(popover)

    def show_list(self, popover, insert=None):
        if popover not in self.menus:
            self.menus[popover] = SnippetsMenu(self.window, popover, insert)
        self.menus[popover].show()
