#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Refresh data/fonts/ from JetBrains Mono's release (SIL OFL 1.1).

The variable fonts (regular and italic) and the licence, from the release
archive pinned below and checked against its SHA-256. flickterm compiles
them in and uses JetBrains Mono as its default font (src/flick-fonts.c).

    python3 scripts/update-fonts.py
"""
from __future__ import annotations

import hashlib
import io
import urllib.request
import zipfile
from pathlib import Path

URL = "https://github.com/JetBrains/JetBrainsMono/releases/download/v2.304/JetBrainsMono-2.304.zip"
SHA256 = "6f6376c6ed2960ea8a963cd7387ec9d76e3f629125bc33d1fdcd7eb7012f7bbf"
MEMBERS = {
    "fonts/variable/JetBrainsMono[wght].ttf": "JetBrainsMono.ttf",
    "fonts/variable/JetBrainsMono-Italic[wght].ttf": "JetBrainsMono-Italic.ttf",
    "OFL.txt": "OFL.txt",
    "AUTHORS.txt": "AUTHORS.txt",
}
OUT = Path(__file__).resolve().parents[1] / "data" / "fonts"


def main() -> int:
    request = urllib.request.Request(URL, headers={"User-Agent": "flickterm-build"})
    with urllib.request.urlopen(request, timeout=60) as response:
        data = response.read()
    actual = hashlib.sha256(data).hexdigest()
    if actual != SHA256:
        raise SystemExit(f"{URL}: SHA-256 {actual}, expected {SHA256}")
    OUT.mkdir(parents=True, exist_ok=True)
    with zipfile.ZipFile(io.BytesIO(data)) as archive:
        for member, name in MEMBERS.items():
            (OUT / name).write_bytes(archive.read(member))
            print(OUT / name)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
