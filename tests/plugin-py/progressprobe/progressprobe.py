# SPDX-License-Identifier: GPL-3.0-or-later
"""For tests/progress.py: a program reports its progress (OSC 9;4) and
chooses the pointer (OSC 22); this looks at the bar, the tab and the pointer."""

import os
import time

import gi

gi.require_version("Adw", "1")
gi.require_version("Gtk", "4.0")
gi.require_version("Flickterm", "1")
from gi.repository import Adw, Flickterm, GLib, GObject, Gtk  # noqa: E402

PART = os.environ.get("FLICKTERM_TEST_PART")


def say(text):
    print(f"probe {text}", flush=True)


def walk(widget):
    yield widget
    child = widget.get_first_child()
    while child:
        yield from walk(child)
        child = child.get_next_sibling()


class ProgressProbeAddin(GObject.Object, Flickterm.WindowAddin):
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

    def run(self):
        window = self.window
        yield "the window has a terminal", lambda: Flickterm.window_get_active_terminal(window) is not None
        terminal = Flickterm.window_get_active_terminal(window)
        yield "the shell is at its prompt", lambda: "$" in (Flickterm.terminal_get_text(terminal) or "")
        bar = next(w for w in walk(window) if isinstance(w, Gtk.ProgressBar) and w.has_css_class("pane-progress"))
        view = next(w for w in walk(window) if isinstance(w, Adw.TabView))
        at_work = lambda: view.get_selected_page().get_loading()   # noqa: E731
        shown = lambda: bar.get_visible() and bar.get_mapped()   # noqa: E731
        pointer = lambda: terminal.get_cursor() and terminal.get_cursor().get_name()   # noqa: E731

        def send(sequence):
            Flickterm.terminal_run_command(terminal, f"printf '\\033]{sequence}\\007'")

        yield "nothing is shown before a program reports", lambda: not bar.get_visible() and not at_work()
        if PART == "stale":
            send("9;4;1;40")
            yield "(a report)", lambda: "progress: state 1, 40%" in LOG()
            yield "one without news goes after a while", lambda: "progress dropped: no news" in LOG() \
                and not bar.get_visible() and not at_work()
            return

        send("9;4;1;40")
        yield "a report shows as a bar, that far", lambda: shown() and abs(bar.get_fraction() - 0.4) < 0.001
        yield "and the tab is at work", at_work
        send("9;4;2;70")
        yield "a failure is marked", lambda: shown() and bar.has_css_class("error") \
            and abs(bar.get_fraction() - 0.7) < 0.001
        yield "and is no work", lambda: not at_work()
        send("9;4;3")
        yield "one that does not say how far still shows", lambda: shown() and not bar.has_css_class("error") \
            and at_work()
        send("9;4;4;20")
        yield "a wait is marked", lambda: shown() and bar.has_css_class("paused") and at_work()
        send("9;4;0")
        yield "taken back, it is gone", lambda: not bar.get_visible() and not at_work()

        send("9;4;1;55")
        yield "(another report)", lambda: shown() and abs(bar.get_fraction() - 0.55) < 0.001
        send("133;D;0")
        yield "it goes when the command ends", lambda: not bar.get_visible() and not at_work() \
            and "progress dropped: the command ended" in LOG()

        yield "the pointer is the text one", lambda: pointer() == "text"
        send("22;pointer")
        yield "a program chooses the pointer", lambda: pointer() == "pointer"
        send("22;text")
        yield "and gives it back", lambda: pointer() == "text"


def LOG():
    with open(os.environ["FLICKTERM_TEST_LOG"], errors="replace") as handle:
        return handle.read()
