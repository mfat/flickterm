# SPDX-License-Identifier: GPL-3.0-or-later
"""Vim controls for local Linux terminals. No terminal input fallback."""
import json
import os
from pathlib import Path
import socket
import struct
import time

import gi

gi.require_version("Flickterm", "1")
from gi.repository import Flickterm, Gio, GLib, GObject  # noqa: E402


# In every version of the companion, to tell an older one from someone else's file.
MARK = b"g:loaded_flickterm"
# Both ends on this computer, and not kept apart by a sandbox.
SUPPORTED = (bool(os.getenv("XDG_RUNTIME_DIR")) and hasattr(socket, "SO_PEERCRED")
             and not os.path.exists("/.flatpak-info"))


class VimSetup(GObject.Object, Flickterm.AppAddin):
    """Vim's end of the connection is there while the plugin is on."""

    @staticmethod
    def targets():
        """Where it belongs, then where it does not: Vim looks for plugins in
        ~/.vim, but beside its settings where those are in ~/.config/vim and
        not in the home folder (":help xdg-vimrc")."""
        home = Path.home()
        usual, moved = home / ".vim", Path(os.getenv("XDG_CONFIG_HOME") or home / ".config") / "vim"
        folders = (usual, moved)
        if (moved / "vimrc").is_file() and not (home / ".vimrc").is_file() and not (usual / "vimrc").is_file():
            folders = (moved, usual)
        return [folder / "plugin/flickterm.vim" for folder in folders]

    @staticmethod
    def ours(target):
        """What is there, if it is ours. None if nothing is."""
        if not os.path.lexists(target):
            return None
        data = target.read_bytes()
        if MARK not in data:
            raise FileExistsError(f"{target} is not Flickterm's")
        return data

    def remove(self, target):
        try:
            if self.ours(target) is not None:
                target.unlink()
        except FileExistsError:
            pass   # someone else's
        except OSError as error:
            print("Vim Controls: not removed:", error, flush=True)

    def do_load(self, app):
        if not SUPPORTED:
            return
        target, other = self.targets()
        try:
            data = Path(__file__).with_name("flickterm.vim").read_bytes()
            found = self.ours(target)
            if found != data:
                target.parent.mkdir(parents=True, exist_ok=True)
                with target.open("xb" if found is None else "wb") as output:
                    output.write(data)
        except OSError as error:
            print("Vim Controls: not set up:", error, flush=True)
        self.remove(other)   # the settings have moved since

    def do_unload(self, app):
        # Also when Flickterm quits. The setting changes only after this.
        if SUPPORTED:
            GLib.idle_add(self.remove_if_off)

    def remove_if_off(self):
        if "vimcontrols" not in Gio.Settings.new("io.github.mfat.flickterm").get_strv("enabled-plugins"):
            for target in self.targets():
                self.remove(target)
        return GLib.SOURCE_REMOVE


# Named as Vim names them, not as other editors do.
# Menu order, and that of the actions in flickterm.vim. The bottom bar gets
# the quick ones in the same order. The keys are written as in Vim's help.
COMMANDS = (
    ("save", "Write", ":w", "document-save-symbolic", True),
    ("save-close", "Write and Quit", ":wq", None, False),
    ("close", "Quit", ":q", None, False),
    ("undo", "Undo", "u", "edit-undo-symbolic", True),
    ("redo", "Redo", "CTRL-R", "edit-redo-symbolic", True),
    ("select-all", "Select All", "ggVG", None, False),
    ("copy", "Yank", '"+y', None, False),
    ("paste", "Put", '"+gP', None, False),
    ("find", "Search", "/", None, False),
    ("next-match", "Next Match", "n", None, False),
    ("previous-match", "Previous Match", "N", None, False),
    ("clear-highlighting", "No Highlight Search", ":noh", None, False),
    ("split", "Split", ":sp", None, False),
    ("next-window", "Next Window", "CTRL-W w", None, False),
    ("next-file", "Next Buffer", ":bn", None, False),
    ("numbers", "Number", ":set nu!", None, True),
    ("wrap", "Wrap", ":set wrap!", None, False),
)


class VimControls(GObject.Object, Flickterm.WindowAddin):
    def do_load(self, window):
        self.timer = self.server = self.peer = None
        if SUPPORTED:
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
            for (key, label, keys, icon, quick), can in zip(COMMANDS, available):
                if can < 0:   # this Vim has no clipboard
                    continue
                action = self.add_program_command(self.session, label, icon, quick, key in ("numbers", "wrap"),
                                                  lambda _, name=key: self.invoke(name))
                if action is None:
                    return
                self.set_program_command_keys(action, keys)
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
