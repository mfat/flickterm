#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""That every library the programs in a .app need is in the app or macOS's own.

    check-libraries.py path/to/flickterm.app

The Mac that builds the app has Homebrew, so there a library left behind is
found all the same; on another Mac it is not. dylibbundler skips frameworks
without failing. Reads the files itself, so it runs on any system.
"""
from __future__ import annotations

import os
import struct
import sys

SYSTEM = ("/usr/lib/", "/System/")
INSIDE = "@executable_path/"
# LC_LOAD_DYLIB, and its weak, re-exported, lazy and upward kinds.
LOADS = {0xC, 0x18, 0x1F, 0x20, 0x23}


def libraries(data: bytes) -> list[str]:
    """The libraries a 64-bit Mach-O file is linked to; none for other files."""
    if data[:4] != b"\xcf\xfa\xed\xfe":
        return []
    found, offset = [], 32
    for _ in range(struct.unpack_from("<I", data, 16)[0]):
        command, size = struct.unpack_from("<II", data, offset)
        if command & 0x7FFFFFFF in LOADS:
            name = struct.unpack_from("<I", data, offset + 8)[0]
            found.append(data[offset + name:offset + size].split(b"\0")[0].decode())
        offset += size
    return found


def missing(app: str) -> list[tuple[str, str]]:
    """(file, library) for each library that is not in @app or macOS."""
    programs = os.path.join(app, "Contents", "MacOS")
    found = []
    for folder, _, names in os.walk(app):
        for name in sorted(names):
            path = os.path.join(folder, name)
            if os.path.islink(path):
                continue
            with open(path, "rb") as file:
                # Most files are not programs: only those are read whole.
                data = file.read(4)
                if data == b"\xcf\xfa\xed\xfe":
                    data += file.read()
            for library in libraries(data):
                inside = library.startswith(INSIDE) and os.path.isfile(
                    os.path.join(programs, library[len(INSIDE):]))
                if not inside and not library.startswith(SYSTEM):
                    found.append((os.path.relpath(path, app), library))
    return found


def main() -> int:
    app = sys.argv[1]
    if not os.path.isfile(os.path.join(app, "Contents", "MacOS", "flickterm")):
        print(f"{app} is not flickterm's app", file=sys.stderr)
        return 1
    found = missing(app)
    for file, library in found:
        print(f"{file} needs {library}, which is not in the app", file=sys.stderr)
    return 1 if found else 0


if __name__ == "__main__":
    sys.exit(main())
