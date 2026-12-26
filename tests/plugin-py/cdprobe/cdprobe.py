# SPDX-License-Identifier: GPL-3.0-or-later
"""For tests/quiet_cd.py: has the user's shell go to folders, and looks at
what that leaves on the screen."""

import os
import time

import gi

gi.require_version("Flickterm", "1")
from gi.repository import Flickterm, GLib, GObject  # noqa: E402

SHELL = os.environ.get("FLICKTERM_TEST_SHELL")
IN_PLACE = SHELL != "bash"   # bash draws its prompt on a new line
UNBIND = {
    "bash": "bind -r '\\e[63742u'",
    "zsh": "bindkey -r '^[[63742u'",
    "fish": "bind -e \\e\\[63742u",
}


def say(text):
    print(f"probe {text}", flush=True)


class CdProbeAddin(GObject.Object, Flickterm.WindowAddin):
    def do_load(self, window):
        self.window = window
        self.steps = self.run()
        self.condition = next(self.steps)
        self.deadline = time.monotonic() + 20
        GLib.timeout_add(20, self.tick)

    def tick(self):
        name, met = self.condition
        try:
            ok = bool(met())
            if not ok and time.monotonic() < self.deadline:
                return GLib.SOURCE_CONTINUE
            say(f"{'ok' if ok else 'FAIL'}: {name}")
            if not ok:
                say(f"the screen: {self.lines()!r}")
            self.condition = next(self.steps)
        except StopIteration:
            say("done")
            return GLib.SOURCE_REMOVE
        except Exception as error:   # a failed step can leave nothing to go on with
            say(f"FAIL: after {name}: {error!r}")
            say("done")
            return GLib.SOURCE_REMOVE
        self.deadline = time.monotonic() + 10
        return GLib.SOURCE_CONTINUE

    def lines(self):
        text = Flickterm.terminal_get_text(self.terminal) or ""
        return [line.rstrip() for line in text.splitlines() if line.strip()]

    def run(self):
        home = GLib.get_home_dir()
        there, other = os.path.join(home, "there"), os.path.join(home, "other")
        yield "the window has a terminal", lambda: Flickterm.window_get_active_terminal(self.window) is not None
        self.terminal = terminal = Flickterm.window_get_active_terminal(self.window)
        lines = self.lines
        where = lambda: Flickterm.terminal_get_directory(terminal)   # noqa: E731

        def went():
            try:
                with open(os.path.join(home, "went")) as handle:
                    return handle.read().split()
            except OSError:
                return []
        yield "the shell is at its prompt", lambda: lines() == ["~>"] and where() == home

        yield "it is told to go to a folder", lambda: Flickterm.terminal_change_directory(terminal, there)
        yield "it is there, and the prompt says so", lambda: where() == there and lines()[-1:] == ["~/there>"]
        yield "with no command on the screen", lambda: lines() == (["~/there>"] if IN_PLACE else ["~>", "~/there>"])

        yield "the user's own cd took it there", lambda: went() == [there]

        Flickterm.terminal_send_text(terminal, "touch kept")
        yield "(something is typed)", lambda: lines()[-1:] == ["~/there> touch kept"]
        yield "(told to go to another)", lambda: Flickterm.terminal_change_directory(terminal, other)
        yield "what was typed stays, in the other folder", lambda: where() == other \
            and lines()[-1:] == ["~/other> touch kept"]
        yield "still with no command", lambda: not any("cd" in line for line in lines())
        Flickterm.terminal_send_input(terminal, GLib.Bytes.new(b"\r"))
        yield "and runs there", lambda: os.path.exists(os.path.join(other, "kept"))

        # A shell that lost the key: the command is typed, as for other shells.
        Flickterm.terminal_run_command(terminal, UNBIND[SHELL])
        yield "(the key is taken away)", lambda: len(lines()) >= 2 and lines()[-1] == "~/other>" \
            and lines()[-2].endswith(UNBIND[SHELL])
        yield "(told to go to the first folder)", lambda: Flickterm.terminal_change_directory(terminal, there)
        yield "the command is typed where the key is not read", lambda: where() == there \
            and lines()[-1] == "~/there>" and lines()[-2].startswith("~/other>") and "cd " in lines()[-2]
        yield "over what the key left", lambda: not any("63742" in line for line in lines()[-2:])
        yield "(told to go back)", lambda: Flickterm.terminal_change_directory(terminal, other)
        yield "and typed from then on", lambda: where() == other and lines()[-1] == "~/other>" \
            and lines()[-2].startswith("~/there>") and "cd " in lines()[-2]
