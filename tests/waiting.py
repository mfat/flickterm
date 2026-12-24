# SPDX-License-Identifier: GPL-3.0-or-later
"""How the tests wait: for a condition, never for a time. Mostly for what
flickterm says in its log (G_MESSAGES_DEBUG=flickterm)."""
from __future__ import annotations

import subprocess
import time


def wait_for(predicate, seconds=10.0) -> bool:
    deadline = time.monotonic() + seconds
    while time.monotonic() < deadline:
        if predicate():
            return True
        time.sleep(0.05)
    return bool(predicate())


def xdo(*args: str) -> str:
    return subprocess.run(["xdotool", *args], capture_output=True, text=True, timeout=20).stdout.strip()


class Log:
    def __init__(self, path: str) -> None:
        self.path = path

    def read(self) -> str:
        with open(self.path, errors="replace") as f:
            return f.read()

    def count(self, text: str) -> int:
        return self.read().count(text)

    def wait(self, text: str, seconds=10.0) -> bool:
        return wait_for(lambda: self.count(text) > 0, seconds)

    def then(self, text: str, act, seconds=10.0) -> bool:
        """Do something, and wait until the log says @text once more."""
        before = self.count(text)
        act()
        return wait_for(lambda: self.count(text) > before, seconds)

    def ready(self) -> bool:
        """The window is drawn and has the keyboard (give it that first)."""
        return self.wait("window size remembered", 20) and self.wait("window has the keyboard")

    def input_done(self) -> bool:
        """Every key and click until now has been dealt with, and the terminal
        has the keyboard: the palette opens and closes again."""
        return self.then("palette ready", lambda: xdo("key", "ctrl+shift+p")) \
            and self.then("dialog closed", lambda: xdo("key", "Escape"))
