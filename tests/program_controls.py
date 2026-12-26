#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Program actions and a real Vim in a throwaway home."""
import os
import shutil
import subprocess
import sys

sys.dont_write_bytecode = True
from plugin_driver import Driver, can_run  # noqa: E402


def main():
    if not can_run():
        return 77
    source = os.path.abspath(sys.argv[3])
    driver = Driver("program-controls", sys.argv[1], sys.argv[2], ["programs", "vimcontrols"])
    driver.env.update(HOME=driver.home, XDG_RUNTIME_DIR=driver.home)
    for folder in ("plugins/vimcontrols", "tests/plugin-py/programs"):
        driver.add_plugin(os.path.join(source, folder))
    if shutil.which("vim") and "+channel" in subprocess.check_output(["vim", "--version"], text=True):
        driver.env["TEST_VIM"] = "1"
        # From this patch on, Vim can have its settings in ~/.config/vim.
        if subprocess.run(["vim", "-es", "-u", "NONE", "-i", "NONE", "-c",
                           'execute has("patch-9.1.0327") ? "qall!" : "cquit"'], stdin=subprocess.DEVNULL).returncode == 0:
            driver.env["TEST_VIM_XDG"] = "1"
    with driver as d:
        d.focus()
        d.probe()
        d.check("no errors", "Traceback" not in d.log())
    return 1 if driver.failures else 0


if __name__ == "__main__":
    sys.exit(main())
