#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""esctest, a conformance suite for terminals, in a flickterm window: whatever
it passes in a bare libghostty-vt terminal it has to pass here too. What it
fails in both is the library's, and only counted. Throwaway settings.

    esctest.py path/to/flickterm path/to/compiled/schemas path/to/esctest-windowless path/to/esctest-checksums.so

esctest itself comes from scripts/fetch-esctest.sh. ESCTEST_INCLUDE, a regular
expression, runs fewer of its tests.
"""
from __future__ import annotations

import os
import re
import subprocess
import sys

sys.dont_write_bytecode = True
from throwaway import throwaway_folder   # noqa: E402

ESCTEST = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "_deps", "esctest", "esctest")
# With libghostty-vt 1.0.0 it is 395. Far fewer means esctest did not really
# run, and a comparison with it would prove nothing.
AT_LEAST = 380

# In the window: esctest's screen is 80x25, so wait until it is laid out so.
WHEN_LAID_OUT = r"""
import os, sys, time
deadline = time.monotonic() + 20
while tuple(os.get_terminal_size(0)) != (80, 25):
    if time.monotonic() > deadline:
        open(sys.argv[1], "w").write("the window is %dx%d, not 80x25\n" % tuple(os.get_terminal_size(0)))
        sys.exit(3)
    time.sleep(0.02)
os.execv(sys.executable, [sys.executable] + sys.argv[2:])
"""


def arguments(log: str, include: str, timeout: float) -> list[str]:
    return ["esctest.py", "--expected-terminal=xterm", "--xterm-checksum=411", "--xterm-reverse-wrap=411",
            "--no-print-logs", f"--timeout={timeout}", f"--logfile={log}", f"--include={include}"]


def results(log: str) -> tuple[set[str], dict[str, str]]:
    """The names of the tests that passed, and of each that failed its part of the log."""
    try:
        text = open(log, encoding="utf-8", errors="replace").read()
    except FileNotFoundError:
        return set(), {}
    passed, failed = set(), {}
    for part in re.split(r"^Run test: ", text, flags=re.M)[1:]:
        name = part.split("\n", 1)[0].strip()
        if re.search(r"^Passed\.$", part, flags=re.M):
            passed.add(name)
        elif f"*** TEST {name} FAILED:" in part:
            failed[name] = part
    return passed, failed


def main() -> int:
    if not sys.platform.startswith("linux") or "DISPLAY" not in os.environ and "WAYLAND_DISPLAY" not in os.environ:
        print("skipped: needs Linux and a display")
        return 77
    if not os.path.exists(os.path.join(ESCTEST, "esctest.py")):
        print("skipped: esctest is not here, scripts/fetch-esctest.sh gets it")
        return 77
    flickterm, schemas, windowless, checksums = map(os.path.abspath, sys.argv[1:5])
    include = os.environ.get("ESCTEST_INCLUDE", "")
    home = throwaway_folder(prefix="flickterm-esctest-")
    env = dict(os.environ, HOME=home, GSETTINGS_BACKEND="keyfile", GSETTINGS_SCHEMA_DIR=schemas, SHELL="/bin/sh",
               XDG_CONFIG_HOME=os.path.join(home, "config"), XDG_CACHE_HOME=os.path.join(home, "cache"),
               PYTHONDONTWRITEBYTECODE="1", LD_PRELOAD=checksums,
               # Without a graphics card GTK's others first compile for
               # seconds, in which nothing is answered.
               GSK_RENDERER="cairo")
    # In a build with the address sanitizer, which would rather be first.
    env["ASAN_OPTIONS"] = ":".join(filter(None, [env.get("ASAN_OPTIONS"), "verify_asan_link_order=0"]))
    settings = {key: value for key, value in env.items() if key != "LD_PRELOAD"}
    # A small font, as Xvfb's own screen is 640x480: too narrow for 80 columns
    # of the usual one, so the window would lose some again after a moment.
    for key, value in (("default-columns", "80"), ("default-rows", "25"), ("restore-window-size", "false"),
                       ("font", "Monospace 6")):
        subprocess.run(["gsettings", "set", "io.github.mfat.flickterm", key, value], env=settings, check=True)

    # What the library does not answer costs the whole timeout: a short one.
    log = os.path.join(home, "windowless.log")
    subprocess.run([windowless, sys.executable, *arguments(log, include, 0.3)], env=env, cwd=ESCTEST, timeout=200,
                   stdin=subprocess.DEVNULL, check=True)
    expected, not_ours = results(log)
    print(f"     without a window: {len(expected)} pass, {len(not_ours)} fail")
    if not include and len(expected) < AT_LEAST:
        print(f"FAIL esctest ran in the library alone (at least {AT_LEAST} pass)")
        return 1

    # Only those, so everything asked is answered: the timeout can be long.
    log = os.path.join(home, "window.log")
    only = "^(" + "|".join(map(re.escape, sorted(expected))) + ")$"
    app = f"io.github.mfat.flickterm.Esctest{os.getpid()}"
    with open(os.path.join(home, "output"), "w") as output:
        status = subprocess.run([flickterm, f"--gapplication-app-id={app}", "-e", sys.executable, "-c", WHEN_LAID_OUT,
                                 log, *arguments(log, only, 5)],
                                env=env, cwd=ESCTEST, timeout=300, stdout=output, stderr=subprocess.STDOUT).returncode
    passed, failed = results(log)
    missing = sorted(expected - passed)
    print(f"{'FAIL' if missing else 'ok  '} in a window: {len(passed)} of the same {len(expected)} pass")
    for name in missing:
        print(f"\n{failed.get(name, name + ': did not run')}")
    if not passed:
        print(f"flickterm ended with {status}\n" + open(os.path.join(home, "output")).read()[-3000:])
        if os.path.exists(log):
            print(open(log).read()[-1000:])
    return 1 if missing or not expected else 0


if __name__ == "__main__":
    sys.exit(main())
