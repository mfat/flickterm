# SPDX-License-Identifier: GPL-3.0-or-later
"""What the plugin tests share: a flickterm with throwaway settings and
plugins, its log, and checks."""
from __future__ import annotations

import os
import shutil
import subprocess
import sys
import time

from throwaway import throwaway_folder
from waiting import Log, TimedOut


def can_run() -> bool:
    if sys.platform.startswith("linux") and shutil.which("xdotool") and "DISPLAY" in os.environ \
            and not os.environ.get("WAYLAND_DISPLAY"):
        return True
    print("skipped: needs Linux, xdotool and an X display of its own")
    return False


class Driver:
    def __init__(self, name: str, flickterm: str, schemas: str, enabled: list[str] | None, **extra: str) -> None:
        self.home = throwaway_folder(prefix=f"flickterm-{name}-")
        self.plugins = os.path.join(self.home, "data", "flickterm", "plugins")
        os.makedirs(self.plugins)
        self.flickterm, self.name, self.enabled = os.path.abspath(flickterm), name, enabled
        self.env = dict(os.environ, GSETTINGS_BACKEND="keyfile", GSETTINGS_SCHEMA_DIR=os.path.abspath(schemas),
                        SHELL="/bin/sh", PS1="$ ",   # also for root, as in CI
                        XDG_CONFIG_HOME=os.path.join(self.home, "config"),
                        XDG_CACHE_HOME=os.path.join(self.home, "cache"), XDG_DATA_HOME=os.path.join(self.home, "data"),
                        G_MESSAGES_DEBUG="flickterm", FLICKTERM_NOTIFY_LOG="1", **extra)
        # Its own, as flickterm notes there whether its plugins let it start.
        if "XDG_STATE_HOME" not in extra:
            self.env["XDG_STATE_HOME"] = os.path.join(self.home, "state")
        self.log_path = os.path.join(self.home, "log")
        self.says = Log(self.log_path)
        self.failures: list[str] = []
        self.proc = None

    def add_plugin(self, folder: str) -> None:
        """A folder, or a library with its .plugin file beside it."""
        name = os.path.basename(folder)
        if os.path.isdir(folder):
            shutil.copytree(folder, os.path.join(self.plugins, name))
            return
        module = name.removeprefix("lib").split(".")[0]
        os.makedirs(os.path.join(self.plugins, module))
        for path in (folder, os.path.join(os.path.dirname(folder), f"{module}.plugin")):
            shutil.copy(path, os.path.join(self.plugins, module))

    def __enter__(self) -> "Driver":
        if self.enabled is not None:   # else as at the first start
            self.gsettings("set", "enabled-plugins", repr(self.enabled))
        with open(self.log_path, "w") as out:
            self.proc = subprocess.Popen([self.flickterm, f"--gapplication-app-id=io.github.mfat.flickterm."
                                          f"{self.name.title().replace('-', '')}{os.getpid()}"],
                                         env=self.env, cwd=self.home, stdout=out, stderr=subprocess.STDOUT)
        return self

    def __exit__(self, kind, value, trace) -> None:
        if kind is None and self.proc.poll() is None:
            # CI's containers have no accessibility bus, which GTK mentions.
            warnings = [line for line in self.log().splitlines() if "accessibility bus" not in line and any(
                word in line for word in ("CRITICAL", "Gtk-WARNING", "Adwaita-WARNING", "GLib-GObject-WARNING"))]
            self.check("no critical warnings" + "".join(f"\n     {line}" for line in warnings), not warnings)
        # Gone before the next test looks for its own window here.
        subprocess.run(["pkill", "-P", str(self.proc.pid)])
        self.proc.terminate()
        try:
            self.proc.wait(10)
        except subprocess.TimeoutExpired:
            self.proc.kill()
            self.proc.wait()
        if self.failures or kind is not None:
            print(self.log())

    def check(self, name: str, ok: bool) -> None:
        print(f"{'ok  ' if ok else 'FAIL'} {name}", flush=True)
        if not ok:
            self.failures.append(name)

    def gsettings(self, *args: str) -> str:
        return subprocess.run(["gsettings", args[0], "io.github.mfat.flickterm", *args[1:]], env=self.env, check=True,
                              capture_output=True, text=True).stdout

    def log(self) -> str:
        with open(self.log_path, errors="replace") as f:
            return f.read()

    def happens(self, predicate, seconds=10.0) -> bool:
        """Whether it comes true, or the log says it, while flickterm runs.
        For a check: do not ignore the result."""
        if isinstance(predicate, str):
            text = predicate
            predicate = lambda: text in self.log()   # noqa: E731
        deadline = time.monotonic() + seconds
        while time.monotonic() < deadline:
            if predicate():
                return True
            if self.proc.poll() is not None:
                return False
            time.sleep(0.05)
        return predicate()

    def wait_for(self, predicate, seconds=10.0) -> None:
        """Until then; raises TimedOut, which ends the test."""
        if not self.happens(predicate, seconds):
            what = repr(predicate) if isinstance(predicate, str) else "what was waited for"
            ended = " (flickterm has ended)" if self.proc.poll() is not None else ""
            raise TimedOut(f"{what} did not come within {seconds:g} s{ended}")

    def xdo(self, *args: str) -> None:
        subprocess.run(["xdotool", *args], stdout=subprocess.DEVNULL, timeout=20)

    def focus(self, *which: str) -> None:
        """The keyboard to the window, and there to stay: on a busy machine a
        window can lose it again while it is being set up."""
        self.wait_for("window size remembered", 20)   # painted: it takes keys now
        find = ["xdotool", "search", "--onlyvisible", *(which or ("--class", "flickterm"))]
        held = 0
        for _ in range(60):
            windows = subprocess.run(find, capture_output=True, text=True).stdout.split()
            has = subprocess.run(["xdotool", "getwindowfocus"], capture_output=True, text=True).stdout.strip()
            if windows and has == windows[-1]:
                held += 1
                if held == 4:
                    break
            elif windows:
                held = 0
                self.xdo("windowfocus", windows[-1])
            time.sleep(0.2)
        else:
            raise TimedOut("the window did not keep the keyboard")

    def palette(self, text: str) -> None:
        """Run a command from the palette, once it takes keys."""
        ready = self.log().count("palette ready")
        self.xdo("key", "ctrl+shift+p")
        self.wait_for(lambda: self.log().count("palette ready") > ready, 20)
        self.xdo("type", "--delay", "15", text)
        self.xdo("key", "Return")

    def probe(self) -> None:
        """A plugin that tries things itself (plugin-py) gets to its end."""
        self.check("the probe gets to its end", self.happens("probe done", 60))
        for line in self.log().splitlines():
            if line.startswith(("probe ok: ", "probe FAIL: ")):
                self.check(line.split(": ", 1)[1], line.startswith("probe ok"))

    def preferences(self) -> None:
        shown = self.log().count("preferences page: Appearance")
        self.xdo("key", "ctrl+comma")
        self.wait_for(lambda: self.log().count("preferences page: Appearance") > shown)
        self.focus_preferences()

    def focus_preferences(self) -> None:
        self.focus("--name", "^Preferences$")

    def close_preferences(self) -> None:
        closed = self.log().count("preferences closed")
        # The search first, if it is open, then the window. A message at the
        # bottom of it takes one more.
        self.xdo("key", "ctrl+f", "Escape", "Escape")
        if not self.happens(lambda: self.log().count("preferences closed") > closed, 2):
            self.xdo("key", "Escape")
            self.wait_for(lambda: self.log().count("preferences closed") > closed)
        self.focus()

    def setting(self, text: str, title: str) -> None:
        """Search for a setting: it gets the focus. Raises TimedOut."""
        if not self.finds(text, title):
            raise TimedOut(f"the setting {title!r} was not found")

    def finds(self, text: str, title: str) -> bool:
        """The same, for a check: whether it was found."""
        found = self.log().count(f"preferences setting: {title}")
        for _ in range(3):   # again if the focus moved: the page may be filling its lists
            self.xdo("key", "ctrl+f")
            self.xdo("key", "ctrl+a")
            if self.says.follows(f"preferences search: {text}\n", lambda: self.xdo("type", "--delay", "15", text), 3):
                break
        else:
            return False
        self.xdo("key", "Return")
        return self.happens(lambda: self.log().count(f"preferences setting: {title}") > found)
