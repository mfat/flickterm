#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""The Path Bar plugin, used from inside flickterm (plugin-py/pathprobe says
what it tries), with the Folders plugin or alone. Throwaway settings and home.

    path_bar.py path/to/flickterm path/to/compiled/schemas path/to/source alone|folders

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
    source = os.path.abspath(sys.argv[3])
    others = ["folders"] if sys.argv[4] == "folders" else []
    driver = Driver(f"path-bar-{sys.argv[4]}", sys.argv[1], sys.argv[2], ["pathbar", *others, "pathprobe"],
                    GTK_IM_MODULE="gtk-im-context-simple")
    driver.env["HOME"] = driver.home
    for name in ["pathbar", *others]:
        driver.add_plugin(os.path.join(source, "plugins", name))
    driver.add_plugin(os.path.join(source, "tests", "plugin-py", "pathprobe"))
    with driver as d:
        d.focus()
        d.probe()
        d.check("no errors", "Traceback" not in d.log())
        d.gsettings("set", "enabled-plugins", "[]")
        d.check("it can be turned off", d.wait_for("plugin pathbar: unloaded from a window"))
        d.check("without errors", "Traceback" not in d.log())
    return 1 if driver.failures else 0


if __name__ == "__main__":
    sys.exit(main())
