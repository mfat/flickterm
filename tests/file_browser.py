#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""The File Browser plugin and the shortcuts of this system, on Linux, a Mac and
Windows: with no tool for keys or the mouse (plugin-py/browseprobe says what it
tries). file_manager.py has the rest, on Linux.

    file_browser.py path/to/flickterm path/to/compiled/schemas path/to/source
"""
from __future__ import annotations

import glob
import os
import shutil
import subprocess
import sys

sys.dont_write_bytecode = True
from throwaway import throwaway_folder   # noqa: E402
from waiting import Log, happens   # noqa: E402


def main() -> int:
    flickterm, schemas, source = (os.path.abspath(path) for path in sys.argv[1:4])
    home = throwaway_folder(prefix="flickterm-browse-")
    folder = os.path.join(home, "folder")
    os.makedirs(os.path.join(folder, "inner"))
    for name in ("a.txt", "b.txt"):
        with open(os.path.join(folder, name), "w") as file:
            file.write(name)
    plugins = os.path.join(home, "data", "flickterm", "plugins")
    shutil.copytree(os.path.join(source, "plugins", "filemanager"), os.path.join(plugins, "filemanager"))
    shutil.copytree(os.path.join(source, "tests", "plugin-py", "browseprobe"), os.path.join(plugins, "browseprobe"))
    settings = os.path.join(home, "config", "glib-2.0", "settings")
    os.makedirs(settings)
    with open(os.path.join(settings, "keyfile"), "w") as file:
        file.write("[io/github/mfat/flickterm]\nenabled-plugins=['filemanager', 'browseprobe']\n")
    env = dict(os.environ, GSETTINGS_BACKEND="keyfile", GSETTINGS_SCHEMA_DIR=schemas, SHELL="/bin/sh", HOME=home,
               XDG_CONFIG_HOME=os.path.join(home, "config"), XDG_CACHE_HOME=os.path.join(home, "cache"),
               XDG_DATA_HOME=os.path.join(home, "data"), G_MESSAGES_DEBUG="flickterm", BROWSE_FOLDER=folder)
    if sys.platform == "darwin":
        # Homebrew's libpeas looks for its loaders where they are not. In the
        # app they are found as here (packaging/macos/build-app.sh).
        peas = subprocess.run(["brew", "--prefix", "libpeas"], capture_output=True, text=True, check=True).stdout.strip()
        loader, = glob.glob(os.path.join(peas, "lib", "libpeas-2", "loaders", "libpythonloader.*"))
        loaders = os.path.join(home, "loaders")
        os.makedirs(os.path.join(loaders, "python"))
        os.symlink(loader, os.path.join(loaders, "python", os.path.basename(loader)))
        env["PEAS_PLUGIN_LOADERS_DIR"] = loaders
    path = os.path.join(home, "log")
    with open(path, "w") as out:
        process = subprocess.Popen([flickterm, f"--gapplication-app-id=io.github.mfat.flickterm.Browse{os.getpid()}"],
                                   env=env, cwd=folder, stdout=out, stderr=subprocess.STDOUT)
    log = Log(path).read
    try:
        ended = happens(lambda: "probe done" in log() or process.poll() is not None, 200)
    finally:
        process.kill()
        process.wait()
    lines = [line[len("probe "):] for line in log().splitlines() if line.startswith("probe ")]
    print("\n".join(lines))
    good = ended and "done" in lines and not any(line.startswith("FAIL") for line in lines) and "Traceback" not in log()
    if not good:
        print(log())
    return 0 if good else 1


if __name__ == "__main__":
    sys.exit(main())
