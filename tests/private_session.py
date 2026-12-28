# SPDX-License-Identifier: GPL-3.0-or-later
"""For the tests that open links and files: a session in which that reaches
nothing of the user's. The only app there writes what it is given to a file."""
from __future__ import annotations

import os

KINDS = ("x-scheme-handler/http", "x-scheme-handler/https", "x-scheme-handler/odd", "inode/directory", "text/plain",
         "application/octet-stream")


def private_session(home: str, schemas: str) -> tuple[dict[str, str], list[str], str]:
    """The environment, what to put before the command, and the file with
    what was opened, a line each."""
    opened = os.path.join(home, "opened")
    open(opened, "w").close()
    apps = os.path.join(home, "share", "applications")
    os.makedirs(apps)
    fake = os.path.join(home, "fake-browser")
    with open(fake, "w") as f:
        f.write(f'#!/bin/sh\necho "$1" >> {opened}\n')
    os.chmod(fake, 0o755)
    with open(os.path.join(apps, "fake-browser.desktop"), "w") as f:
        f.write("[Desktop Entry]\nType=Application\nName=Fake Browser\n"
                f"Exec={fake} %u\nMimeType={';'.join(KINDS)};\n")
    with open(os.path.join(apps, "mimeapps.list"), "w") as f:
        f.write("[Default Applications]\n" + "".join(f"{kind}=fake-browser.desktop\n" for kind in KINDS))
    env = dict(os.environ, GSETTINGS_BACKEND="keyfile", GSETTINGS_SCHEMA_DIR=os.path.abspath(schemas), SHELL="/bin/sh",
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
    return env, ["dbus-run-session", f"--config-file={bus_config}", "--"], opened
