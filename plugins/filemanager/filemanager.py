# SPDX-License-Identifier: GPL-3.0-or-later
"""mfatfm (https://github.com/mfat/mfatfm) at the active terminal's folder:
in a tab, beside the terminal or under it. In a terminal that runs ssh, at the
server, over a connection of its own that is started as that ssh was: not on
in a Flatpak, which sees only the folders the user chooses. mfatfm and mfatsftp
are copies, in this folder (scripts/update-mfatfm.py)."""

import os
import re
import sys
from urllib.parse import unquote, urlsplit

import gi

gi.require_version("Gtk", "4.0")
gi.require_version("Adw", "1")
gi.require_version("Flickterm", "1")
from gi.repository import Flickterm, GLib, GObject  # noqa: E402

TITLE = "File Browser"
ASK = "Flickterm could not tell how this terminal is connected."
HERE = "These are the files on this computer, not the server's."
FOLLOWS_SSH = not os.path.exists("/.flatpak-info")
BUSY = "Files are still being copied, moved or deleted. Closing will stop that."
PLACES = (
    # As Split Left and the others, which they come after under Split in the menus.
    ("open-left", "Split Left (File Browser)", Flickterm.Place.SPLIT_LEFT),
    ("open-beside", "Split Right (File Browser)", Flickterm.Place.SPLIT_RIGHT),
    ("open-above", "Split Up (File Browser)", Flickterm.Place.SPLIT_UP),
    ("open-under", "Split Down (File Browser)", Flickterm.Place.SPLIT_DOWN),
    ("open-tab", "New Tab (File Browser)", Flickterm.Place.TAB),
)
TITLE_FOLDER = re.compile(r"(\([^)]*\))?[^\s@:]+@(?P<host>[^\s@:]+): ?(?P<path>(~(?=/|$)|/).*)$")
_view_class = None


def log(message):
    print(f"File Browser: {message}", file=sys.stderr, flush=True)


def is_here(host):
    here = GLib.get_host_name().lower()
    return host.lower() in ("", "localhost", here, here.split(".")[0])


def reported_folder(terminal):
    """The host and folder the shell reports, or None."""
    reported = terminal.get_property("current-directory-uri") or ""
    if reported.startswith("/"):   # some shells send the path alone
        return "", reported
    uri = urlsplit(reported)
    path = unquote(uri.path)
    return (uri.hostname or "", path) if uri.scheme == "file" and path.startswith("/") else None


def title_folder(terminal):
    """The same from a title such as "me@server: ~/site", which bash has on
    Debian, Ubuntu and Fedora unless set otherwise."""
    match = TITLE_FOLDER.match(terminal.get_property("title") or "")
    return (match["host"], match["path"]) if match else None


def server_folder(terminal, ssh):
    """The folder the server's shell is in, if that can be told; else its
    home. It may not be there: see Server."""
    for found in (reported_folder(terminal), title_folder(terminal)):
        if found is None:
            continue
        host, path = found
        # Many servers give no name, or "localhost", or have this computer's.
        # The last word from here is the folder that ssh was started in.
        if not is_here(host) or os.path.realpath(os.path.expanduser(path)) != os.path.realpath(ssh.folder):
            return path
    log(f"{ssh.destination} does not say which folder its shell is in: opening the home folder")
    return "~"


def target_of(ssh):
    """What mfatfm calls the server. The connection itself is ssh's matter."""
    from mfatfm import SftpTarget, parse_location

    if "://" in ssh.destination:
        return parse_location(ssh.destination).target
    user, _, host = ssh.destination.rpartition("@")
    return SftpTarget(host=host, user=user or ssh.user or None, port=ssh.port or None)


def windows_askpass():
    """What ssh asks for a password with, beside Flickterm's own program."""
    import ctypes

    name = ctypes.create_unicode_buffer(32768)
    ctypes.windll.kernel32.GetModuleFileNameW(None, name, len(name))
    path = os.path.join(os.path.dirname(name.value), "flickterm-askpass.exe")
    return path if os.path.isfile(path) else None


def view_class():
    """mfatfm's view, made to fit in here. Loaded at the first use: turning
    the plugin on must not slow down Flickterm's start."""
    global _view_class
    if _view_class is not None:
        return _view_class
    folder = os.path.dirname(os.path.abspath(__file__))
    if folder in sys.path:
        sys.path.remove(folder)
    sys.path.insert(0, folder)   # these copies, before any that are installed
    import mfatsftp
    from mfatfm import FileManagerView, Location, Settings, SftpBackend, use_settings

    if os.name == "nt":
        from mfatfm.askpass import set_program

        set_program(windows_askpass())
    settings = Settings(os.path.join(Flickterm.get_config_dir("filemanager"), "settings.json"))
    if settings.get("dual_pane") is None:
        settings.set("dual_pane", False)
    use_settings(settings)

    class Server(SftpBackend):
        """The terminal's server. The folder to start in is only what the
        terminal said: it can be another server's, further on."""

        def __init__(self, target, start, **options):
            super().__init__(target, **options)
            self.start = start

        def normalize(self, path):
            if path == self.start and path != "~":
                self.start = None
                try:
                    self.client.stat(super().normalize(path).rstrip("/") + "/.")   # fails unless it is a folder
                except OSError as error:
                    log(f"cannot open {path!r} on {self.display_name} ({error}): opening the home folder")
                    path = "~"
            return super().normalize(path)

    class View(FileManagerView):
        def __init__(self, folder, open_terminal, busy_changed, ssh=None, server_folder="~"):
            self.ssh, self.target = ssh, target_of(ssh) if ssh else None
            self.start = server_folder
            here = Location(path=folder)
            super().__init__(left=Location(path=server_folder, target=self.target) if ssh else here, right=here,
                             connection_factory=self.connection,
                             open_terminal=lambda location: open_terminal(self, location))
            # Its own window has this in the header bar.
            self.left_pane.toolbar.sort_split_button.get_parent().prepend(self.operations_button)
            add = self.operations_button.add

            def added(operation):
                add(operation)
                operation.connect("finished", lambda *_: busy_changed(self))
                busy_changed(self)

            self.operations_button.add = added

        def is_terminals(self, target):
            return self.target is not None and target.key == self.target.key

        def connection(self, target):
            if not self.is_terminals(target):
                return SftpBackend(target)
            ssh = self.ssh
            return Server(target, self.start, connector=lambda env: mfatsftp.from_command(
                ssh.files(), env={**env, **ssh.environment}, cwd=ssh.files_folder()))

        def do_grab_focus(self):
            self.active_pane.focus_view()
            return True

    _view_class = View
    return View


class FileManagerAddin(GObject.Object, Flickterm.WindowAddin):
    def do_load(self, window):
        self.window, self.views = window, []
        self.ssh, self.waiting = (None, 0), 0
        self.watching = False
        if FOLLOWS_SSH and os.name != "nt":
            self.watch()
        for name, title, place in PLACES:
            self.add_action(name, title, None, lambda *_, place=place: self.open(place))
            self.add_menu_item(Flickterm.Menu.SPLIT, title, name)

    def do_unload(self, window):
        if self.waiting:
            GLib.source_remove(self.waiting)
            self.waiting = 0
        self.ssh = (None, 0)
        for view in self.views:
            view.shutdown()
        self.views = []

    def do_tab_closed(self, window, view):
        if view in self.views:
            self.views.remove(view)
            view.shutdown()

    def watch(self):
        self.watching = True
        self.watch_program(["ssh"], "SSH", self.ssh_changed)

    def ssh_changed(self, _addin, terminal, pid, _session):
        self.ssh = (terminal, pid)

    def open(self, place):
        terminal = Flickterm.window_get_active_terminal(self.window)
        if FOLLOWS_SSH and not self.watching and terminal is not None:
            # Windows: from the first use on, as it means to go through all
            # processes time and again. What runs is told in a moment.
            self.watch()

            def told():
                self.waiting = 0
                self.open(place)
                return GLib.SOURCE_REMOVE

            self.waiting = GLib.timeout_add(500, told)
            return
        # Not terminal_get_program() alone: it leaves out a program that the
        # terminal was opened with, such as a profile's.
        if terminal is not None and self.ssh[0] == terminal:
            self.show_server(place, terminal)
        elif terminal is None or (Flickterm.terminal_get_program(terminal) or "").lower() != "ssh":
            self.show(place, terminal)
        elif not FOLLOWS_SSH:
            view = self.show(place, terminal)

            def shown(_view, side, _uri):
                if side == "left":   # not the hidden one
                    view.disconnect(handler)
                    view.left_pane.show_toast(HERE)

            handler = view.connect("location-changed", shown)
        elif not self.waiting:
            # Just started: Flickterm tells of it in a moment.
            tries = iter(range(20))

            def look():
                if self.ssh[0] != terminal and next(tries, None) is not None:
                    return GLib.SOURCE_CONTINUE
                self.waiting = 0
                if Flickterm.window_get_active_terminal(self.window) == terminal:
                    self.show_server(place, terminal)
                return GLib.SOURCE_REMOVE

            self.waiting = GLib.timeout_add(100, look)

    def show_server(self, place, terminal):
        view_class()   # also finds the modules in this folder
        import sshcommand

        try:
            if self.ssh[0] != terminal:
                raise sshcommand.UnknownCommand("not found")
            ssh = sshcommand.read(self.ssh[1])
            target_of(ssh)
        except (FileNotFoundError, ProcessLookupError):   # it has just ended
            self.show(place, terminal)
            return
        except (OSError, ValueError) as error:
            log(f"ssh's command line: {error}")
            view = self.show(place, terminal)
            view.active_pane.show_toast(ASK)
            view.show_connect_dialog()
            return
        self.show(place, terminal, ssh)

    def show(self, place, terminal, ssh=None):
        folder = Flickterm.terminal_get_directory(terminal) if terminal else None
        if folder is None:
            if terminal is not None:
                log("the terminal's folder is not known: opening the home folder")
            folder = os.path.expanduser("~")
        view = view_class()(folder, self.open_terminal, self.busy_changed, ssh,
                            server_folder(terminal, ssh) if ssh else "~")
        title = f"{TITLE}: {view.target.display_name}" if ssh else TITLE
        self.views.append(view)
        if place == Flickterm.Place.TAB:
            self.add_tab(view, title)
        else:
            self.add_split(view, title, place)
        return view

    def open_terminal(self, view, location):
        command, folder, environment = None, location.path, None
        target = location.target
        if target is not None:
            import sshcommand

            if view.is_terminals(target):
                ssh = view.ssh
            else:
                port = ["-p", str(target.port)] if target.port else []
                ssh = sshcommand.SshCommand(target.ssh_destination, login=port, folder=os.path.expanduser("~"))
            command, folder = ssh.terminal(location.path), ssh.folder
            environment = [f"{name}={value}" for name, value in ssh.environment.items()]
        Flickterm.window_open_terminal(self.window, Flickterm.Place.TAB, command, folder, environment, None)

    def busy_changed(self, view):
        if view in self.views:
            self.set_busy(view, BUSY if view.has_running_operations() else None)
