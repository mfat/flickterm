#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""bash with flickterm's shell integration, in a terminal that gets narrower
than the prompt and wide again: the cursor must be after the prompt, and stay
right while typing. This plays the terminal; no display needed.

    bash_resize.py path/to/flickterm.bash
"""
from __future__ import annotations

import fcntl
import os
import pty
import re
import select
import shutil
import signal
import struct
import subprocess
import sys
import termios
import time
from concurrent.futures import ThreadPoolExecutor

sys.dont_write_bytecode = True
from throwaway import throwaway_folder   # noqa: E402

COLOR = r"\[\e[1;32m\]"
PROMPTS = {"plain": r"box:\w\$ ", "colored": COLOR + r"box:\[\e[33m\]\w\[\e[0m\]\$ ",
           "of two lines": r"above\n" + COLOR + r"box:\w\[\e[0m\]\$ "}
WIDTHS = (2, 5, 9, 14, 17, 18, 19, 20, 24)   # around the prompt's 19
PROMPT = len("box:~/a-folder-in$ ")


def column(output: bytes) -> int:
    """Where the cursor is after @output, on a line that does not wrap."""
    output = re.sub(rb"\x1b\][^\x07]*\x07|\x1b\[[0-9;?]*[mKhlnJ]", b"", output)
    x = 0
    for move, char in re.findall(rb"\x1b\[(\d*[CD])|(.)", output, re.S):
        if move:
            x += int(move[:-1] or 1) * (1 if move[-1:] == b"C" else -1)
        else:
            x = 0 if char == b"\r" else x - 1 if char == b"\b" else x + (char >= b" ")
    return x


class Terminal:
    def __init__(self, script: str, home: str, name: str) -> None:
        self.pid, self.fd = pty.fork()
        if self.pid == 0:
            os.chdir(os.path.join(home, "a-folder-in"))
            os.environ.update(HOME=home, TERM="xterm-256color")
            for left in ("PS1", "PROMPT_COMMAND", "ENV", "INPUTRC"):
                os.environ.pop(left, None)
            os.execvp("bash", ["bash", "--rcfile", os.path.join(home, name), "-i"])

    def read(self, quiet: float = 0.25) -> bytes:
        """What it says, until it has been quiet for a moment."""
        output, end = b"", time.monotonic() + 5
        while time.monotonic() < end and select.select([self.fd], [], [], quiet)[0]:
            try:
                got = os.read(self.fd, 65536)
            except OSError:
                break
            output += got
            if b"\x1b[5n" in got:
                os.write(self.fd, b"\x1b[0n")
        return output

    def resize(self, columns: int) -> bytes:
        fcntl.ioctl(self.fd, termios.TIOCSWINSZ, struct.pack("HHHH", 24, columns, 0, 0))
        return self.read()

    def type(self, keys: bytes) -> bytes:
        os.write(self.fd, keys)
        return self.read()

    def close(self) -> None:
        os.kill(self.pid, signal.SIGKILL)
        os.close(self.fd)
        os.waitpid(self.pid, 0)


def check(script: str, home: str, name: str, typed: bytes, width: int) -> list[str]:
    terminal = Terminal(script, home, name)
    try:
        terminal.read(0.6)
        terminal.resize(80)
        terminal.type(typed)
        terminal.resize(width)
        output, wrong = terminal.resize(70), []
        expected = PROMPT + len(typed)
        if column(output) != expected:
            wrong.append(f"after the resize at {column(output)}, not {expected}")
        output += terminal.type(b"XY\x02Z")   # Ctrl+B: one to the left
        if column(output) != expected + 2:
            wrong.append(f"after typing at {column(output)}, not {expected + 2}")
        # A program that reads gets nothing but what is typed.
        terminal.type(b"\x05\x15read -r line\r")
        terminal.resize(width)
        terminal.resize(70)
        if b"<ok>" not in terminal.type(b"ok\r") + terminal.type(b'echo "<$line>"\r'):
            wrong.append("a program that reads got something else")
        return [f"{name}, {typed.decode() or 'nothing'} typed, {width} columns: {what}" for what in wrong]
    finally:
        terminal.close()


def main() -> int:
    if shutil.which("bash") is None:
        return 77
    version = subprocess.run(["bash", "-c", "echo ${BASH_VERSINFO[0]}"], capture_output=True, text=True).stdout
    if int(version) < 5:
        print("skipped: a Mac's own bash, 3.2, draws its prompt in another way")
        return 77
    script, home = os.path.abspath(sys.argv[1]), throwaway_folder(prefix="flickterm-bash-resize-")
    os.mkdir(os.path.join(home, "a-folder-in"))
    for name, prompt in PROMPTS.items():
        with open(os.path.join(home, name), "w") as rc:
            rc.write(f"PS1='{prompt}'\n. '{script}'\n")
    cases = [(script, home, name, typed, width) for name in PROMPTS for typed in (b"", b"ls -l") for width in WIDTHS]
    with ThreadPoolExecutor(8) as pool:
        wrong = [line for lines in pool.map(lambda case: check(*case), cases) for line in lines]
    print("\n".join(wrong) or f"ok   {len(cases)} cases")
    return 1 if wrong else 0


if __name__ == "__main__":
    sys.exit(main())
