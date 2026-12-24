#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""The theme button, Snippets, Broadcast and Folders, used from inside flickterm
(plugin-py/controls says what it tries). Throwaway settings.

    plugin_controls.py path/to/flickterm path/to/compiled/schemas path/to/source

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
    driver = Driver("plugin-controls", sys.argv[1], sys.argv[2], ["snippets", "broadcast", "folders", "controls"],
                    GTK_IM_MODULE="gtk-im-context-simple")
    for folder in ("plugins/snippets", "plugins/broadcast", "plugins/folders", "tests/plugin-py/controls"):
        driver.add_plugin(os.path.join(source, folder))
    with driver as d:
        d.focus()
        d.probe()
        d.check("no errors", "Traceback" not in d.log())
    return 1 if driver.failures else 0


if __name__ == "__main__":
    sys.exit(main())
