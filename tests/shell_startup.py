#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""How the integration scripts leave a shell once it has started: bash with
the user's own history file and none of POSIX mode, bash and zsh with the
right startup files, as login shells too. No window: the shells run on a pseudo
terminal, started as src/flick-shell-integration.c starts it, in a
throwaway home.

    shell_startup.py path/to/data/shell-integration
"""
from __future__ import annotations

import os
import re
import shutil
import subprocess
import sys

sys.dont_write_bytecode = True
from throwaway import throwaway_folder   # noqa: E402

failures = []


def check(name: str, ok: bool, detail: object = "") -> None:
    print(f"{'ok  ' if ok else 'FAIL'} {name}{'' if ok else f': {detail!r}'}", flush=True)
    if not ok:
        failures.append(name)


shown = b""   # what the last run() printed, marks included


def reported() -> list[str]:
    """The commands and exit statuses the last run() told the terminal (OSC 133)."""
    return [(command or status).decode() for command, status in
            re.findall(rb"\x1b\]133;(?:C;cmdline_url=([^\x07]*)|D;(\d+))\x07", shown)]


def run(argv: list[str], env: dict[str, str], home: str, lines: list[str]) -> str:
    """Type @lines at the shell; what they appended to $HOME/out."""
    global shown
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
    shown = b""
    try:
        while data := os.read(master, 4096):   # drain, or the shell blocks
            shown += data
    except OSError:
        pass   # EIO: the shell is gone
    shell.wait(20)
    os.close(master)
    return open(out).read() if os.path.exists(out) else ""


def startup_files(home: str, *names: str) -> None:
    """Each file says it was read; "out" lists them in order."""
    for name in names:
        with open(os.path.join(home, name), "w") as handle:
            handle.write(f"echo {name} >> ~/out\n")


def check_bash(bash: str, scripts: str, home: str) -> None:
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

    # Lines without a command report none, whatever PROMPT_COMMAND is.
    for name, prompt in (("", ""), (" with PROMPT_COMMAND", "PROMPT_COMMAND='true'\n"),
                         (" with several", "PROMPT_COMMAND=('true' 'false')\n")):
        with open(os.path.join(home, ".bashrc"), "w") as handle:
            handle.write(prompt)
        run([bash, "--posix"], inject, home, ["(exit 3)", "", "  ", "true", ""])
        check(f"bash{name}: an empty line is no command",
              reported() == ["%28exit%203%29", "3", "true", "0", "exit"], reported())

    # A PS0 of the user's stays; $? is the last command's, not the report's.
    with open(os.path.join(home, ".bashrc"), "w") as handle:
        handle.write("PS0='mine '\n")
    out = run([bash, "--posix"], inject, home, ["(exit 4)", "echo status=$? >> ~/out", 'echo "$PS0" >> ~/out'])
    check("bash: the exit status and PS0 are the user's", "status=4\n" in out and "\nmine " in out, out)

    startup_files(home, ".bashrc", ".profile")
    login = [bash, "--posix", "-l"]
    ask = ["shopt login_shell >> ~/out", 'echo "loaded=$__flickterm_loaded" >> ~/out']
    out = run(login, inject, home, ask)
    check("bash login: .profile, and not .bashrc", out.splitlines()[0] == ".profile" and ".bashrc" not in out, out)
    check("bash login: a login shell, with the integration",
          out.split()[-2:] == ["on", "loaded=1"], out)
    startup_files(home, ".bash_login")
    out = run(login, inject, home, ask)
    check("bash login: .bash_login before .profile", out.splitlines()[0] == ".bash_login" and ".profile" not in out, out)
    startup_files(home, ".bash_profile")
    out = run(login, inject, home, ask)
    check("bash login: .bash_profile before both",
          out.splitlines()[0] == ".bash_profile" and ".bash_login" not in out and ".profile\n" not in out.replace(".bash_profile", ""), out)


def check_zsh(zsh: str, scripts: str, home: str) -> None:
    startup_files(home, ".zshenv", ".zprofile", ".zshrc", ".zlogin")
    with open(os.path.join(home, ".zshenv"), "a") as handle:
        handle.write("skip_global_compinit=1\n")   # Ubuntu's may stop to ask
    inject = {"ZDOTDIR": f"{scripts}/zsh", "FLICKTERM_ZDOTDIR": ""}
    ask = ['echo "loaded=$__flickterm_loaded" >> ~/out']
    out = run([zsh], inject, home, ask)
    check("zsh: its startup files", out.split() == [".zshenv", ".zshrc", "loaded=1"], out)
    out = run([zsh, "-l"], inject, home, ask)
    check("zsh login: the login files too",
          out.split() == [".zshenv", ".zprofile", ".zshrc", ".zlogin", "loaded=1"], out)


def main() -> int:
    if sys.platform == "win32":
        print("skipped: no pseudo terminals")
        return 77
    scripts = os.path.abspath(sys.argv[1])
    bash, zsh = shutil.which("bash"), shutil.which("zsh")
    if sys.platform == "darwin" and bash == "/bin/bash":
        bash = None   # Apple's has no $ENV start-up, and is started without the script
    if bash is None and zsh is None:
        print("skipped: no suitable shell")
        return 77
    home = throwaway_folder(prefix="flickterm-startup-")
    if bash is not None:
        check_bash(bash, scripts, home)
    if zsh is not None:
        check_zsh(zsh, scripts, home)
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
