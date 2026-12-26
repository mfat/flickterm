#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""What a program reports of its progress (OSC 9;4) shows as a bar over the
terminal and on its tab, and goes when it is taken back, when the command
ends or after a while without news; a program chooses the pointer (OSC 22).
plugin-py/progressprobe says what it tries. Throwaway settings and home.

    progress.py path/to/flickterm path/to/compiled/schemas path/to/source

Linux, on a display of its own: run it through tests/run-headless.sh.
"""
from __future__ import annotations

import os
import sys

sys.dont_write_bytecode = True
from plugin_driver import Driver, can_run   # noqa: E402


def run_part(part: str, flickterm: str, schemas: str, source: str, **extra: str) -> list[str]:
    driver = Driver(f"progress-{part}", flickterm, schemas, ["progressprobe"], FLICKTERM_TEST_PART=part, **extra)
    driver.env.update(HOME=driver.home, FLICKTERM_TEST_LOG=driver.log_path)
    driver.add_plugin(os.path.join(source, "tests", "plugin-py", "progressprobe"))
    with driver as d:
        d.focus()
        d.probe()
        d.check("no errors", "Traceback" not in d.log())
    return [f"{part}: {failure}" for failure in driver.failures]


def main() -> int:
    if not can_run():
        return 77
    args = (sys.argv[1], sys.argv[2], os.path.abspath(sys.argv[3]))
    failures = run_part("states", *args)
    failures += run_part("stale", *args, FLICKTERM_PROGRESS_STALE_MS="300")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
