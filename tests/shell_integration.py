#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Shell integration end to end, for each of bash, zsh and fish that is
installed: the user's startup file still runs, commands and their status
come back (OSC 133), a command finishing in a tab you are not looking at
notifies, and a new tab opens where the shell is (OSC 7).

    shell_integration.py path/to/flickterm

Linux, on a display of its own (it types with xdotool): run it through
tests/run-headless.sh. Notifications are logged, not shown, and the home
and cache directories are throwaway ones.
"""
from __future__ import annotations

import os
import shutil
import subprocess
import sys
import tempfile

sys.dont_write_bytecode = True
from throwaway import throwaway_folder   # noqa: E402
from waiting import wait_for   # noqa: E402

STARTUP_FILES = {
    "bash": ".bashrc",
    "zsh": ".zshrc",
    "fish": ".config/fish/config.fish",
}


def children(pid: int) -> list[int]:
    found = []
    for entry in os.listdir("/proc"):
        if entry.isdigit():
            try:
                with open(f"/proc/{entry}/stat") as handle:
                    if int(handle.read().rsplit(")", 1)[1].split()[1]) == pid:
                        found.append(int(entry))
            except OSError:
                pass
    return found


def run_shell(flickterm: str, shell: str, check) -> None:
    name = os.path.basename(shell)
    app = f"io.github.mfat.flickterm.Si{name}{os.getpid()}"
    window = "/" + app.replace(".", "/") + "/window/1"
    home = throwaway_folder(prefix=f"flickterm-si-{name}-")
    rc = os.path.join(home, STARTUP_FILES[name])
    os.makedirs(os.path.dirname(rc), exist_ok=True)
    with open(rc, "w") as handle:
        handle.write(f"touch {home}/rc-ran\n")
    if name == "zsh":
        # Ubuntu's /etc/zsh/zshrc runs compinit, which stops to ask about
        # "insecure directories" where a completion directory is writable
        # by others: on GitHub's runners /usr/local belongs to the runner.
        # Ubuntu's own switch to skip it:
        with open(os.path.join(home, ".zshenv"), "w") as handle:
            handle.write("skip_global_compinit=1\n")
    log = os.path.join(home, "flickterm.log")
    env = dict(os.environ, HOME=home, SHELL=shell, XDG_CACHE_HOME=os.path.join(home, "cache"),
               XDG_CONFIG_HOME=os.path.join(home, ".config"), G_MESSAGES_DEBUG="flickterm",
               FLICKTERM_NOTIFY_LOG="1", FLICKTERM_NOTIFY_AFTER_MS="0", GSETTINGS_BACKEND="memory")
    env.pop("ZDOTDIR", None)

    def logged() -> str:
        with open(log) as handle:
            return handle.read()

    def action(action_name: str, parameter: str = "[]") -> None:
        subprocess.run(["gdbus", "call", "--session", "--dest", app, "--object-path", window,
                        "--method", "org.gtk.Actions.Activate", action_name, parameter, "{}"],
                       capture_output=True, timeout=10)

    def window_title() -> str:
        found = subprocess.run(["xdotool", "search", "--onlyvisible", "--class", "flickterm", "getwindowname"],
                               capture_output=True, text=True)
        return found.stdout.strip()

    def type_line(text: str) -> None:
        subprocess.run(["xdotool", "type", "--delay", "15", text], check=True)
        subprocess.run(["xdotool", "key", "Return"], check=True)

    with open(log, "w") as out:
        flick = subprocess.Popen([flickterm, f"--gapplication-app-id={app}"], env=env, stdout=out, stderr=out,
                                 cwd=home)
    try:
        ok = wait_for(lambda: os.path.exists(os.path.join(home, "rc-ran")))
        if not ok:
            print(f"     {name}: home holds {sorted(os.listdir(home))}; shell: "
                  f"{[open(f'/proc/{p}/cmdline').read().replace(chr(0), ' ') for p in children(flick.pid)]}")
        check(f"{name}: the user's startup file still runs", ok)
        # Type only at the prompt: earlier keys go to the shell's start-up.
        check(f"{name}: the prompt is marked", wait_for(lambda: "shell prompt" in logged(), 20))
        # The throwaway startup files set no title, so bash and zsh show
        # flickterm's own; fish sets one itself.
        titled = lambda directory: (window_title() not in ("", "Flickterm") if name == "fish"
                                    else window_title().endswith(f": {directory}"))
        ok = wait_for(lambda: titled("~"))
        if not ok:
            print(f"     {name}: title: {window_title()!r}")
        check(f"{name}: a new window's title says where the shell is", ok)
        type_line("sleep 0.3; false")
        ok = wait_for(lambda: 'command started: "sleep 0.3; false"' in logged())
        if not ok:
            print(f"     {name}: logged: {[l for l in logged().splitlines() if 'command' in l][-4:]}")
        check(f"{name}: the command line comes back", ok)
        check(f"{name}: and its exit status", wait_for(lambda: "command finished: exit 1" in logged()))

        go, before = os.path.join(home, "go"), len(children(flick.pid))
        type_line(f"cd {tempfile.gettempdir()}; sh -c 'while [ ! -e {go} ]; do sleep 0.1; done'; true")
        wait_for(lambda: 'command started: "cd ' in logged())
        action("new-tab")   # look away: the command finishes in a tab not selected
        wait_for(lambda: len(children(flick.pid)) > before)
        open(go, "w").close()
        check(f"{name}: a command that ends in a tab you are not looking at notifies",
              wait_for(lambda: "notification: Command finished" in logged()))
        action("select-tab", "[<1>]")
        check(f"{name}: the title follows the shell's directory", wait_for(lambda: titled(tempfile.gettempdir())))
        shells = set(children(flick.pid))
        action("select-tab", "[<1>]")   # back to the shell that went to the temporary directory
        action("new-tab")
        new = lambda: [p for p in children(flick.pid) if p not in shells]
        check(f"{name}: a new tab opens where the shell is (OSC 7)",
              wait_for(lambda: any(os.path.realpath(f"/proc/{p}/cwd") == os.path.realpath(tempfile.gettempdir())
                                   for p in new())))
    finally:
        for pid in children(flick.pid):
            try:
                os.kill(pid, 9)
            except OSError:
                pass
        try:
            flick.wait(10)
        except subprocess.TimeoutExpired:
            flick.kill()


def main() -> int:
    if not sys.platform.startswith("linux") or shutil.which("xdotool") is None or "DISPLAY" not in os.environ:
        print("skipped: needs Linux, xdotool and an X display of its own")
        return 77
    if os.environ.get("WAYLAND_DISPLAY"):
        print("skipped: types with xdotool; run through tests/run-headless.sh")
        return 77
    flickterm = os.path.abspath(sys.argv[1])   # the shells start in their own home
    failures = []

    def check(name: str, ok: bool) -> None:
        print(f"{'ok  ' if ok else 'FAIL'} {name}", flush=True)
        if not ok:
            failures.append(name)

    shells = [path for path in (shutil.which(s) for s in STARTUP_FILES) if path]
    if not shells:
        print("skipped: no bash, zsh or fish")
        return 77
    for shell in shells:
        run_shell(flickterm, shell, check)
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
