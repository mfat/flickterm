# SPDX-License-Identifier: GPL-3.0-or-later
"""How the tests wait: for a condition, never for a time. Mostly for what
flickterm says in its log (G_MESSAGES_DEBUG=flickterm).

What the next step needs is waited for with wait_for(), Log.wait() and
Log.then(): they raise TimedOut, which ends the test. What is itself the
result, for a check, is asked with happens(), Log.happens() and
Log.follows(): they say whether it came."""
from __future__ import annotations

import subprocess
import time


class TimedOut(AssertionError):
    """What a test cannot go on without did not happen."""


def happens(predicate, seconds=10.0) -> bool:
    """Whether it comes true in time. For a check: do not ignore the result."""
    deadline = time.monotonic() + seconds
    while time.monotonic() < deadline:
        if predicate():
            return True
        time.sleep(0.05)
    return bool(predicate())


def wait_for(predicate, seconds=10.0) -> None:
    """Until it is true; raises TimedOut if that takes too long."""
    if not happens(predicate, seconds):
        raise TimedOut(f"not within {seconds:g} s")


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

    def happens(self, text: str, seconds=10.0) -> bool:
        """Whether the log says @text, now or in time."""
        return happens(lambda: self.count(text) > 0, seconds)

    def follows(self, text: str, act, seconds=10.0) -> bool:
        """Do something; whether the log then says @text once more."""
        before = self.count(text)
        act()
        return happens(lambda: self.count(text) > before, seconds)

    def wait(self, text: str, seconds=10.0) -> None:
        """Until the log says @text; raises TimedOut."""
        if not self.happens(text, seconds):
            self.missing(text, seconds)

    def then(self, text: str, act, seconds=10.0) -> None:
        """Do something, and wait until the log says @text once more; raises TimedOut."""
        if not self.follows(text, act, seconds):
            self.missing(text, seconds)

    def missing(self, text: str, seconds: float) -> None:
        end = "\n".join(self.read().splitlines()[-30:])
        raise TimedOut(f"the log did not say {text!r} within {seconds:g} s. Its end:\n{end}")

    def ready(self) -> None:
        """The window is drawn and has the keyboard (give it that first)."""
        self.wait("window size remembered", 20)
        self.wait("window has the keyboard")

    def takes_input(self) -> bool:
        """Whether every key and click until now has been dealt with, and the
        terminal has the keyboard: the palette opens and closes again."""
        return self.follows("palette ready", lambda: xdo("key", "ctrl+shift+p")) \
            and self.follows("dialog gone", lambda: xdo("key", "Escape"))

    def input_done(self) -> None:
        """The same, for what cannot go on without; raises TimedOut."""
        self.then("palette ready", lambda: xdo("key", "ctrl+shift+p"))
        self.then("dialog gone", lambda: xdo("key", "Escape"))
