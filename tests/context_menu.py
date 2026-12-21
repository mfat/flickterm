#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""The terminal's context menu and links, on an X display of its own (mouse
and keys from xdotool), with throwaway settings: a right click opens the
menu, with the link items over a URL; a program that asked for the mouse
gets the click instead, unless Shift is held; Ctrl+click opens a link (with
a stand-in handler, so no browser starts); Clear erases the screen.

    context_menu.py path/to/flickterm path/to/compiled/schemas
"""
from __future__ import annotations

import os
import shutil
import subprocess
import sys
import tempfile
import time

URL = "https://github.com/mfat/flickterm"


def main() -> int:
    if not sys.platform.startswith("linux") or shutil.which("xdotool") is None or os.environ.get("WAYLAND_DISPLAY") \
            or "DISPLAY" not in os.environ or shutil.which("dbus-run-session") is None:
        print("skipped: needs Linux, xdotool, dbus-run-session and an X display of its own")
        return 77
    flickterm, schemas = os.path.abspath(sys.argv[1]), sys.argv[2]
    home = tempfile.mkdtemp(prefix="flickterm-menu-")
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
                f"Exec={fake} %u\nMimeType=x-scheme-handler/https;\n")
    with open(os.path.join(apps, "mimeapps.list"), "w") as f:
        f.write("[Default Applications]\nx-scheme-handler/https=fake-browser.desktop\n")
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

    def log() -> str:
        with open(log_path, errors="replace") as f:
            return f.read()

    def xdo(*args: str) -> None:
        subprocess.run(["xdotool", *args], check=True)

    def wait_for(predicate, seconds=5.0) -> bool:
        end = time.monotonic() + seconds
        while time.monotonic() < end:
            if predicate():
                return True
            time.sleep(0.1)
        return predicate()

    # Row 1: a URL; then, on a key from the test, a program that wants the mouse.
    script = (f'printf "Docs at {URL}, see there.\\n\\nplain text\\n"; '
              'read go; printf "\\033[?1000h"; sleep 60')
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
        time.sleep(1.5)
        on_url, on_text = (x0 + 130, y0 + 62), (x0 + 40, y0 + 102)

        xdo("mousemove", *map(str, on_url))
        xdo("click", "3")
        check("a right click on a URL opens the menu with the link",
              wait_for(lambda: f"link {URL}\n" in log()))
        xdo("key", "Escape")
        time.sleep(1)   # the menu closes before the next click, or the click only closes it
        xdo("mousemove", *map(str, on_text))
        xdo("click", "3")
        check("on plain text, without one", wait_for(lambda: log().count("context menu at") == 2)
              and log().count(f"link {URL}") == 1)
        xdo("key", "Escape")
        time.sleep(1)   # the menu closes before the next click, or the click only closes it

        xdo("mousemove", *map(str, on_url))
        xdo("keydown", "ctrl", "click", "1", "keyup", "ctrl")
        check("Ctrl+click opens the link", wait_for(lambda: os.path.exists(opened)
                                                   and open(opened).read().strip() == URL))

        # The program asks for mouse reports: the click is its own now.
        xdo("windowfocus", "--sync", window)
        xdo("key", "Return")
        time.sleep(1)
        xdo("mousemove", *map(str, on_text))
        xdo("click", "3")
        time.sleep(1)
        check("a program that wants the mouse gets the right click", log().count("context menu at") == 2)
        xdo("keydown", "shift", "click", "3", "keyup", "shift")
        check("Shift+right click still opens the menu", wait_for(lambda: log().count("context menu at") == 3))
        xdo("key", "Escape")
        time.sleep(1)   # the menu closes before the next click, or the click only closes it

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
