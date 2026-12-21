#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""How the integration scripts leave bash once it has started: the user's
own history file, and none of POSIX mode. No window: bash runs on a pseudo
terminal, started as src/flick-shell-integration.c starts it, in a
throwaway home.

    shell_startup.py path/to/data/shell-integration
"""
from __future__ import annotations

import os
import shutil
import subprocess
import sys
import tempfile

failures = []


def check(name: str, ok: bool, detail: object = "") -> None:
    print(f"{'ok  ' if ok else 'FAIL'} {name}{'' if ok else f': {detail!r}'}", flush=True)
    if not ok:
        failures.append(name)


def run(argv: list[str], env: dict[str, str], home: str, lines: list[str]) -> str:
    """Type @lines at the shell; what they appended to $HOME/out."""
    import pty
    out = os.path.join(home, "out")
    if os.path.exists(out):
        os.unlink(out)
    base = {k: v for k, v in os.environ.items()
            if k not in ("ENV", "BASH_ENV", "HISTFILE", "ZDOTDIR", "PROMPT_COMMAND")}
    master, slave = pty.openpty()
    shell = subprocess.Popen(argv, env=dict(base, HOME=home, TERM="xterm-256color", **env), cwd=home,
                             stdin=slave, stdout=slave, stderr=slave, start_new_session=True)
    os.close(slave)
    os.write(master, "".join(line + "\n" for line in [*lines, "exit"]).encode())
    try:
        while os.read(master, 4096):   # drain, or the shell blocks
            pass
    except OSError:
        pass   # EIO: the shell is gone
    shell.wait(20)
    os.close(master)
    return open(out).read() if os.path.exists(out) else ""


def main() -> int:
    if sys.platform == "win32":
        print("skipped: no pseudo terminals")
        return 77
    scripts = os.path.abspath(sys.argv[1])
    bash = shutil.which("bash")
    if bash is None or (sys.platform == "darwin" and bash == "/bin/bash"):   # Apple's has no $ENV start-up
        print("skipped: no suitable bash")
        return 77

    home = tempfile.mkdtemp(prefix="flickterm-startup-")
    inject = {"ENV": f"{scripts}/bash/flickterm.bash", "FLICKTERM_BASH_INJECT": "1"}
    history = os.path.join(home, ".bash_history")
    with open(history, "w") as handle:
        handle.write("echo from-before\n")
    with open(os.path.join(home, ".bashrc"), "w") as handle:
        handle.write("echo bashrc >> ~/out\n")

    out = run([bash, "--posix"], inject, home,
              ["history >> ~/out", "shopt inherit_errexit >> ~/out", "shopt -o posix >> ~/out"])
    check("bash: reads .bashrc once", out.count("bashrc\n") == 1, out)
    check("bash: earlier history is there", "from-before" in out, out)
    check("bash: new commands go to the usual history file", "shopt inherit_errexit" in open(history).read())
    check("bash: no other history file", not os.path.exists(os.path.join(home, ".sh_history")))
    check("bash: POSIX mode and its options are off",
          [line.split()[-1] for line in out.splitlines() if line.startswith(("inherit_errexit", "posix"))]
          == ["off", "off"], out)

    with open(os.path.join(home, ".bashrc"), "w") as handle:
        handle.write("HISTFILE=~/mine\n")
    run([bash, "--posix"], inject, home, ["echo in-mine"])
    check("bash: a history file set in .bashrc is kept",
          os.path.exists(f"{home}/mine") and "in-mine" in open(f"{home}/mine").read())
    shutil.rmtree(home)
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
