# SPDX-License-Identifier: GPL-3.0-or-later
"""Send a command to selected terminals in this window."""

import gi

gi.require_version("Gtk", "4.0")
gi.require_version("Gdk", "4.0")
gi.require_version("Flickterm", "1")
from gi.repository import Flickterm, Gdk, GObject, Gtk, Pango


class BroadcastAddin(GObject.Object, Flickterm.WindowAddin):
    def do_load(self, window):
        self.window = window
        self.rows = {}
        self.busy = set()   # left out because a program ran there, not by the user
        self.included = {}  # busy, but selected by the user: the program that ran there then
        self.typed = False
        self.toggle = Gtk.ToggleButton(icon_name="flickterm-radio-wave-symbolic", tooltip_text="Broadcast Command")
        self.bar = Gtk.Box(spacing=6, margin_top=6, margin_bottom=6, margin_start=8, margin_end=8, visible=False)
        self.targets = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=4)
        scroll = Gtk.ScrolledWindow(child=self.targets, width_request=280, max_content_height=300,
                                    propagate_natural_height=True, hscrollbar_policy=Gtk.PolicyType.NEVER)
        self.select = Gtk.MenuButton(popover=Gtk.Popover(child=scroll))
        self.bar.append(self.select)
        self.entry = Gtk.TextView(monospace=True, wrap_mode=Gtk.WrapMode.CHAR, accepts_tab=False,
                                  top_margin=6, bottom_margin=6, left_margin=6, right_margin=6)
        self.entry.get_buffer().connect("changed", self.edited)
        keys = Gtk.EventControllerKey()
        keys.set_propagation_phase(Gtk.PropagationPhase.CAPTURE)
        keys.connect("key-pressed", self.on_key)
        self.entry.add_controller(keys)
        # One line high until there are more. Without a scrollbar, whose own
        # least height is that of two.
        self.bar.append(Gtk.ScrolledWindow(child=self.entry, hexpand=True, propagate_natural_height=True,
                                           max_content_height=100, has_frame=True,
                                           hscrollbar_policy=Gtk.PolicyType.NEVER,
                                           vscrollbar_policy=Gtk.PolicyType.EXTERNAL))
        self.picker = Gtk.Popover()
        self.picker.connect("show", self.pick)
        self.snippets = Gtk.MenuButton(icon_name="flickterm-modifier-key-symbolic", tooltip_text="Snippets",
                                       popover=self.picker)
        self.bar.append(self.snippets)
        self.skipped = Gtk.Label(visible=False, valign=Gtk.Align.CENTER)
        self.skipped.add_css_class("dim-label")
        self.bar.append(self.skipped)
        self.send = Gtk.Button()
        self.send.add_css_class("suggested-action")
        self.send.connect("clicked", self.run)
        self.bar.append(self.send)
        close = Gtk.Button(icon_name="window-close-symbolic", tooltip_text="Close Broadcast")
        close.add_css_class("flat")
        close.connect("clicked", lambda _: self.toggle.set_active(False))
        self.bar.append(close)
        for button in (self.select, self.snippets, self.send, close):
            button.set_valign(Gtk.Align.CENTER)   # not as high as several lines
        self.toggle.connect("toggled", self.toggled)
        self.add_controls(self.toggle, self.bar)
        self.add_action("show", "Broadcast Command", None, self.show_bar)
        self.update()

    def do_unload(self, window):
        for terminal in list(self.rows):
            self.do_terminal_removed(window, terminal)

    def show_bar(self, *_):
        self.toggle.set_active(True)
        self.entry.grab_focus()

    def toggled(self, toggle):
        active = toggle.get_active()
        self.bar.set_visible(active)
        self.skipped.set_visible(False)
        if active:
            self.included.clear()
            self.leave_out_busy()
            self.entry.grab_focus()
        else:
            terminal = Flickterm.window_get_active_terminal(self.window)
            if terminal:
                Flickterm.terminal_focus(terminal)

    @staticmethod
    def is_busy(terminal):
        """The command would go to the program there, not to a shell. With ssh
        that is a shell elsewhere: what broadcasting is for."""
        return Flickterm.terminal_is_busy(terminal) \
            and (Flickterm.terminal_get_program(terminal) or "").lower() != "ssh"

    def leave_out_busy(self):
        for terminal, (check, _) in self.rows.items():
            if self.is_busy(terminal):
                if check.get_active() and not self.is_included(terminal):
                    self.leave_out(terminal)
            else:
                self.included.pop(terminal, None)
                if terminal in self.busy:
                    check.set_active(True)

    def leave_out(self, terminal):
        self.rows[terminal][0].set_active(False)
        self.busy.add(terminal)
        self.update()

    def is_included(self, terminal):
        """The user chose it with the program that is running there now."""
        return terminal in self.included and self.included[terminal] == Flickterm.terminal_get_program(terminal)

    def edited(self, buffer):
        # A new command: programs may have started or ended since the last.
        typed = bool(buffer.props.text)
        if typed:
            self.skipped.set_visible(False)
            if not self.typed:
                self.leave_out_busy()
        self.typed = typed
        self.update()

    def pick(self, popover):
        picker = getattr(self.window, "flickterm_snippet_picker", None)
        if picker:
            picker(popover, self.insert)
        else:
            popover.set_child(Gtk.Label(label="Turn on Snippets in Preferences."))

    def insert(self, command):
        self.entry.get_buffer().set_text(command)
        self.entry.grab_focus()

    def do_terminal_added(self, window, terminal):
        title = Gtk.Label(xalign=0, ellipsize=Pango.EllipsizeMode.END)
        check = Gtk.CheckButton(child=title, active=True)
        check.connect("toggled", self.chosen, terminal)
        self.targets.append(check)

        def rename(*_):
            title.set_label(Flickterm.terminal_get_title(terminal) or "Terminal")

        # Without a title of its own, it is called after its folder.
        self.rows[terminal] = (check, [terminal.connect(f"notify::{name}", rename)
                                       for name in ("title", "current-directory-uri")])
        rename()
        self.update()

    def do_terminal_removed(self, window, terminal):
        self.busy.discard(terminal)
        self.included.pop(terminal, None)
        row = self.rows.pop(terminal, None)
        if row:
            check, handlers = row
            for handler in handlers:
                terminal.disconnect(handler)
            self.targets.remove(check)
            self.update()

    def chosen(self, check, terminal):
        self.busy.discard(terminal)
        self.included.pop(terminal, None)
        if check.get_active() and self.is_busy(terminal):
            self.included[terminal] = Flickterm.terminal_get_program(terminal)
        self.update()

    def selected(self):
        return [term for term, (check, _) in self.rows.items() if check.get_active()]

    def update(self, *_):
        count = len(self.selected())
        self.select.set_label(f"Terminals ({count}/{len(self.rows)})")
        self.send.set_label(f"Send to {count}")
        self.send.set_sensitive(bool((count or self.busy) and self.entry.get_buffer().props.text.strip()))

    def on_key(self, controller, key, code, state):
        enter = key in (Gdk.KEY_Return, Gdk.KEY_KP_Enter) and not state & Gdk.ModifierType.SHIFT_MASK
        # An input method may use them, to accept or cancel what it composes.
        if (enter or key == Gdk.KEY_Escape) and self.entry.im_context_filter_keypress(controller.get_current_event()):
            return True
        if key == Gdk.KEY_Escape:
            self.toggle.set_active(False)
            return True
        if enter:
            self.run()
            return True
        return False

    def run(self, *_):
        command = self.entry.get_buffer().props.text
        targets = self.selected()
        if not command.strip():
            return
        if not targets:
            # Select those that are free by now. Sending is for the next time:
            # never to more terminals than the button said.
            self.leave_out_busy()
            return
        # A program may have started since they were selected.
        skipped = [term for term in targets if self.is_busy(term) and not self.is_included(term)]
        for terminal in skipped:
            self.leave_out(terminal)
        self.skipped.set_label(f"Skipped {len(skipped)} busy terminal{'s' if len(skipped) > 1 else ''}")
        self.skipped.set_visible(bool(skipped))
        targets = [term for term in targets if term not in skipped]
        if not targets:
            return
        failed = [term for term in targets if Flickterm.terminal_get_window(term) != self.window
                  or not Flickterm.terminal_run_command(term, command)]
        if failed:
            # A retry must never repeat a command that was already sent.
            for terminal in targets:
                self.rows[terminal][0].set_active(terminal in failed)
            self.send.set_label(f"Retry {len(failed)}")
        else:
            self.entry.get_buffer().set_text("")
        self.entry.grab_focus()
