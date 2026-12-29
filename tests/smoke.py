#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Start flickterm for real and check what a caller sees.

    smoke.py path/to/flickterm

Every case runs under its own application ID, so a flickterm the user has
open is never involved.
"""
from __future__ import annotations

import os
import subprocess
import sys
import threading
import time

sys.dont_write_bytecode = True
from throwaway import throwaway_folder   # noqa: E402

WINDOWS = sys.platform == "win32"
MAC = sys.platform == "darwin"
#: Known gaps: (platform, case) pairs that fail for a known reason. Reported
#: as XFAIL; one that starts passing fails the test, so the list stays true.
KNOWN_GAPS: set[tuple[str, str]] = set()
APP_ID = f"--gapplication-app-id=io.github.mfat.flickterm.Smoke{os.getpid()}"
TIMEOUT = 60


def command(status: int = 0, sleep: int = 0, check_env: bool = False) -> list[str]:
    if WINDOWS:
        # No quotes: how argv becomes a Windows command line is the PTY's business.
        script = f"ping -n {sleep + 1} 127.0.0.1 >NUL & " if sleep else ""
        if check_env:
            script += "(if not %TERM_PROGRAM%==flickterm exit 1) & "
        return ["cmd.exe", "/c", script + f"exit {status}"]
    script = f"sleep {sleep}; " if sleep else ""
    if check_env:
        script += 'test "$TERM_PROGRAM" = flickterm || exit 1; '
        script += 'test -z "$COLUMNS$LINES$TERMCAP" || exit 1; '   # those of the terminal it was started from
    return ["sh", "-c", script + f"exit {status}"]


# Runs until its file appears, then exits with 0. A script in a file: no
# quoting on Windows' command line.
WAIT_FOR = """import os, sys, time
while not os.path.exists(sys.argv[1]):
    time.sleep(0.1)
"""


# Says where it runs, in a file that is complete once it is there.
WHERE = """import os, sys
with open(sys.argv[1] + ".new", "w", encoding="utf-8") as result:
    result.write(os.getcwd())
os.replace(sys.argv[1] + ".new", sys.argv[1])
"""

# Starts a program as Finder and the Dock do: in "/", a child of process 1.
FROM_DOCK = """import os, sys, time
if os.fork():
    os._exit(0)
while os.getppid() != 1:
    time.sleep(0.05)
os.chdir("/")
os.execv(sys.argv[1], sys.argv[1:])
"""


class Watched:
    """A launch whose stderr is read as it comes, to wait for a line of it."""

    def __init__(self, process: subprocess.Popen) -> None:
        self.process, self.text, self.news = process, "", threading.Condition()
        self.reader = threading.Thread(target=self._read, daemon=True)
        self.reader.start()

    def _read(self) -> None:
        for line in self.process.stderr:
            with self.news:
                self.text += line
                self.news.notify_all()

    def wait_for(self, text: str) -> bool:
        with self.news:
            return self.news.wait_for(lambda: text in self.text, TIMEOUT)

    # As expect() uses a Popen.
    def communicate(self, timeout: float) -> tuple[None, str]:
        self.process.wait(timeout)
        self.reader.join(5)
        return None, self.text

    def kill(self) -> None:
        self.process.kill()

    @property
    def returncode(self) -> int | None:
        return self.process.returncode


def launch(flickterm: str, *args: str) -> subprocess.Popen:
    return subprocess.Popen([flickterm, APP_ID, *args], stderr=subprocess.PIPE, text=True)


def hung(process: subprocess.Popen) -> None:
    """End a launch that takes too long, after saying what it is doing (macOS)."""
    if MAC:
        stacks = subprocess.run(["sample", str(process.pid), "1", "-mayDie"], capture_output=True, text=True).stdout
        print(stacks[:20000], flush=True)
    process.kill()


def expect(name: str, process: subprocess.Popen, status: int,
           started: bool | None = None) -> bool:
    """``status`` is the exit status; ``started`` whether this launch must
    (True) or must not (False, handed to a running instance) start an
    instance of its own."""
    try:
        _, stderr = process.communicate(timeout=TIMEOUT)
    except subprocess.TimeoutExpired:
        hung(process.process if isinstance(process, Watched) else process)
        print(process.communicate(timeout=TIMEOUT)[1])
        print(f"FAIL {name}: no exit after {TIMEOUT} s")
        return False
    sys.stderr.write(stderr)
    instances = stderr.count("flickterm: instance started")
    problems = []
    if process.returncode != status:
        problems.append(f"exit status {process.returncode}, expected {status}")
    if started is not None and instances != int(started):
        problems.append("started its own instance instead of using the running one" if instances
                        else "did not start an instance")
    detail = ": " + "; ".join(problems) if problems else ""
    if (sys.platform, name) in KNOWN_GAPS:
        print(f"{'XFAIL' if problems else 'FAIL (known gap now passes: update KNOWN_GAPS)'} {name}{detail}",
              flush=True)
        return bool(problems)
    print(f"{'FAIL' if problems else 'ok  '} {name}{detail}", flush=True)
    return not problems


def starts_in(name: str, folder: str, flickterm: str, *args: str, launched_in: str = "/", dock: bool = False) -> bool:
    """Whether a launch in ``launched_in`` opens its terminal in ``folder``."""
    own = throwaway_folder(prefix="flickterm-smoke-")
    result, script = os.path.join(own, "folder"), os.path.join(own, "where.py")
    with open(script, "w") as handle:
        handle.write(WHERE)
    program = [flickterm, APP_ID, *args, "-e", sys.executable, script, result]
    if dock:
        program = [sys.executable, "-c", FROM_DOCK, *program]
    process = subprocess.Popen(program, cwd=launched_in)
    deadline = time.monotonic() + TIMEOUT
    while not os.path.exists(result) and time.monotonic() < deadline:
        time.sleep(0.1)
    try:
        process.wait(TIMEOUT)
    except subprocess.TimeoutExpired:
        process.kill()
    found = open(result, encoding="utf-8").read() if os.path.exists(result) else "nowhere: it did not run"
    good = os.path.normcase(os.path.realpath(found)) == os.path.normcase(os.path.realpath(folder))
    print(f"{'ok  ' if good else 'FAIL'} {name}{'' if good else f': {found}, expected {folder}'}", flush=True)
    return good


def main() -> int:
    os.environ.update(COLUMNS="11", LINES="7", TERMCAP="x")   # started from a small terminal
    flickterm = os.path.abspath(sys.argv[1])   # some launches are in another folder
    results = []

    # Without the single-instance machinery.
    results.append(expect("new process, environment reaches the program",
                          launch(flickterm, "--new-process", "-e", *command(check_env=True)), 0, True))
    # GTK's list of fonts has it: elsewhere another font is used without a word.
    noting = subprocess.Popen([flickterm, APP_ID, "--new-process", "-e", *command()], stdout=subprocess.PIPE,
                              stderr=subprocess.STDOUT, text=True, errors="replace",
                              env=dict(os.environ, G_MESSAGES_DEBUG="all"))
    try:
        noted = noting.communicate(timeout=TIMEOUT)[0]
    except subprocess.TimeoutExpired:
        hung(noting)
        noted = noting.communicate()[0]
    found = [line for line in noted.splitlines() if "fonts: JetBrains Mono" in line]
    results.append(len(found) == 1 and found[0].endswith("available"))
    print(f"{'ok  ' if results[-1] else 'FAIL'} the font that comes with flickterm is there: {found}", flush=True)
    if not WINDOWS:
        # Read for as long as there was more, this could hang the application.
        left_behind = "trap '' HUP; yes 'left behind and printing' & sleep 0.5; exit 5"
        results.append(expect("the program ends while a job it left behind goes on printing",
                              launch(flickterm, "--new-process", "-e", "sh", "-c", left_behind), 5, True))
    results.append(expect("new process, exit status comes back",
                          launch(flickterm, "--new-process", "-e", *command(3)), 3, True))

    home = os.path.expanduser("~")
    if MAC:
        results.append(starts_in("opened from the Dock, starts in the home folder", home,
                                 flickterm, "--new-process", dock=True))
        results.append(starts_in("started in / from a terminal, stays there", "/",
                                 flickterm, "--new-process"))
    if WINDOWS:
        # As GLib finds it: MSYS2 sets HOME.
        if os.path.isabs(os.environ.get("HOME", "")) and os.path.isdir(os.environ["HOME"]):
            home = os.environ["HOME"]
        beside, elsewhere = os.path.dirname(flickterm), throwaway_folder(prefix="flickterm-smoke-")
        results.append(starts_in("opened from Explorer, starts in the home folder", home,
                                 flickterm, "--new-process", launched_in=beside))
        results.append(starts_in("started by Windows in System32, starts in the home folder", home, flickterm,
                                 "--new-process", launched_in=os.path.join(os.environ["SystemRoot"], "System32")))
        results.append(starts_in("started in another folder, stays there", elsewhere,
                                 flickterm, "--new-process", launched_in=elsewhere))

    # The default: registers as the single instance (D-Bus).
    results.append(expect("single instance, exit status comes back",
                          launch(flickterm, "-e", *command(4)), 4, True))

    # A second launch is handed to the first and still gets its own status.
    # The first keeps running until the second is done, however slow the
    # machine; it takes launches once its instance has started.
    folder = throwaway_folder(prefix="flickterm-smoke-")
    script, done = os.path.join(folder, "wait.py"), os.path.join(folder, "done")
    with open(script, "w") as handle:
        handle.write(WAIT_FOR)
    first = Watched(launch(flickterm, "-e", sys.executable, script, done))
    if not first.wait_for("flickterm: instance started"):
        print("FAIL the first instance did not start")
        results.append(False)
    started = time.monotonic()
    second = launch(flickterm, "-e", *command(5, sleep=1))
    results.append(expect("forwarded launch waits for its command and gets its status", second, 5, False))
    print(f"     (forwarded launch took {time.monotonic() - started:.1f} s; "
          f"first instance still running: {first.process.poll() is None})")
    if MAC:
        results.append(starts_in("opened from the Dock while running, starts in the home folder", home,
                                 flickterm, dock=True))
    if WINDOWS:
        results.append(starts_in("opened from Explorer while running, starts in the home folder", home,
                                 flickterm, launched_in=beside))
    open(done, "w").close()
    results.append(expect("first instance exits with its own command's status", first, 0, True))

    return 0 if all(results) else 1


if __name__ == "__main__":
    sys.exit(main())
