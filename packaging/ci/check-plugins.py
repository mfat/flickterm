#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""That an installed flickterm runs plugins: one in Python, and one in C if
its folder is given (examples/plugins/hello-c, built with the package's own
developer files). On any system; it needs a display.

    check-plugins.py [--data DIR] [--c-plugin FOLDER] [--hide DIR]... PROGRAM [ARGUMENT...]

--data: a folder the program can read and write (a Flatpak cannot use /tmp).
--hide: a folder the program cannot read (macOS): Homebrew's, as the Mac that
built the app has it and others may not.
"""
from __future__ import annotations

import argparse
import os
import shutil
import subprocess
import sys
import tempfile
import time

PLUGIN = """[Plugin]
Module=shipped
Loader=python
Name=Shipped
X-Flickterm-Api=2
"""
CODE = '''import json, os, ssl, sys
import gi
gi.require_version("Adw", "1")
gi.require_version("Gtk", "4.0")
gi.require_version("Flickterm", "1")
from gi.repository import Adw, Flickterm, GLib, GObject, Gtk

class Addin(GObject.Object, Flickterm.WindowAddin):
    def do_load(self, window):
        self.window = window
        self.add_panel(Gtk.Label(label="Shipped"), "Shipped", None, Flickterm.PanelPosition.LEFT)
        self.add_action("go", "Go", None, lambda *a: None)

    def do_terminal_added(self, window, terminal):
        # Every addin is loaded by now.
        found = {"python": sys.version, "prefix": sys.prefix,
                 "c": window.lookup_action("plugin.hello-c.hello") is not None}
        path = os.environ["FLICKTERM_CHECK_RESULT"]
        with open(path + ".new", "w") as result:
            json.dump(found, result)
        os.replace(path + ".new", path)
'''


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--data")
    parser.add_argument("--c-plugin")
    parser.add_argument("--hide", action="append", default=[])
    parser.add_argument("program", nargs=argparse.REMAINDER)
    options = parser.parse_args()
    home = tempfile.mkdtemp(prefix="flickterm-plugins-", dir=options.data)
    plugins = os.path.join(home, "data", "flickterm", "plugins")
    os.makedirs(os.path.join(plugins, "shipped"))
    for name, text in (("shipped.plugin", PLUGIN), ("shipped.py", CODE)):
        with open(os.path.join(plugins, "shipped", name), "w", encoding="utf-8") as file:
            file.write(text)
    enabled = ["shipped"]
    if options.c_plugin:
        shutil.copytree(options.c_plugin, os.path.join(plugins, "hello-c"))
        enabled.insert(0, "hello-c")
    settings = os.path.join(home, "config", "glib-2.0", "settings")
    os.makedirs(settings)
    with open(os.path.join(settings, "keyfile"), "w", encoding="utf-8") as file:
        file.write(f"[io/github/mfat/flickterm]\nenabled-plugins={enabled!r}\n")
    result, log = os.path.join(home, "result"), os.path.join(home, "log")
    env = dict(os.environ, GSETTINGS_BACKEND="keyfile", XDG_DATA_HOME=os.path.join(home, "data"),
               XDG_CONFIG_HOME=os.path.join(home, "config"), FLICKTERM_CHECK_RESULT=result, G_MESSAGES_DEBUG="flickterm",
               # Not that of a flickterm killed before: the next one starts without plugins.
               XDG_STATE_HOME=os.path.join(home, "state"))
    program = options.program[1:] if options.program[:1] == ["--"] else options.program
    if options.hide:
        rules = "".join(f'(deny file-read* (subpath "{os.path.realpath(folder)}"))' for folder in options.hide)
        hidden = ["sandbox-exec", "-p", "(version 1)(allow default)" + rules]
        for folder in options.hide:
            if subprocess.run([*hidden, "/bin/ls", folder], capture_output=True).returncode == 0:
                sys.exit(f"{folder} is not hidden")
        # It has to start at all, or everything would seem to be hidden.
        subprocess.run([*hidden, "/usr/bin/true"], check=True)
        program = [*hidden, *program]
    with open(log, "wb") as out:
        process = subprocess.Popen([*program, "--new-process"], env=env, stdout=out, stderr=out)
        deadline = time.monotonic() + 60
        while not os.path.exists(result) and process.poll() is None and time.monotonic() < deadline:
            time.sleep(0.2)
        time.sleep(1)
        lived = process.poll() is None
        process.terminate()
        try:
            process.wait(10)
        except subprocess.TimeoutExpired:
            process.kill()
    text = open(result, encoding="utf-8").read() if os.path.exists(result) else ""
    print(text or "no plugin ran")
    ok = lived and bool(text) and (not options.c_plugin or '"c": true' in text)
    if not ok:
        print(open(log, encoding="utf-8", errors="replace").read())
    shutil.rmtree(home, ignore_errors=True)
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
