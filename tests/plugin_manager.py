#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Preferences > Plugins: plugins that cannot run say why, new ones show up
without a restart, and plugins are installed from a catalog (a folder here),
updated and removed, but not with files other than those it lists.
Throwaway settings.

    plugin_manager.py path/to/flickterm path/to/compiled/schemas path/to/plugin-py problems|catalog

Linux, on a display of its own (it types with xdotool): run it through
tests/run-headless.sh.
"""
from __future__ import annotations

import hashlib
import os
import sys

sys.dont_write_bytecode = True
from throwaway import throwaway_folder   # noqa: E402
from plugin_driver import Driver, can_run   # noqa: E402

CODE = """from gi.repository import Flickterm, GObject


class Addin(GObject.Object, Flickterm.WindowAddin):
    def do_load(self, window):
        print("%s", flush=True)
"""


def write_catalog(folder: str, version: str) -> None:
    index = "[Catalog]\nFormat=1\n"
    for module in ("extra", "tampered", "newer"):
        os.makedirs(os.path.join(folder, module), exist_ok=True)
        files = {f"{module}.plugin": f"[Plugin]\nModule={module}\nLoader=python\nName={module.title()}\nVersion={version}\n",
                 f"{module}.py": CODE % f"catalog plugin {module} {version}"}
        hashes = []
        for name, text in files.items():
            with open(os.path.join(folder, module, name), "w") as f:
                f.write(text)
            hashes.append(hashlib.sha256((text + ("#" if module == "tampered" else "")).encode()).hexdigest())
        index += (f"\n[{module}]\nName={module.title()}\nDescription=From the catalog.\nVersion={version}\n"
                  f"Api={99 if module == 'newer' else 2}\nFiles={';'.join(files)};\nSha256={';'.join(hashes)};\n")
    index += f"\n[../outside]\nName=Outside\nVersion=1\nFiles=a;\nSha256={'0' * 64};\n"
    with open(os.path.join(folder, "index.ini"), "w") as f:
        f.write(index)


def problems(d: Driver, source: str) -> None:
    d.check("a plugin's name is shown as it is", d.setting("broken", "Broken & Sons"))
    # Twice: only a switch that went back to off turns it on again.
    for times in (1, 2):
        d.xdo("key", "space")
        d.check(f"a plugin that fails is reported ({times})",
                d.wait_for(lambda: d.log().count("plugin broken: could not be turned on") == times))
    d.check("found by what is wrong with it", d.setting("needs nowhere", "Needy"))
    d.check("also one for a newer Flickterm", d.setting("needs a newer", "Future"))
    d.xdo("key", "space")
    d.check("which is not run", d.wait_for("plugin future: needs version 99") and "plugin future: loaded" not in d.log())
    d.says.then("plugin future: needs version 99",
                lambda: d.gsettings("set", "enabled-plugins", "['future', 'broken']"))
    d.check("however it is turned on", "plugin future: loaded" not in d.log())
    d.gsettings("set", "enabled-plugins", "[]")

    d.check("a plugin with settings", d.setting("features", "Features"))
    d.xdo("key", "space")
    d.check("runs", d.wait_for("plugin features: loaded in a window"))
    d.wait_for("probe done", 30)
    d.focus_preferences()
    d.setting("features", "Features")
    d.xdo("key", "Tab")
    ready = d.says.then("preferences dialog ready", lambda: d.xdo("key", "Return"))
    d.check("and has a button for them", ready and "probe preferences created" in d.log())
    d.says.then("preferences dialog closed", lambda: d.xdo("key", "Escape"))
    d.gsettings("set", "enabled-plugins", "[]")

    d.add_plugin(os.path.join(source, "late"))
    d.close_preferences()
    d.preferences()
    d.check("a new plugin is listed without a restart", d.setting("latecomer", "Latecomer"))
    d.xdo("key", "space")
    d.check("and runs", d.wait_for("plugin late: loaded in a window"))



def install(d: Driver, catalog: str) -> None:
    extra = os.path.join(d.plugins, "extra")
    rows = lambda: d.log().rsplit("plugins listed: ", 1)[1].split()[0]   # noqa: E731
    d.check("the catalog is offered", d.setting("browse", "Browse Plugins"))
    initial_rows = rows()  # Includes any plugins installed with the application.
    d.xdo("key", "Return")
    d.check("and listed, without the entry that leads elsewhere",
            d.wait_for("catalog listed: 3") and "entry “../outside” left out" in d.log())
    d.setting("extra", "Extra")
    d.xdo("key", "Return")
    d.check("a plugin is installed and runs", d.wait_for("catalog plugin extra 1.0")
            and d.wait_for("plugin installed: extra"))
    d.setting("tampered", "Tampered")
    d.xdo("key", "Return")
    d.check("not one with other files", d.wait_for("plugin tampered: not installed")
            and not os.path.exists(os.path.join(d.plugins, "tampered")))
    d.setting("newer", "Newer")
    d.xdo("key", "Return")

    write_catalog(catalog, "2.0")
    with open(os.path.join(extra, "notes.txt"), "w") as f:
        f.write("the user's\n")
    d.close_preferences()   # it has dealt with the key before
    d.check("nor one for a newer Flickterm", not os.path.exists(os.path.join(d.plugins, "newer")))
    d.preferences()
    d.setting("browse", "Browse Plugins")
    listed = d.log().count("catalog listed: 3")
    d.xdo("key", "Return")
    d.wait_for(lambda: d.log().count("catalog listed: 3") > listed)
    d.setting("extra from the", "Extra")
    d.xdo("key", "Return")
    # Not before it is done: the old files go first.
    d.check("an update is installed", d.wait_for(lambda: d.log().count("plugin installed: extra") == 2)
            and "2.0" in open(os.path.join(extra, "extra.py")).read())
    d.setting("extra", "Extra")
    ready = d.says.then("preferences dialog ready", lambda: d.xdo("key", "Tab", "Return"))
    d.check("its details open", ready and "plugin details: extra" in d.log())
    d.xdo("key", "alt+r")
    d.check("it can be removed", d.wait_for(lambda: not os.path.exists(os.path.join(extra, "extra.py"))))
    d.check("from the list too", d.wait_for(lambda: rows() == initial_rows))
    d.check("and what the user put there stays", os.listdir(extra) == ["notes.txt"])
    d.check("it no longer runs", "extra" not in d.gsettings("get", "enabled-plugins"))


def main() -> int:
    if not can_run():
        return 77
    source, part = os.path.abspath(sys.argv[3]), sys.argv[4]
    catalog = throwaway_folder(prefix="flickterm-catalog-")
    write_catalog(catalog, "1.0")
    driver = Driver(f"plugin-{part}", sys.argv[1], sys.argv[2], [], FLICKTERM_PLUGIN_CATALOG=f"file://{catalog}")
    for name in ("broken", "needy", "future", "features") if part == "problems" else ("late",):
        driver.add_plugin(os.path.join(source, name))
    driver.env["PROBE_DIR"] = driver.home
    with driver as d:
        d.focus()
        d.preferences()
        if part == "problems":
            problems(d, source)
        else:
            install(d, catalog)
        d.check("flickterm is still running", d.proc.poll() is None)
    return 1 if driver.failures else 0


if __name__ == "__main__":
    sys.exit(main())
