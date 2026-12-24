# SPDX-License-Identifier: GPL-3.0-or-later
"""Vim controls for local Linux terminals. No terminal input fallback."""
import json
import os
from pathlib import Path
import socket
import struct
import time

import gi

gi.require_version("Gtk", "4.0")
gi.require_version("Flickterm", "1")
from gi.repository import Flickterm, GLib, GObject, Gtk  # noqa: E402


# In every version of the companion, to tell an older one from someone else's file.
MARK = b"g:loaded_flickterm"


class VimSetup(GObject.Object, Flickterm.AppAddin):
    def do_create_preferences(self):
        box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=12, margin_top=12,
                      margin_bottom=12, margin_start=12, margin_end=12)
        status = Gtk.Label(wrap=True)
        buttons = Gtk.Box(spacing=12, halign=Gtk.Align.CENTER)
        install = Gtk.Button()
        remove = Gtk.Button(label="Remove Vim Controls")
        buttons.append(install)
        buttons.append(remove)
        box.append(status)
        box.append(buttons)
        target = Path.home() / ".vim/plugin/flickterm.vim"
        source = Path(__file__).with_name("flickterm.vim")

        def read():
            """What is there: None, or its contents and whether it is ours."""
            if not os.path.lexists(target):
                return None
            data = target.read_bytes()
            return data, MARK in data

        def update():
            found = read()
            ours = found is not None and found[1]
            current = ours and found[0] == source.read_bytes()
            install.set_label("Update Vim Controls" if ours else "Set Up Vim")
            install.set_visible(not current)
            remove.set_visible(ours)
            status.set_label("Reopen Vim to use the editing buttons." if current else
                             "An update is ready for the editing buttons." if ours else
                             "Add editing buttons by installing a small Vim plugin.")

        def on_install(_button):
            try:
                found = read()
                target.parent.mkdir(parents=True, exist_ok=True)
                # Never over a file that is not ours.
                with target.open("wb" if found and found[1] else "xb") as output:
                    output.write(source.read_bytes())
                update()
            except OSError:
                status.set_label("Couldn’t change your Vim setup.")

        def on_remove(_button):
            try:
                found = read()
                if found and found[1]:
                    target.unlink()
                update()
            except OSError:
                status.set_label("Couldn’t change your Vim setup.")

        install.connect("clicked", on_install)
        remove.connect("clicked", on_remove)
        try:
            update()
        except OSError:
            status.set_label("Couldn’t read your Vim setup.")
            buttons.set_visible(False)
        return box


# Menu order, and that of the actions in flickterm.vim. The bottom bar gets
# the quick ones in the same order.
COMMANDS = (
    ("save", "Save", "document-save-symbolic", True),
    ("save-close", "Save and Close", None, False),
    ("close", "Close", None, False),
    ("undo", "Undo", "edit-undo-symbolic", True),
    ("redo", "Redo", "edit-redo-symbolic", True),
    ("select-all", "Select All", None, False),
    ("copy", "Copy", None, False),
    ("paste", "Paste", None, False),
    ("next-match", "Next Match", None, False),
    ("previous-match", "Previous Match", None, False),
    ("clear-highlighting", "Clear Highlighting", None, False),
    ("split", "Split", None, False),
    ("next-window", "Next Window", None, False),
    ("next-file", "Next File", None, False),
    ("numbers", "Line Numbers", None, True),
    ("wrap", "Wrap Lines", None, False),
)


class VimControls(GObject.Object, Flickterm.WindowAddin):
    def do_load(self, window):
        self.timer = self.server = self.peer = None
        if os.getenv("XDG_RUNTIME_DIR") and hasattr(socket, "SO_PEERCRED"):
            self.watch_program(["vim", "vi", "view", "vimdiff", "vim.basic", "vim.gtk3", "vim.nox"], "Vim", self.attach)

    def do_unload(self, window):
        self.stop()

    def stop(self):
        if self.timer:
            GLib.source_remove(self.timer)
            self.timer = None
        self.disconnect_peer()
        if self.server:
            self.server.close()
            self.server = None
            try:
                self.path.unlink(missing_ok=True)
            except OSError:
                pass
        self.actions = {}

    def attach(self, addin, terminal, pid, session):
        self.stop()
        if terminal is None:
            return
        self.pid = pid
        self.session = session
        self.path = Path(os.environ["XDG_RUNTIME_DIR"]) / f"flickterm-vim-{pid}"
        server = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        try:
            server.setblocking(False)
            server.bind(str(self.path))
            server.listen(1)
        except OSError:
            server.close()
            return
        self.server = server
        self.timer = GLib.timeout_add(100, self.poll)

    def disconnect_peer(self):
        if self.peer:
            self.peer.close()
            self.peer = None
            for action in self.actions.values():
                action.set_enabled(False)
        self.buffer = b""
        self.pending = None
        self.request = 0

    def poll(self):
        try:
            if not self.peer:
                peer, _ = self.server.accept()
                peer.setblocking(False)
                # Only the editor leading this pane's foreground group.
                pid, uid, _ = struct.unpack("3i", peer.getsockopt(socket.SOL_SOCKET, socket.SO_PEERCRED, 12))
                if (pid, uid) != (self.pid, os.getuid()):
                    peer.close()
                    return True
                self.peer = peer
            if self.pending and time.monotonic() > self.pending:
                self.disconnect_peer()  # never retry an edit
                return True
            data = self.peer.recv(4096)
            if not data or len(self.buffer) + len(data) > 8192:
                self.disconnect_peer()
                return True
            self.buffer += data
            while b"\n" in self.buffer:
                line, self.buffer = self.buffer.split(b"\n", 1)
                self.update(json.loads(line))
        except BlockingIOError:
            pass
        except (OSError, ValueError, RecursionError):
            self.disconnect_peer()
        return True

    def update(self, state):
        if not isinstance(state, list) or len(state) != 6 + len(COMMANDS) or not all(type(i) is int for i in state):
            raise ValueError("Unexpected Vim state")
        reply, _buf, _win, _tick, numbers, wrap, *available = state
        if reply != self.request:
            return
        self.pending = None
        self.state = state[1:]
        if not self.actions:
            for (key, label, icon, quick), can in zip(COMMANDS, available):
                if can < 0:   # this Vim has no clipboard
                    continue
                action = self.add_program_command(self.session, label, icon, quick, key in ("numbers", "wrap"),
                                                  lambda _, name=key: self.invoke(name))
                if action is None:
                    return
                self.actions[key] = action
        for (key, *_), can in zip(COMMANDS, available):
            if key in self.actions:
                self.actions[key].set_enabled(can > 0)
        for key, checked in (("numbers", numbers), ("wrap", wrap)):
            self.actions[key].set_state(GLib.Variant("b", bool(checked)))

    def invoke(self, name):
        if self.pending or not self.peer:
            return
        self.request += 1
        packet = json.dumps([self.request, name, self.state]) + "\n"
        try:
            self.peer.sendall(packet.encode())
        except OSError:
            self.disconnect_peer()
            return
        self.pending = time.monotonic() + 2
        for action in self.actions.values():
            action.set_enabled(False)
