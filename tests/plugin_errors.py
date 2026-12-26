#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""An error in a Python plugin's code: flickterm says which plugin it was, once,
with a button that turns it off, and goes on (plugin-py/errorprobe says what it
tries, plugin-py/faulty fails). Throwaway settings and home.

    plugin_errors.py path/to/flickterm path/to/compiled/schemas path/to/source

Linux, on a display of its own: run it through tests/run-headless.sh.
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
    driver = Driver("plugin-errors", sys.argv[1], sys.argv[2], ["faulty", "errorprobe"])
    # The log is in the home, for the probe. Python's path is flickterm's alone to add to.
    driver.env.update(HOME=driver.home, PYTHONPATH="/the/users/own")
    for name in ("faulty", "errorprobe"):
        driver.add_plugin(os.path.join(source, "tests", "plugin-py", name))
    with driver as d:
        d.focus()
        d.probe()
        d.check("the probe itself had no error", "errorprobe.py" not in d.log())
    return 1 if driver.failures else 0


if __name__ == "__main__":
    sys.exit(main())
