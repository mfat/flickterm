#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""The terminal's context menu and links, on an X display of its own (mouse
and keys from xdotool), with throwaway settings: a right click opens the
menu, with the link items over a URL; a program that asked for the mouse
gets the click instead, unless Shift is held; Ctrl+click opens a link (with
a stand-in handler, so no browser starts); Clear erases the screen. A click
away closes the menu, and the main menu, also after a submenu was open.

    context_menu.py path/to/flickterm path/to/compiled/schemas
"""
from __future__ import annotations

import os
import shutil
import subprocess
import sys

sys.dont_write_bytecode = True
from throwaway import throwaway_folder   # noqa: E402
from waiting import Log, wait_for, xdo   # noqa: E402

URL = "https://github.com/mfat/flickterm"


def windows() -> list[str]:
    """What is on the display: flickterm's window, its menus and submenus."""
    return xdo("search", "--onlyvisible", "--maxdepth", "1", "--name", "").split()


def geometry_of(window: str) -> dict[str, int]:
    lines = xdo("getwindowgeometry", "--shell", window).splitlines()
    return {name: int(value) for name, value in (line.split("=") for line in lines)}


def closes_after_submenu(open_menu, away: tuple[int, int]) -> str:
    """Open a menu, a submenu of it, leave that for another item, and click
    away. Returns what went wrong, if anything."""
    before = windows()
    open_menu()
    if not wait_for(lambda: len(windows()) == len(before) + 1):
        return "the menu did not open"
    menu = next(w for w in windows() if w not in before)
    area = geometry_of(menu)
    x = area["X"] + area["WIDTH"] // 2
    # Down the menu, to the first item with a submenu.
    for y in range(area["Y"] + 20, area["Y"] + area["HEIGHT"] - 10, 12):
        xdo("mousemove", str(x), str(y))
        if wait_for(lambda: len(windows()) == len(before) + 2, 0.4):
            break
    else:
        return "no submenu opened"
    # Back up, item by item, until the submenu is gone.
    for y in range(y, area["Y"] + 20, -12):
        xdo("mousemove", str(x), str(y))
        if wait_for(lambda: len(windows()) == len(before) + 1, 0.4):
            break
    else:
        return "the submenu did not close"
    xdo("mousemove", *map(str, away))
    xdo("click", "1")
    return "" if wait_for(lambda: windows() == before, 5) else "the menu stayed open"


def main() -> int:
    if not sys.platform.startswith("linux") or shutil.which("xdotool") is None or os.environ.get("WAYLAND_DISPLAY") \
            or "DISPLAY" not in os.environ or shutil.which("dbus-run-session") is None:
        print("skipped: needs Linux, xdotool, dbus-run-session and an X display of its own")
        return 77
    flickterm, schemas = os.path.abspath(sys.argv[1]), sys.argv[2]
    home = throwaway_folder(prefix="flickterm-menu-")
    # The only https handler flickterm can find: writes the URL to a file.
    opened = os.path.join(home, "opened")
    apps = os.path.join(home, "share", "applications")
    os.makedirs(apps)
    fake = os.path.join(home, "fake-browser")
    with open(fake, "w") as f:
        f.write(f'#!/bin/sh\necho "$1" > {opened}\n')
    os.chmod(fake, 0o755)
    with open(os.path.join(apps, "fake-browser.desktop"), "w") as f:
        f.write("[Desktop Entry]\nType=Application\nName=Fake Browser\n"
                f"Exec={fake} %u\nMimeType=x-scheme-handler/https;inode/directory;text/plain;application/octet-stream;\n")
    with open(os.path.join(apps, "mimeapps.list"), "w") as f:
        f.write("[Default Applications]\n"
                + "".join(f"{kind}=fake-browser.desktop\n" for kind in
                          ("x-scheme-handler/https", "inode/directory", "text/plain", "application/octet-stream")))
    # Files the output names, and one that could run.
    os.makedirs(os.path.join(home, "src"))
    for name in ("notes.txt", "tool.sh", "other.txt"):
        with open(os.path.join(home, "src", name), "w") as f:
            f.write("text\n")
    os.chmod(os.path.join(home, "src", "tool.sh"), 0o755)
    env = dict(os.environ, GSETTINGS_BACKEND="keyfile", GSETTINGS_SCHEMA_DIR=schemas, SHELL="/bin/sh",
               XDG_CONFIG_HOME=os.path.join(home, "config"), XDG_CACHE_HOME=os.path.join(home, "cache"),
               XDG_DATA_HOME=os.path.join(home, "share"), XDG_DATA_DIRS=os.path.join(home, "share"),
               G_MESSAGES_DEBUG="flickterm", GTK_USE_PORTAL="0", GDK_DEBUG="no-portals")
    for name in ("BROWSER", "GIO_LAUNCHED_DESKTOP_FILE"):
        env.pop(name, None)
    # A bus that can start nothing: no portal, so no way to the user's browser.
    bus_config = os.path.join(home, "bus.conf")
    with open(bus_config, "w") as f:
        f.write('<!DOCTYPE busconfig PUBLIC "-//freedesktop//DTD D-Bus Bus Configuration 1.0//EN"'
                ' "http://www.freedesktop.org/standards/dbus/1.0/busconfig.dtd">\n'
                f"<busconfig><type>session</type><listen>unix:tmpdir={home}</listen><auth>EXTERNAL</auth>"
                '<policy context="default"><allow send_destination="*" eavesdrop="true"/>'
                '<allow eavesdrop="true"/><allow own="*"/></policy></busconfig>\n')
    log_path = os.path.join(home, "log")
    failures = []

    def check(name: str, ok: bool) -> None:
        print(f"{'ok  ' if ok else 'FAIL'} {name}", flush=True)
        if not ok:
            failures.append(name)

    says = Log(log_path)
    log = says.read

    # Row 1: a URL; then, on a key from the test, a program that wants the mouse.
    script = (f'printf "Docs at {URL}, see there.\\n\\nplain text\\n\\n'
              'src/notes.txt:3: warning\\n\\nsrc/tool.sh\\n\\nsrc/missing.txt\\n"; '
              'read go; printf "\\033[?1000h\\033]2;mouse\\007"; '
              # At last what looks like a shell on another machine.
              f'read go; printf "\\033[?1000l\\033[13;1Hsrc/other.txt\\033]2;elsewhere\\007"; exec {home}/ssh -c "read end"')
    shutil.copy("/bin/sh", os.path.join(home, "ssh"))
    app = f"io.github.mfat.flickterm.Menu{os.getpid()}"
    with open(log_path, "w") as out:
        # A D-Bus session of its own: opening a link must never reach the
        # desktop's portal (and so the user's real browser).
        proc = subprocess.Popen(["dbus-run-session", f"--config-file={bus_config}", "--", flickterm, f"--gapplication-app-id={app}",
                                 "-e", "sh", "-c", script],
                                env=env, cwd=home, stdout=out, stderr=subprocess.STDOUT)
    try:
        window = subprocess.run(["xdotool", "search", "--sync", "--onlyvisible", "--class", "flickterm"],
                                capture_output=True, text=True, timeout=20).stdout.split()[0]
        xdo("windowfocus", "--sync", window)
        geometry = dict(line.split("=") for line in subprocess.run(
            ["xdotool", "getwindowgeometry", "--shell", window], capture_output=True, text=True).stdout.split())
        x0, y0 = int(geometry["X"]), int(geometry["Y"])
        says.ready()
        on_url, on_text = (x0 + 130, y0 + 102), (x0 + 40, y0 + 142)

        xdo("mousemove", *map(str, on_url))
        xdo("click", "3")
        check("a right click on a URL opens the menu with the link",
              wait_for(lambda: f"link {URL}\n" in log()))
        xdo("key", "Escape")
        says.input_done()   # the menu closes before the next click, or the click only closes it
        xdo("mousemove", *map(str, on_text))
        xdo("click", "3")
        check("on plain text, without one", wait_for(lambda: log().count("context menu at") == 2)
              and log().count(f"link {URL}") == 1)
        xdo("key", "Escape")
        says.input_done()   # the menu closes before the next click, or the click only closes it

        def right_click() -> None:
            xdo("mousemove", str(x0 + 300), str(y0 + 142))
            xdo("click", "3")

        def main_menu() -> None:
            xdo("mousemove", str(x0 + int(geometry["WIDTH"]) - 143), str(y0 + 28))   # its button
            xdo("click", "1")

        for name, open_menu in (("terminal's menu", right_click), ("main menu", main_menu)):
            wrong = closes_after_submenu(open_menu, on_text)
            check(f"a click away closes the {name} after a submenu was open{wrong and ': ' + wrong}", not wrong)
            if wrong:
                xdo("key", "Escape")
            says.input_done()
        menus = log().count("context menu at")

        xdo("mousemove", *map(str, on_url))
        xdo("keydown", "ctrl", "click", "1", "keyup", "ctrl")
        check("Ctrl+click opens the link", wait_for(lambda: os.path.exists(opened)
                                                   and open(opened).read().strip() == URL))

        # Files, by the lines after: where the text is, then 40 pixels each.
        def on_line(n: int) -> list[str]:
            return [str(x0 + 60), str(y0 + 102 + n * line)]

        line = (on_text[1] - on_url[1]) // 2
        notes, tool = os.path.join(home, "src", "notes.txt"), os.path.join(home, "src", "tool.sh")
        xdo("mousemove", *on_line(4), "click", "3")
        check("a right click on a file's name opens the menu with it", wait_for(lambda: f"link {notes}\n" in log()))
        xdo("key", "Escape")
        says.input_done()
        os.unlink(opened)
        xdo("mousemove", *on_line(4), "keydown", "ctrl", "click", "1", "keyup", "ctrl")
        check("Ctrl+click opens the file", wait_for(lambda: os.path.exists(opened)
                                                   and open(opened).read().strip().endswith("/src/notes.txt")))
        xdo("windowfocus", "--sync", window)
        xdo("mousemove", *on_line(6), "keydown", "ctrl", "click", "1", "keyup", "ctrl")
        check("but one that can run is only shown", wait_for(lambda: f"file shown: {tool}" in log()))
        xdo("windowfocus", "--sync", window)
        count = log().count("context menu at")
        xdo("mousemove", *on_line(8), "click", "3")
        check("and one that is not there is plain text", wait_for(lambda: log().count("context menu at") == count + 1)
              and "missing.txt" not in log())
        xdo("key", "Escape")
        says.input_done()
        menus = log().count("context menu at")

        # The program asks for mouse reports: the click is its own now.
        xdo("windowfocus", "--sync", window)
        xdo("key", "Return")
        wait_for(lambda: xdo("getwindowname", window) == "mouse")
        xdo("mousemove", *map(str, on_text))
        xdo("click", "3")
        says.input_done()
        check("a program that wants the mouse gets the right click", log().count("context menu at") == menus)
        xdo("keydown", "shift", "click", "3", "keyup", "shift")
        check("Shift+right click still opens the menu", wait_for(lambda: log().count("context menu at") == menus + 1))
        xdo("key", "Escape")
        says.input_done()   # the menu closes before the next click, or the click only closes it

        xdo("key", "Return")
        wait_for(lambda: xdo("getwindowname", window) == "elsewhere")
        menus = log().count("context menu at")
        xdo("mousemove", *on_line(12), "click", "3")
        check("a file's name printed over SSH is plain text", wait_for(lambda: log().count("context menu at") == menus + 1)
              and "other.txt" not in log())
        xdo("key", "Escape")
        says.input_done()

        xdo("key", "ctrl+shift+k")
        check("Ctrl+Shift+K clears the terminal", wait_for(lambda: "terminal cleared" in log()))
        check("no critical warnings", "CRITICAL" not in log())
    finally:
        # Only our own: flickterm and its terminals are dbus-run-session's children.
        for child in subprocess.run(["pgrep", "-P", str(proc.pid)], capture_output=True, text=True).stdout.split():
            subprocess.run(["pkill", "-P", child])
        subprocess.run(["pkill", "-P", str(proc.pid)])
        try:
            proc.wait(10)
        except subprocess.TimeoutExpired:
            proc.kill()
        if failures:
            print(log())
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
