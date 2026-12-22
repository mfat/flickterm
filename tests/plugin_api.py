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
import time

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
        d.check("turning a plugin off unloads it", d.wait_for("probe unload 1"))
        time.sleep(0.5)
        d.check("each window's addin once", all(d.log().count(f"probe unload {n}\n") <= 1 for n in range(1, 9)))
        if module == "features":
            d.check("the application's last", d.wait_for("probe app unload, 0 windows left"))
            d.check("what it had added is gone", "probe left behind: []" in d.log())
        d.gsettings("set", "enabled-plugins", f"['{module}']")
        d.check("and on again", d.wait_for(lambda: d.log().count(f"plugin {module}: loaded in a window")
                                           > d.log().count("probe load ") - 1 >= 1))
        d.gsettings("set", "enabled-plugins", "[]")
        time.sleep(1)
        d.check("flickterm is still running", d.proc.poll() is None and "Traceback" not in d.log())
    return 1 if driver.failures else 0


def keys(d: Driver) -> None:
    d.focus()
    d.xdo("key", "ctrl+alt+j")
    d.check("a plugin's keys work", d.wait_for("probe hello 2"))
    tabs = d.log().count("probe terminal added")
    d.xdo("key", "ctrl+shift+t")
    d.check("keys that are taken stay with Flickterm",
            d.wait_for(lambda: d.log().count("probe terminal added") == tabs + 1) and "probe greedy" not in d.log())
    d.gsettings("set", "shortcuts", "{'win.plugin.features.greedy': '<Control><Alt>k'}")
    time.sleep(0.3)
    d.xdo("key", "ctrl+alt+k")
    d.check("the user can give it others", d.wait_for("probe greedy"))
    d.xdo("key", "ctrl+shift+p")
    time.sleep(0.6)
    d.xdo("type", "--delay", "15", "say hello")
    time.sleep(0.3)
    d.xdo("key", "Return")
    d.check("it is in the command palette", d.wait_for("probe hello 3"))
    # Now the entry in its panel has the focus, with a shortcut of its own.
    time.sleep(0.5)
    d.xdo("key", "ctrl+alt+i")
    d.check("a panel can take the focus", d.wait_for("probe entry focused"))
    d.xdo("key", "ctrl+shift+e")
    d.check("and its widget's own keys come first", d.wait_for("probe entry key"))
    time.sleep(0.3)
    d.check("not Flickterm's", d.log().count("probe terminal added") == tabs + 1)
    d.xdo("key", "ctrl+alt+j")
    d.check("other keys still reach Flickterm", d.wait_for("probe hello 4"))
    # Background mode keeps a window ready: loaded, not listed.
    loads = d.log().count("probe load ")
    d.gsettings("set", "run-in-background", "true")
    d.check("a window kept ready has its addin", d.wait_for(lambda: d.log().count("probe load ") == loads + 1))
    time.sleep(0.5)
    d.xdo("key", "ctrl+alt+j")
    d.check("but is not listed", d.wait_for("probe hello 5") and d.wait_for(f"probe {loads + 1} addins so far, 1 windows"))
    unloads = d.log().count("probe unload ")
    d.gsettings("set", "run-in-background", "false")
    d.check("and goes with it", d.wait_for(lambda: d.log().count("probe unload ") == unloads + 1))


if __name__ == "__main__":
    sys.exit(main())
