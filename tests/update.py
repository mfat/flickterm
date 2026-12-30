#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""New versions: a newer one is told of in a bar, asked for once a day; closed,
the bar does not come back for that version; with the setting off nothing is
asked. A server of its own stands in for GitHub.

    update.py path/to/flickterm path/to/compiled/schemas

The part with the mouse needs Linux, xdotool and an X display of its own.
"""
from __future__ import annotations

import http.server
import os
import re
import shutil
import subprocess
import sys
import threading
import time

sys.dont_write_bytecode = True
from throwaway import throwaway_folder   # noqa: E402
from waiting import Log, happens, xdo   # noqa: E402


class GitHub(http.server.BaseHTTPRequestHandler):
    version, asked = "99.0.0", 0

    def do_HEAD(self) -> None:
        GitHub.asked += 1
        self.send_response(302)
        self.send_header("Location", f"https://github.com/mfat/flickterm/releases/tag/v{GitHub.version}")
        self.end_headers()

    def log_message(self, *args) -> None:
        pass


def main() -> int:
    if sys.platform == "linux" and "DISPLAY" not in os.environ:
        print("skipped: needs a display")
        return 77
    if sys.platform != "win32" and not shutil.which("curl"):
        print("skipped: needs curl")
        return 77
    server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), GitHub)
    threading.Thread(target=server.serve_forever, daemon=True).start()
    home = throwaway_folder(prefix="flickterm-update-")
    keyfile = os.path.join(home, "config", "glib-2.0", "settings", "keyfile")
    os.makedirs(os.path.dirname(keyfile))
    env = dict(os.environ, GSETTINGS_BACKEND="keyfile", GSETTINGS_SCHEMA_DIR=os.path.abspath(sys.argv[2]),
               XDG_CONFIG_HOME=os.path.join(home, "config"), G_MESSAGES_DEBUG="flickterm", GDK_DEBUG="no-portals",
               FLICKTERM_UPDATE_URL=f"http://127.0.0.1:{server.server_port}/releases/latest")
    if sys.platform != "win32":
        env["SHELL"] = "/bin/sh"
    failures: list[str] = []
    running: list[subprocess.Popen] = []

    def check(name: str, ok: bool) -> None:
        print(f"{'ok  ' if ok else 'FAIL'} {name}", flush=True)
        if not ok:
            failures.append(name)
            print(says.read())

    def settings(**values: str) -> None:
        with open(keyfile, "w") as file:
            file.write("[io/github/mfat/flickterm]\nenabled-plugins=@as []\n")
            file.writelines(f"{key.replace('_', '-')}={value}\n" for key, value in values.items())

    def saved(key: str) -> str:
        with open(keyfile) as file:
            found = re.search(rf"^{key}=(.*)$", file.read(), re.M)
        return found[1] if found else ""

    def start() -> Log:
        path = os.path.join(home, f"log{len(running)}")
        with open(path, "w") as out:
            running.append(subprocess.Popen([os.path.abspath(sys.argv[1]), "--gapplication-app-id="
                                             f"io.github.mfat.flickterm.Update{os.getpid()}n{len(running)}"],
                                            env=env, cwd=home, stdout=out, stderr=subprocess.STDOUT))
        return Log(path)

    def stop() -> None:
        running[-1].kill()
        running[-1].wait()

    shown = "update: bar shown for 99.0.0"
    try:
        settings()
        says = start()
        check("a newer version is told of", says.happens(shown, 30))
        check("when it was asked is remembered", happens(lambda: abs(int(saved("update-checked") or 0) - time.time()) < 60)
              and happens(lambda: saved("update-found") == "'99.0.0'"))
        stop()

        says = start()
        check("not asked again the same day, but still told of", says.happens(shown, 30) and GitHub.asked == 1)
        mouse = sys.platform == "linux" and shutil.which("xdotool") and not os.environ.get("WAYLAND_DISPLAY")
        if mouse:
            says.ready()
            says.wait("update: close button at")
            place = re.search(r"update: close button at (\d+),(\d+)", says.read())
            window = xdo("search", "--onlyvisible", "--class", "flickterm").split()[-1]
            if "FLICKTERM_TEST_SCREENSHOTS" in os.environ:
                subprocess.run(["import", "-window", "root",
                                os.path.join(os.environ["FLICKTERM_TEST_SCREENSHOTS"], "update.png")])
            xdo("mousemove", "--window", window, *place.groups())
            check("its button closes it", says.follows("update: bar gone", lambda: xdo("click", "1")))
            check("and that is remembered", happens(lambda: saved("update-dismissed") == "'99.0.0'"))
            check("the terminal has the keyboard", says.takes_input())
        stop()

        # Dismissed and due: asked, and nothing said, until there is a newer one.
        settings(update_found="'99.0.0'", update_dismissed="'99.0.0'")
        says = start()
        check("a version is told of only once", says.happens("update: the latest is 99.0.0", 30)
              and says.count("update: bar shown") == 0)
        stop()
        GitHub.version = "99.0.1"
        settings(update_found="'99.0.0'", update_dismissed="'99.0.0'")
        says = start()
        check("the next one is again", says.happens("update: bar shown for 99.0.1", 30))
        stop()

        GitHub.version = "0.0.1"
        settings()
        says = start()
        check("an older one is not", says.happens("update: the latest is 0.0.1", 30)
              and says.count("update: bar shown") == 0)
        stop()

        GitHub.version, before = "99.0.0", GitHub.asked
        settings(notify_updates="false", update_found="'99.0.0'")
        says = start()
        check("turned off, nothing is asked or said", says.happens("update: started, off", 30)
              and GitHub.asked == before and says.count("update: bar shown") == 0)
        if sys.platform == "linux" and shutil.which("gsettings"):
            def turn(value: str) -> None:
                subprocess.run(["gsettings", "set", "io.github.mfat.flickterm", "notify-updates", value],
                               env=env, check=True)
            check("turned on, it is at once", says.follows("update: bar shown", lambda: turn("true"))
                  and happens(lambda: GitHub.asked == before + 1))
            check("and off again, the bar goes", says.follows("update: bar gone", lambda: turn("false")))
        if mouse and shutil.which("gapplication") and "DBUS_SESSION_BUS_ADDRESS" in os.environ:
            # Asked for from the menu, whatever the setting.
            app = f"io.github.mfat.flickterm.Update{os.getpid()}n{len(running) - 1}"

            def answers(text: str, shot: str) -> bool:
                came = says.follows(f"update: dialog: {text}", lambda: subprocess.run(
                    ["gapplication", "action", app, "check-updates"], check=True), 40)
                if "FLICKTERM_TEST_SCREENSHOTS" in os.environ:
                    says.wait("dialog ready")
                    subprocess.run(["import", "-window", "root",
                                    os.path.join(os.environ["FLICKTERM_TEST_SCREENSHOTS"], f"{shot}.png")])
                return came and says.follows("dialog gone", lambda: xdo("key", "Escape"))

            says.ready()
            check("Check for Updates finds the newer one", answers("Flickterm 99.0.0 is available", "update-newer"))
            check("which counts as told", happens(lambda: saved("update-dismissed") == "'99.0.0'"))
            GitHub.version = "0.0.1"
            check("or says there is none", answers("Flickterm is up to date", "update-none"))
            GitHub.version = "nothing"
            check("or that it could not tell", answers("Could not check for updates", "update-failed"))
        stop()
    finally:
        for process in running:
            if process.poll() is None:
                process.kill()
                process.wait()
        server.shutdown()
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
