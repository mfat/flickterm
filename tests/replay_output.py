#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""No output crashes the terminal: shows the inputs that Ghostty's fuzzing
of its own parser found worth keeping, then selects, resizes, searches and
so on (replay-output.c). ghostty-corpus.tar.xz is test/fuzz-libghostty/corpus
of Ghostty's vt-1.0.0, Copyright (c) 2024 Mitchell Hashimoto, Ghostty
contributors, MIT licence (in the archive).

    replay_output.py path/to/replay-output [PART OF A NAME]
"""
from __future__ import annotations

import os
import subprocess
import sys
import tarfile

sys.dont_write_bytecode = True
from throwaway import throwaway_folder   # noqa: E402

CORPUS = os.path.join(os.path.dirname(os.path.abspath(__file__)), "ghostty-corpus.tar.xz")
AT_ONCE = 4


def main() -> int:
    if not sys.platform.startswith("linux") or "DISPLAY" not in os.environ and "WAYLAND_DISPLAY" not in os.environ:
        print("skipped: needs Linux and a display")
        return 77
    home = throwaway_folder(prefix="flickterm-replay-")
    with tarfile.open(CORPUS) as corpus:
        corpus.extractall(home, filter="data")
    only = sys.argv[2] if len(sys.argv) > 2 else ""
    lines = []
    for folder, _, names in sorted(os.walk(home)):
        if folder == home:   # the licence
            continue
        for name in sorted(names):
            path, how = os.path.join(folder, name), "whole"
            if only not in path:
                continue
            # The first byte is not output: it told Ghostty's fuzzer how to
            # feed the rest, and here it does too.
            kind = os.path.basename(folder).split("-")[0]
            if kind in ("stream", "osc"):
                data = open(path, "rb").read()
                how = "osc" if kind == "osc" else "bytes" if data[:1] and data[0] & 1 else "whole"
                with open(path, "wb") as output:
                    output.write(data[1:])
            lines.append(f"{how} {path}\n")
    if not lines:
        print("FAIL nothing to show")
        return 1
    env = dict(os.environ, HOME=home, XDG_CACHE_HOME=os.path.join(home, "cache"),
               XDG_CONFIG_HOME=os.path.join(home, "config"))
    runs = []
    for part in range(AT_ONCE):
        given, log = os.path.join(home, f"given{part}"), os.path.join(home, f"log{part}")
        with open(given, "w") as file:
            file.writelines(lines[part::AT_ONCE])
        with open(given) as stdin, open(log, "w") as stdout:
            process = subprocess.Popen([sys.argv[1]], stdin=stdin, stdout=stdout, stderr=subprocess.STDOUT, env=env)
        runs.append((process, log, len(lines[part::AT_ONCE])))
    given_lines = {line.strip() for line in lines}
    shown = failures = 0
    for process, log, count in runs:
        status = process.wait()
        printed = open(log, errors="replace").read().splitlines()
        names = [line for line in printed if line in given_lines]
        shown += len(names)
        if status != 0 or len(names) != count:
            failures += 1
            print(f"FAIL ended with {status} at {names[-1] if names else 'the start'}")
            print("\n".join(line for line in printed if line not in given_lines)[-6000:])
    print(f"{'FAIL' if failures else 'ok  '} {shown} of {len(lines)} shown")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
