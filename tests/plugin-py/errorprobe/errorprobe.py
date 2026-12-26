# SPDX-License-Identifier: GPL-3.0-or-later
"""For tests/plugin_errors.py: has the Faulty plugin fail, and looks at what
flickterm says of it and whether it goes on."""

import os
import time

import gi

gi.require_version("Adw", "1")
gi.require_version("Gtk", "4.0")
gi.require_version("Flickterm", "1")
from gi.repository import Adw, Flickterm, Gio, GLib, GObject, Gtk  # noqa: E402

SAID = "Faulty & Sons ran into a problem"
TOLD = "plugin faulty: an error in its code"


def say(text):
    print(f"probe {text}", flush=True)


def walk(widget):
    yield widget
    child = widget.get_first_child()
    while child:
        yield from walk(child)
        child = child.get_next_sibling()


def log():
    with open(os.path.join(GLib.get_home_dir(), "log"), errors="replace") as file:
        return file.read()


def settled():
    """Once all that was queued before this has run."""
    done = []
    GLib.idle_add(lambda: done.append(True) and False, priority=GLib.PRIORITY_LOW)
    return lambda: bool(done)


class ErrorProbeAddin(GObject.Object, Flickterm.WindowAddin):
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
        terminal = lambda: Flickterm.window_get_active_terminal(window)   # noqa: E731
        text = lambda: Flickterm.terminal_get_text(terminal()) or ""   # noqa: E731
        yield "the window is ready", lambda: window.is_active() and terminal() and "$" in text()
        banner = next(w for w in walk(window) if isinstance(w, Adw.Banner))
        button = next(w for w in walk(banner) if isinstance(w, Gtk.Button))
        settings = Gio.Settings.new("io.github.mfat.flickterm")
        on = lambda: window.lookup_action("plugin.faulty.fail") is not None   # noqa: E731
        says = lambda: banner.get_revealed() and banner.get_mapped() and banner.get_title() == SAID \
            and button.get_label() == "Turn Off" and button.get_mapped()   # noqa: E731
        yield "the plugin is on", on
        yield "nothing is said while all is well", lambda: not banner.get_revealed() and TOLD not in log()

        window.activate_action("win.plugin.faulty.fail", None)
        yield "an error is said, with the plugin's name as it is", says
        yield "and is in the log", lambda: log().count(TOLD) == 1 and "faulty on purpose" in log()
        yield "the plugin stays on", on
        Flickterm.terminal_run_command(terminal(), 'echo "goes-$((40 + 2)) path=[$PYTHONPATH]"')
        yield "the terminal goes on", lambda: "goes-42" in text()
        yield "its shell has the user's own settings for Python", lambda: "path=[/the/users/own]" in text()

        window.activate_action("win.plugin.faulty.fail", None)
        yield "(failed again)", lambda: log().count("RuntimeError: faulty on purpose") == 2
        late = settled()
        yield "a second error is not said again", lambda: late() and log().count(TOLD) == 1 and says()

        button.emit("clicked")
        yield "its button turns the plugin off", lambda: not on() and "faulty" not in settings.get_strv("enabled-plugins")
        yield "and what was said goes", lambda: not banner.get_revealed()
        yield "the others stay on", lambda: "errorprobe" in settings.get_strv("enabled-plugins")

        settings.set_strv("enabled-plugins", [*settings.get_strv("enabled-plugins"), "faulty"])
        yield "(on again)", on
        yield "on again, nothing is said", lambda: not banner.get_revealed()
        window.activate_action("win.plugin.faulty.fail-thread", None)
        yield "an error in the background is said too", lambda: says() and log().count(TOLD) == 2
        settings.set_strv("enabled-plugins", [name for name in settings.get_strv("enabled-plugins") if name != "faulty"])
        yield "turned off elsewhere, what was said goes", lambda: not on() and not banner.get_revealed()
        Flickterm.terminal_run_command(terminal(), 'echo "still-$((50 + 5))"')
        yield "the terminal still goes on", lambda: "still-55" in text()
