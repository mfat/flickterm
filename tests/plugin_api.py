#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""The plugin API, used by a plugin from inside flickterm (plugin-py/probe,
plugin-py/features and plugin-c/contract.c say what they try), its keys, and
that everything goes when it is turned off. Throwaway settings.

    plugin_api.py path/to/flickterm path/to/compiled/schemas path/to/plugin MODULE

Linux, on a display of its own (it types with xdotool): run it through
tests/run-headless.sh.
"""
from __future__ import annotations

import os
import sys

sys.dont_write_bytecode = True
from plugin_driver import Driver, can_run   # noqa: E402


def main() -> int:
    if not can_run():
        return 77
    flickterm, schemas, plugin, module = sys.argv[1:5]
    driver = Driver(f"plugin-{module}", flickterm, schemas, [module])
    probe_dir = os.path.join(driver.home, "probe dir")
    os.mkdir(probe_dir)
    driver.env["PROBE_DIR"] = probe_dir
    driver.add_plugin(os.path.abspath(plugin))
    with driver as d:
        d.probe()
        if module == "features":
            keys(d)
        d.gsettings("set", "enabled-plugins", "[]")
        d.check("turning a plugin off unloads it", d.happens("probe unload 1"))
        if module == "features":   # the one with an application addin, which goes last
            d.wait_for(f"plugin {module}: unloaded\n")
        d.check("each window's addin once", all(d.log().count(f"probe unload {n}\n") <= 1 for n in range(1, 9)))
        if module == "features":
            d.check("the application's last", d.happens("probe app unload, 0 windows left"))
            d.check("what it had added is gone", "probe left behind: []" in d.log())
        loads = d.log().count("probe load ")
        d.gsettings("set", "enabled-plugins", f"['{module}']")
        d.check("and on again", d.happens(lambda: d.log().count("probe load ") == loads + 1))
        d.says.then(f"plugin {module}: unloaded from a window\n", lambda: d.gsettings("set", "enabled-plugins", "[]"))
        d.check("flickterm is still running", d.proc.poll() is None and "Traceback" not in d.log())
    return 1 if driver.failures else 0


def keys(d: Driver) -> None:
    d.focus()
    d.xdo("key", "ctrl+alt+j")
    d.check("a plugin's keys work", d.happens("probe hello 2"))
    tabs = d.log().count("probe terminal added")
    d.xdo("key", "ctrl+shift+t")
    d.check("keys that are taken stay with Flickterm",
            d.happens(lambda: d.log().count("probe terminal added") == tabs + 1) and "probe greedy" not in d.log())
    d.says.then("setting changed: shortcuts\n", lambda: d.gsettings(
        "set", "shortcuts", "{'win.plugin.features.greedy': '<Control><Alt>k'}"))
    d.xdo("key", "ctrl+alt+k")
    d.check("the user can give it others", d.happens("probe greedy"))
    d.palette("say hello")
    d.check("it is in the command palette", d.happens("probe hello 3"))
    # Now the entry in its panel has the focus, with a shortcut of its own.
    d.xdo("key", "ctrl+alt+i")
    d.check("a panel can take the focus", d.happens("probe entry focused"))
    d.xdo("key", "ctrl+shift+e")
    d.check("and its widget's own keys come first", d.happens("probe entry key"))
    d.xdo("key", "ctrl+alt+j")
    d.check("other keys still reach Flickterm", d.happens("probe hello 4"))
    d.check("not that one", d.log().count("probe terminal added") == tabs + 1)
    # Background mode keeps a window ready: loaded, not listed.
    loads = d.log().count("probe load ")
    d.gsettings("set", "run-in-background", "true")
    d.check("a window kept ready has its addin", d.happens(lambda: d.log().count("probe load ") == loads + 1))
    d.xdo("key", "ctrl+alt+j")
    d.check("but is not listed", d.happens("probe hello 5") and d.happens(f"probe {loads + 1} addins so far, 1 windows"))
    unloads = d.log().count("probe unload ")
    d.gsettings("set", "run-in-background", "false")
    d.check("and goes with it", d.happens(lambda: d.log().count("probe unload ") == unloads + 1))


if __name__ == "__main__":
    sys.exit(main())
