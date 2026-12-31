#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""The text of a release's page: every file, one row for each package with a
column for each kind of processor, then what is new, read from stdin.

    release-notes.py TAG FILE... < NEWS

Only the names of the files matter; a row without any is left out. NEWS can be
a page made by this script: its table is made again.
"""
from __future__ import annotations

import os
import re
import sys

REPO = os.environ.get("GITHUB_REPOSITORY", "mfat/flickterm")
DOWNLOADS, NEWS = "## Downloads\n", "## What's new\n"
# The systems as in the README, which a test compares.
PACKAGES = [
    ("Debian 13, Ubuntu 25.04 or newer (.deb)", "flickterm-amd64.deb", "flickterm-arm64.deb"),
    ("Fedora 43 or newer (.rpm)", "flickterm-x86_64.rpm", "flickterm-aarch64.rpm"),
    ("Arch Linux (or the [AUR package](https://aur.archlinux.org/packages/flickterm))",
     "flickterm-x86_64.pkg.tar.zst", None),
    ("Any Linux with Flatpak", "flickterm-x86_64.flatpak", "flickterm-aarch64.flatpak"),
    ("Ubuntu 24.04 and other Linux with glibc 2.39 or newer (AppImage)",
     "flickterm-x86_64.AppImage", "flickterm-aarch64.AppImage"),
    ("Windows 10 or newer, installer", "flickterm-windows-x86_64-setup.exe", None),
    ("Windows 10 or newer, portable", "flickterm-windows-x86_64-portable.zip", None),
    ("macOS 15 or newer, Apple Silicon", None, "flickterm-macos-arm64.dmg"),
    ("For making plugins on Windows", "flickterm-windows-x86_64-plugin-sdk.zip", None),
    ("For making plugins on macOS", None, "flickterm-macos-arm64-plugin-sdk.tar.gz"),
]


def table(tag: str, names: list[str]) -> str:
    unknown = set(names) - {name for row in PACKAGES for name in row[1:]}
    if unknown:
        sys.exit(f"not in the table: {', '.join(sorted(unknown))}")

    def cell(name: str | None) -> str:
        return f"[{name}](https://github.com/{REPO}/releases/download/{tag}/{name})" if name in names else "—"

    rows = [f"| {label} | {cell(intel)} | {cell(arm)} |" for label, intel, arm in PACKAGES
            if intel in names or arm in names]
    return "\n".join(["| Package | Intel / AMD (x86_64) | ARM (aarch64) |", "|---|---|---|", *rows])


def page(tag: str, names: list[str], news: str) -> str:
    news = news.replace("\r\n", "\n")
    if news.startswith(DOWNLOADS):
        news = news.split(NEWS, 1)[1]
    else:
        news = re.sub(r"^## ", "### ", news, flags=re.M)   # below "What's new"
    return f"{DOWNLOADS}\n{table(tag, names)}\n\n{NEWS}\n{news.strip()}\n"


if __name__ == "__main__":
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    print(page(sys.argv[1], [os.path.basename(path) for path in sys.argv[2:]], sys.stdin.read()), end="")
