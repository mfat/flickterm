#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""The plugins that are on at the first start. Throwaway settings.

    plugin_defaults.py path/to/flickterm path/to/compiled/schemas path/to/source

Linux, on a display of its own: run it through tests/run-headless.sh.
"""
from __future__ import annotations

import ast
import os
import sys

sys.dont_write_bytecode = True
from plugin_driver import Driver, can_run   # noqa: E402

DEFAULTS = ["snippets", "broadcast", "pathbar", "filemanager"]


def main() -> int:
    if not can_run():
        return 77
    driver = Driver("plugin-defaults", sys.argv[1], sys.argv[2], None,
                    FLICKTERM_PLUGINS_DIR=os.path.join(os.path.abspath(sys.argv[3]), "plugins"),
                    PYTHONDONTWRITEBYTECODE="1")
    driver.env["HOME"] = driver.home
    with driver as d:
        for name in DEFAULTS:
            d.check(f"{name} is on", d.wait_for(f"plugin {name}: loaded in a window"))
        d.check("and nothing else", d.log().count("loaded in a window") == len(DEFAULTS))
        d.check("which is saved", d.wait_for(
            lambda: sorted(ast.literal_eval(d.gsettings("get", "enabled-plugins"))) == sorted(DEFAULTS)))
        d.check("no errors", "Traceback" not in d.log())
    return 1 if driver.failures else 0


if __name__ == "__main__":
    sys.exit(main())
