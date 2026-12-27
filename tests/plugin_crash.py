#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""A plugin that crashes or freezes flickterm as it is loaded: the next start
leaves the plugins off and says so, until the user turns them on. Throwaway
settings.

    plugin_crash.py path/to/flickterm path/to/compiled/schemas path/to/source

Linux, on a display of its own: run it through tests/run-headless.sh.
"""
from __future__ import annotations

import ast
import os
import subprocess
import sys

sys.dont_write_bytecode = True
from plugin_driver import Driver, can_run   # noqa: E402

OFF = "plugins: not loaded"
LOADED = "loaded in a window"


def main() -> int:
    if not can_run():
        return 77
    source = os.path.abspath(sys.argv[3])
    d = Driver("plugin-crash", sys.argv[1], sys.argv[2], ["crashing"], PYTHONDONTWRITEBYTECODE="1")
    d.add_plugin(os.path.join(source, "tests", "plugin-py", "crashing"))

    def how(what: str) -> None:
        with open(os.path.join(d.plugins, "crashing", "how"), "w") as file:
            file.write(what)

    def ended() -> bool:
        try:
            return d.proc.wait(20) != 0
        except subprocess.TimeoutExpired:
            return False

    def enabled() -> list[str]:
        return ast.literal_eval(d.gsettings("get", "enabled-plugins"))

    def click_turn_on() -> bool:
        """At the right of the banner, which slides in: until it is there, a
        click is on an idle terminal, and once it worked there is no other."""
        window = subprocess.run(["xdotool", "getwindowfocus"], capture_output=True, text=True).stdout.strip()
        shape = subprocess.run(["xdotool", "getwindowgeometry", "--shell", window], capture_output=True, text=True).stdout
        width = int(dict(line.split("=") for line in shape.split())["WIDTH"])
        for _ in range(10):
            d.xdo("mousemove", "--window", window, str(width - 55), "113", "click", "1")
            if d.wait_for("plugins: on again", 1):
                return True
        return False

    how("crash")
    with d:
        d.check("the plugin crashes flickterm", d.wait_for("crashing: crash") or "crashing: crash" in d.log())
        d.check("which ends", ended())
    d.enabled = None   # as they are from here on
    for start in ("the next start", "and the one after"):
        with d:
            d.focus()
            d.check(f"{start} has a window, without plugins", OFF in d.log() and LOADED not in d.log()
                    and d.proc.poll() is None)
            d.check("the setting is as it was", enabled() == ["crashing"])
    with d:
        d.focus()
        d.check("turned on in the window, they are loaded", click_turn_on())
        d.check("and it crashes again", ended() and "crashing: crash" in d.log())

    how("fine")
    with d:
        d.focus()
        d.check("off again at the next start", OFF in d.log() and LOADED not in d.log())
        d.check("once it is repaired, they can be turned on", click_turn_on()
                and d.wait_for("plugin crashing: loaded in a window"))
        d.check("and flickterm goes on", d.wait_for("plugins: settled", 20) and d.proc.poll() is None)

    how("freeze")
    with d:
        d.check("the next start loads them", d.wait_for("crashing: freeze") and OFF not in d.log())
        d.proc.kill()   # as the user would, with a window that does not answer
        d.check("(it is killed)", ended())
    with d:
        d.focus()
        d.check("after a freeze they are off too", OFF in d.log() and LOADED not in d.log())
        how("fine")
        d.preferences()
        d.check("Preferences has the plugin", d.setting("Crashing", "Crashing"))
        d.xdo("key", "space")
        d.check("one turned on there is loaded", d.wait_for("plugin crashing: loaded in a window"))
        d.check("and saved", d.wait_for(lambda: enabled() == ["crashing"]))
        d.check("which is not held against it", d.wait_for("plugins: settled", 20))

    # Closed before that, but as it should be.
    with d:
        d.check("on at the next start", d.wait_for("plugin crashing: loaded in a window") and OFF not in d.log())
        d.focus()
        d.xdo("key", "ctrl+shift+w")
        try:
            d.check("closing its only terminal ends flickterm", d.proc.wait(20) == 0)
        except subprocess.TimeoutExpired:
            d.check("closing its only terminal ends flickterm", False)
    with d:
        d.check("and the next start loads them", d.wait_for("plugin crashing: loaded in a window") and OFF not in d.log())
    return 1 if d.failures else 0


if __name__ == "__main__":
    sys.exit(main())
