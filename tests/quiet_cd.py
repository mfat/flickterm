#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Going to a folder without a command on the screen, for each of bash, zsh
and fish that is installed (plugin-py/cdprobe says what it tries): the shell
is there, the prompt says so, and what was typed stays. A shell that does
not read flickterm's key gets the command typed. Throwaway settings and home.

    quiet_cd.py path/to/flickterm path/to/compiled/schemas path/to/source

Linux, on a display of its own: run it through tests/run-headless.sh.
"""
from __future__ import annotations

import os
import shutil
import sys

sys.dont_write_bytecode = True
from plugin_driver import Driver, can_run   # noqa: E402

# A cd of the user's own, which says where it went, as one that keeps a list
# of folders would.
CD = 'cd() { builtin cd "$@" && echo "$PWD" >> ~/went; }\n'
# A prompt that says where the shell is.
STARTUP_FILES = {
    "bash": {".bashrc": "PS1='\\w> '\n" + CD, ".bash_profile": "PS1='\\w> '\n" + CD},
    # Ubuntu's /etc/zsh/zshrc runs compinit, which can stop to ask.
    "zsh": {".zshrc": "PROMPT='%~> '\n" + CD, ".zshenv": "skip_global_compinit=1\n"},
    "fish": {".config/fish/config.fish": "function fish_prompt; echo -n (prompt_pwd)'> '; end\n"
                                         "function fish_greeting; end\n"
                                         "functions -c cd fish_cd\n"
                                         "function cd; fish_cd $argv; and echo $PWD >>~/went; end\n"},
}


def run_shell(name: str, shell: str, flickterm: str, schemas: str, source: str) -> list[str]:
    driver = Driver(f"quiet-cd-{name}", flickterm, schemas, ["cdprobe"])
    driver.env.update(HOME=driver.home, SHELL=shell, FLICKTERM_TEST_SHELL=name)
    driver.env.pop("ZDOTDIR", None)
    driver.env["XDG_CONFIG_HOME"] = os.path.join(driver.home, ".config")   # fish's
    for path, text in STARTUP_FILES[name].items():
        os.makedirs(os.path.dirname(os.path.join(driver.home, path)), exist_ok=True)
        with open(os.path.join(driver.home, path), "w") as handle:
            handle.write(text)
    for folder in ("there", "other"):
        os.mkdir(os.path.join(driver.home, folder))
    driver.add_plugin(os.path.join(source, "tests", "plugin-py", "cdprobe"))
    with driver as d:
        d.focus()
        d.probe()
        d.check("no errors", "Traceback" not in d.log())
    return [f"{name}: {failure}" for failure in driver.failures]


def main() -> int:
    if not can_run():
        return 77
    shells = {name: shutil.which(name) for name in STARTUP_FILES}
    if not shells["bash"] or not any(shells.values()):
        print("skipped: no bash")   # the shell that takes the others' place
        return 77
    failures = []
    for name, shell in shells.items():
        if shell is None:
            print(f"not tried: {name} is not installed", flush=True)
            continue
        print(f"{name}:", flush=True)
        failures += run_shell(name, shell, sys.argv[1], sys.argv[2], os.path.abspath(sys.argv[3]))
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
