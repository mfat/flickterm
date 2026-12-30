#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""For CI on Linux: that the whole suite is there and really ran.

    ci_complete.py --before BUILD   every tool the tests use is installed, and
                                    every test below is registered
    ci_complete.py --after BUILD    the last run ran them all; none skipped

A test skips where a tool is missing (exit status 77), and some leave out
the parts that need it: fine on a developer's machine, not here.
"""
from __future__ import annotations

import json
import os
import shutil
import subprocess
import sys

TOOLS = ["bash", "curl", "dbus-run-session", "desktop-file-validate", "appstreamcli", "fish", "gdbus", "gsettings", "import",
         "pgrep", "pkill", "setxkbmap", "ssh", "ssh-keygen", "vim", "xclip", "xdotool", "xprop", "zsh"]
TESTS = {
    "validate-desktop", "validate-schema", "validate-metainfo", "theme", "units", "package-checks", "ci-complete", "waiting",
    "shell-startup", "smoke", "smoke-socket", "layout", "background", "shell-integration", "session", "profiles",
    "shortcuts", "update", "dropdown", "plugins", "plugin-api", "plugin-features",
    "plugin-contract", "plugin-manager", "plugin-catalog",
    "plugin-examples", "catalog", "context-menu", "style-switcher", "images", "keys-and-bell", "scrolling", "selection",
    "preferences", "focus", "palette", "paste", "teardown",
    "program-controls", "plugin-controls", "plugin-errors", "plugin-crash", "path-bar-alone", "path-bar-folders", "quiet-cd", "progress",
    "file-manager", "file-manager-ssh", "ssh-command",
    "plugin-defaults", "folders-menu-copies", "bash-resize", "file-browser", "diagnostics",
    "esctest", "replay-output", "freeze-busy", "security-links", "security-output",
}


def short(name: str) -> str:
    """The test's own name, of "flickterm:gui / paste" or "gui - flickterm:paste"."""
    return name.replace("/", ":").split(":")[-1].strip()


def problems_before(registered: list[str], has_tool) -> list[str]:
    problems = [f"tool not installed: {tool}" for tool in TOOLS if not has_tool(tool)]
    problems += [f"test not registered: {name}" for name in sorted(TESTS - set(registered))]
    problems += [f"test not listed in {os.path.basename(__file__)}: {name}" for name in sorted(set(registered) - TESTS)]
    return problems


def problems_after(results: dict[str, str]) -> list[str]:
    problems = [f"test did not run: {name}" for name in sorted(TESTS - set(results))]
    problems += [f"test {name}: {result}" for name, result in sorted(results.items()) if result != "OK"]
    return problems


def main() -> int:
    if len(sys.argv) != 3 or sys.argv[1] not in ("--before", "--after"):
        print(__doc__)
        return 2
    build = sys.argv[2]
    if sys.argv[1] == "--before":
        listed = json.loads(subprocess.check_output(["meson", "introspect", "--tests", build]))
        problems = problems_before([short(test["name"]) for test in listed], shutil.which)
    else:
        with open(os.path.join(build, "meson-logs", "testlog.json"), encoding="utf-8") as log:
            runs = [json.loads(line) for line in log if line.strip()]
        problems = problems_after({short(run["name"]): run["result"] for run in runs})
    for problem in problems:
        print(f"::error::{problem}")
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
