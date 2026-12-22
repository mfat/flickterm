#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""The catalog of reviewed plugins (docs/PLUGIN-CATALOG.md): check the
plugins in catalog/ and write their index.

    scripts/plugin-catalog.py            write catalog/index.ini
    scripts/plugin-catalog.py --check    say what is wrong, or out of date
"""
from __future__ import annotations

import configparser
import hashlib
import os
import re
import sys

ROOT = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "catalog")
HEADER = "# Written by scripts/plugin-catalog.py: do not edit.\n[Catalog]\nFormat=1\n"
REQUIRED = ("Name", "Description", "Authors", "Version", "Website")
PART = re.compile(r"[A-Za-z0-9_-][A-Za-z0-9._-]*(?<!\.)")   # as src/flick-plugin-catalog.c reads them


def entry(root: str, module: str, problems: list[str]) -> str:
    folder = os.path.join(root, module)
    info = configparser.ConfigParser(interpolation=None)
    info.optionxform = str
    try:
        info.read(os.path.join(folder, f"{module}.plugin"), encoding="utf-8")
        plugin = dict(info["Plugin"])
    except (KeyError, configparser.Error) as error:
        problems.append(f"{module}: no usable {module}.plugin ({error})")
        return ""
    if plugin.get("Module") != module:
        problems.append(f"{module}: Module is not the folder's name")
    if plugin.get("Loader") != "python":
        problems.append(f"{module}: only Python plugins, whose source is what runs")
    problems += [f"{module}: {key} is missing" for key in REQUIRED if not plugin.get(key)]
    files = []
    for where, folders, names in os.walk(folder):
        folders[:] = sorted(name for name in folders if name != "__pycache__")
        for name in sorted(names):
            path = os.path.relpath(os.path.join(where, name), folder).replace(os.sep, "/")
            if not all(PART.fullmatch(part) for part in path.split("/")):
                problems.append(f"{module}: {path}: only letters, digits, “.”, “_” and “-” in file names")
            files.append(path)
    hashes = []
    for path in files:
        with open(os.path.join(folder, path), "rb") as file:
            hashes.append(hashlib.sha256(file.read()).hexdigest())
    text = f"\n[{module}]\n"
    for key, value in plugin.items():
        if key.split("[")[0] in REQUIRED:
            text += f"{key}={value}\n"
    return text + (f"Api={plugin.get('X-Flickterm-Api', '1')}\nFiles={';'.join(files)};\nSha256={';'.join(hashes)};\n")


def build(root: str) -> tuple[str, list[str]]:
    problems: list[str] = []
    modules = sorted(name for name in os.listdir(root) if os.path.isdir(os.path.join(root, name)))
    problems += [f"{name}: not a name for a module" for name in modules if not PART.fullmatch(name)]
    return HEADER + "".join(entry(root, module, problems) for module in modules), problems


def main() -> int:
    check = sys.argv[1:2] == ["--check"]
    root = os.path.abspath(sys.argv[-1]) if len(sys.argv) > (2 if check else 1) else ROOT
    index, problems = build(root)
    path = os.path.join(root, "index.ini")
    if check:
        with open(path, encoding="utf-8") as file:
            if file.read() != index:
                problems.append("index.ini is out of date: run scripts/plugin-catalog.py")
    elif not problems:
        with open(path, "w", encoding="utf-8", newline="\n") as file:
            file.write(index)
    for problem in problems:
        print(problem, file=sys.stderr)
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
