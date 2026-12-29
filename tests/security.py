#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""What a hostile program can print, and what must not come of it. On an X
display of its own, in a session with nothing of the user's.

    security.py PART path/to/flickterm path/to/compiled/schemas

links: addresses that run something, lie about where they lead, or belong to
another machine or an unknown app. output: titles and notifications with
markup, and floods of them, while the window goes on answering.
What the widget itself protects against is tested in gtkghostty.
"""
from __future__ import annotations

import os
import shutil
import subprocess
import sys

sys.dont_write_bytecode = True
from private_session import private_session   # noqa: E402
from throwaway import throwaway_folder   # noqa: E402
from waiting import Log, happens, xdo   # noqa: E402

# Shows the files it is told of, one after another, on a line each from the test.
PROGRAM = r"""
import os, sys, time, tty
tty.setraw(0)
print(os.get_terminal_size(0).columns, file=open(os.path.join(sys.argv[1], "size"), "w"), flush=True)
while True:
    name = b""
    while not name.endswith(b"\r"):
        name += os.read(0, 1)
    while name.startswith(b"w") and not os.path.exists(os.path.join(sys.argv[1], "go")):
        time.sleep(0.02)
    name = name.strip(b"w")
    data = open(os.path.join(sys.argv[1], "page" + name.decode().strip()), "rb").read()
    while data:
        data = data[os.write(1, data):]
"""


class Test:
    def __init__(self, flickterm: str, schemas: str) -> None:
        self.home = throwaway_folder(prefix="flickterm-security-")
        self.env, session, self.opened = private_session(self.home, schemas)
        self.env["FLICKTERM_NOTIFY_LOG"] = "1"
        self.log_path, self.failures, self.pages = os.path.join(self.home, "log"), [], 0
        self.says = Log(self.log_path)
        self.command = [*session, os.path.abspath(flickterm),
                        f"--gapplication-app-id=io.github.mfat.flickterm.Security{os.getpid()}"]

    def __enter__(self) -> "Test":
        self.start("-e", sys.executable, "-c", PROGRAM, self.home)
        return self

    def start(self, *arguments: str) -> None:
        open(self.log_path, "a").close()
        keyboards, sizes = map(self.says.count, ("window has the keyboard", "window size remembered"))
        with open(self.log_path, "a") as out:
            self.proc = subprocess.Popen([*self.command, *arguments], env=self.env, cwd=self.home, stdout=out,
                                         stderr=subprocess.STDOUT)
        self.window = xdo("search", "--sync", "--onlyvisible", "--class", "flickterm").split()[0]
        xdo("windowfocus", "--sync", self.window)
        self.check("the window is ready", happens(lambda: self.says.count("window has the keyboard") > keyboards
                                                  and self.says.count("window size remembered") > sizes, 20))
        shape = dict(line.split("=") for line in xdo("getwindowgeometry", "--shell", self.window).split())
        self.x, self.y = int(shape["X"]), int(shape["Y"])

    def stop(self) -> None:
        for child in subprocess.run(["pgrep", "-P", str(self.proc.pid)], capture_output=True, text=True).stdout.split():
            subprocess.run(["pkill", "-P", child])
        subprocess.run(["pkill", "-P", str(self.proc.pid)])
        try:
            self.proc.wait(10)
        except subprocess.TimeoutExpired:
            self.proc.kill()

    def __exit__(self, *_) -> None:
        self.check("flickterm still runs", self.proc.poll() is None)
        self.check("no critical warnings", "CRITICAL" not in self.says.read())
        self.stop()
        if self.failures:
            print(self.says.read()[-8000:])

    def check(self, name: str, ok: bool) -> None:
        print(f"{'ok  ' if ok else 'FAIL'} {name}", flush=True)
        if not ok:
            self.failures.append(name)

    def print(self, text: str | bytes, wait="") -> None:
        """The program prints this ("w": once there is a file "go")."""
        self.pages += 1
        with open(os.path.join(self.home, f"page{self.pages}"), "wb") as page:
            page.write(text if isinstance(text, bytes) else text.encode())
        xdo("type", f"{wait}{self.pages}")
        xdo("key", "Return")

    def show(self, text: str | bytes, seconds=10.0) -> bool:
        """The same on a clear screen; whether it was seen to its end."""
        end = f"shown {self.pages + 1}"
        text = text if isinstance(text, bytes) else text.encode()
        self.print(b"\x1b[H\x1b[2J" + text + f"\x1b\\\x1b]2;{end}\x07".encode())
        return happens(lambda: xdo("getwindowname", self.window) == end, seconds)

    def point(self, row: int) -> None:
        xdo("mousemove", str(self.x + 40), str(self.y + 102 + 20 * row))

    def opens(self) -> list[str]:
        return open(self.opened).read().split()

    def ctrl_click(self, row: int) -> None:
        self.point(row)
        xdo("keydown", "ctrl", "click", "1", "keyup", "ctrl")

    def settled(self) -> None:
        xdo("windowfocus", "--sync", self.window)
        self.check("the window goes on taking keys", self.says.takes_input())


def hidden(uri: str, text: str = "https://example.com/") -> str:
    return f"\x1b]8;;{uri}\x1b\\{text}\x1b]8;;\x1b\\"


def links(test: Test) -> None:
    folder = os.path.join(test.home, "files")
    os.makedirs(folder)
    ran = os.path.join(test.home, "ran")
    for name, mode in (("notes.txt", 0o644), ("tool", 0o755), ("app.desktop", 0o644)):
        with open(os.path.join(folder, name), "w") as f:
            f.write(f"#!/bin/sh\ntouch {ran}\n")
        os.chmod(os.path.join(folder, name), mode)
    os.symlink("tool", os.path.join(folder, "photo.jpg"))
    says, log = test.says, test.says.read

    # What only shows its folder, each way it can be written.
    dangerous = [f"file://{folder}/tool", hidden(f"file://{folder}/tool"), hidden(f"file://{folder}/app.desktop"),
                 hidden(f"file://{folder}/photo.jpg"), hidden(f"file://localhost{folder}/%74ool")]
    test.check("links to files that can run are shown", test.show("\r\n\r\n".join(dangerous)))
    for n, name in enumerate(("tool", "tool", "app.desktop", "photo.jpg", "tool")):
        seen = log().count(f"file shown: {folder}/{name}\n")
        test.ctrl_click(2 * n)
        test.check(f"link {n + 1}, to {name}, shows it in its folder",
                   happens(lambda: log().count(f"file shown: {folder}/{name}\n") == seen + 1))
        test.settled()
    test.check("nothing ran, and nothing was opened", not os.path.exists(ran) and not test.opens())

    test.check("the program shows a link", test.show(hidden(f"file://{folder}/notes.txt")))
    test.ctrl_click(0)
    test.check("a hidden link to an ordinary file opens it", happens(lambda: test.opens() and
                                                                     test.opens()[-1].endswith("/files/notes.txt")))
    test.settled()

    # No links at all: the click only selects.
    before = test.opens(), log().count("file shown"), log().count("link: asking")
    refused = [hidden(f"file://other.example{folder}/notes.txt"), hidden(f"file:///{folder}/notes.txt"),
               hidden("ssh://-oProxyCommand=touch%20x/"), hidden("notes.txt"), hidden("https://" + "a" * 9000, "too long"),
               hidden("https://example.com/\u202egpj.exe", "turned around"), hidden("https://a b.example/", "with a blank")]
    test.check("addresses to refuse are shown", test.show("\r\n\r\n".join(refused)))
    for n in range(len(refused)):
        test.ctrl_click(2 * n)
    test.settled()
    test.check("none of them is opened, nor asked about",
               before == (test.opens(), log().count("file shown"), log().count("link: asking")))

    # An address over three rows is opened whole, from each of them, and so is a file's name.
    deep = os.path.join(folder, "d" * 60, "e" * 60)
    os.makedirs(deep)
    with open(os.path.join(deep, "long.txt"), "w") as f:
        f.write("text\n")
    columns = int(open(os.path.join(test.home, "size")).read())
    long = "https://example.com/" + "/".join(f"part{n}" for n in range(200))[:columns * 3 - 40]
    test.check("a long address is shown", test.show(long + "\r\n\r\n" + f"{deep}/long.txt"))
    for row in range(3):
        count = len(test.opens())
        test.ctrl_click(row)
        test.check(f"row {row + 1} of a wrapped address opens all of it",
                   happens(lambda: test.opens()[count:] == [long]))
        test.settled()
    test.point(1)
    xdo("click", "--repeat", "2", "--delay", "60", "1")
    test.check("a double click selects all of it", happens(lambda: subprocess.run(
        ["xclip", "-o", "-selection", "primary"], capture_output=True, text=True, timeout=10).stdout == long))
    test.settled()
    count = len(test.opens())
    test.ctrl_click(5)
    test.check("the second row of a file's name opens the file",
               happens(lambda: len(test.opens()) == count + 1 and test.opens()[-1].endswith("/long.txt")))
    test.settled()

    # Where a link leads can be seen, and an unknown app is asked about.
    test.check("the program shows links that lie", test.show(
        hidden("https://evil.example/login", "https://bank.example/") + "\r\n\r\nhttps://bank.example/\r\n\r\n"
        + hidden("odd:do/something?<b>now</b>")))
    windows = lambda: len(xdo("search", "--onlyvisible", "--maxdepth", "1", "--name", "").split())   # noqa: E731
    test.point(6)
    alone = windows()
    test.point(0)
    test.check("a hidden link says where it leads", says.happens("link leads to: https://evil.example/login\n"))
    test.check("in a tooltip", happens(lambda: windows() == alone + 1))
    test.point(2)
    test.check("which goes with it", happens(lambda: windows() == alone))
    count = len(test.opens())
    test.ctrl_click(4)
    test.check("an unknown app's link asks", says.happens("link: question ready"))
    test.check("Escape cancels", says.follows("link: cancel", lambda: xdo("key", "Escape")))
    test.settled()
    test.check("then it is not opened", len(test.opens()) == count)
    test.ctrl_click(6)   # elsewhere, or the next one would be a double click
    test.check("asked again", says.follows("link: question ready", lambda: test.ctrl_click(4)))
    test.check("Open opens it", says.follows("link: open", lambda: xdo("key", "alt+o"))
               and happens(lambda: test.opens()[count:] == ["odd:do/something?<b>now</b>"]))
    test.settled()

    # The same file, from what looks like a shell on another machine.
    shutil.copy("/bin/sh", os.path.join(test.home, "ssh"))
    test.stop()
    script = os.path.join(test.home, "remote")
    with open(os.path.join(test.home, "remote-page"), "w") as f:
        f.write(hidden(f"file://{folder}/notes.txt") + "\x1b]2;remote\x07")
    with open(script, "w") as f:
        f.write(f"cat {test.home}/remote-page\nread end\n")
    count = len(test.opens())
    test.start("-e", os.path.join(test.home, "ssh"), script)
    test.check("the remote shell is there", happens(lambda: xdo("getwindowname", test.window) == "remote"))
    test.ctrl_click(0)
    test.settled()
    test.check("a file: link over SSH opens nothing here", len(test.opens()) == count)


def output(test: Test) -> None:
    says, log = test.says, test.says.read
    for title in ("<b>bold</b> & <a href='x'>", "turned \u202egpj.exe", "long" * 400):
        says.then("tab tooltip:", lambda: test.print(f"\x1b]2;{title}\x07"))
    test.check("a title's markup is text in the tab's tooltip",
               says.happens("tab tooltip: &lt;b&gt;bold&lt;/b&gt; &amp; &lt;a href=&apos;x&apos;&gt;\n")
               or says.happens("tab tooltip: &lt;b&gt;bold&lt;/b&gt; &amp; &lt;a href=&#39;x&#39;&gt;\n", 0.1))
    test.check("nor does it turn the direction", says.happens("tab tooltip: turned gpj.exe\n"))
    test.check("nor grow without end", max(map(len, log().splitlines())) < 1300)

    # A flood while the user looks at another tab, which is when they are told.
    many = b"".join(b"\x1b]777;notify;<b>n%d</b>;see <a href=\"https://evil.example\">this</a> 1 < 2\x07\x1b]2;t%d\x07"
                    b"\x1b]52;c;%s\x07\x07" % (n, n, b"QUFB" * 200) for n in range(5000))
    memory = lambda: int(next(line for line in open(f"/proc/{pid}/status") if line.startswith("VmRSS")).split()[1])   # noqa: E731
    pid = int(xdo("getwindowpid", test.window))
    before = memory()
    test.check("5000 titles, notifications, copies and bells are dealt with", test.show(many, 60))
    test.settled()
    test.check("shown while looking at it, no notification", "notification:" not in log())
    grown = (memory() - before) // 1024
    test.check(f"without keeping them ({grown} MB more)", grown < 150)

    test.print(many, "w")
    test.check("another tab opens", says.follows("tab tooltip:", lambda: xdo("key", "ctrl+shift+t")))
    test.settled()
    open(os.path.join(test.home, "go"), "w").close()
    test.check("its notifications have no markup", says.happens("notification: <b>n", 20)
               and 'see ‹a href="https://evil.example">this‹/a> 1 < 2' in log())
    test.check("the last one is shown", says.happens("notification: <b>n4999</b>", 30))
    notified = log().count("notification: ")
    test.check(f"but not all 5000 ({notified})", notified < 50)


def main() -> int:
    if not sys.platform.startswith("linux") or not shutil.which("xdotool") or not shutil.which("dbus-run-session") \
            or "DISPLAY" not in os.environ or os.environ.get("WAYLAND_DISPLAY"):
        print("skipped: needs Linux, xdotool, dbus-run-session and an X display of its own")
        return 77
    with Test(sys.argv[2], sys.argv[3]) as test:
        {"links": links, "output": output}[sys.argv[1]](test)
    return 1 if test.failures else 0


if __name__ == "__main__":
    sys.exit(main())
