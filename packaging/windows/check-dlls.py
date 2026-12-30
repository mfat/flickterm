#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Every DLL the programs in a folder need is in it or part of Windows.

    check-dlls.py STAGE          (needs objdump)

Not by looking for them on this machine: a build machine has more than
Windows. vulkan-1.dll, for one, comes with graphics drivers; without it
GTK, and so flickterm, does not start.
"""
from __future__ import annotations

import re
import subprocess
import sys
from pathlib import Path

#: Part of every Windows 10 and later. Add one only if it is.
WINDOWS = set("""
advapi32 bcrypt bcryptprimitives cfgmgr32 comctl32 comdlg32 crypt32 d3d11 d3d12 dcomp dnsapi dwmapi dwrite dxgi
gdi32 gdiplus hid imm32 iphlpapi kernel32 msimg32 msvcrt ncrypt ntdll ole32 oleaut32 opengl32 propsys psapi rpcrt4 secur32
winhttp
setupapi shcore shell32 shlwapi user32 userenv usp10 uxtheme version winmm winspool ws2_32
""".split())


def needed(files: dict[str, list[str]]) -> dict[str, list[str]]:
    """The DLLs nothing provides, with who needs them; @files is each file's imports."""
    have = {name.lower() for name in files}
    missing: dict[str, list[str]] = {}
    for name, imports in files.items():
        for dll in (each.lower() for each in imports):
            if dll not in have and dll.rsplit(".", 1)[0] not in WINDOWS and not dll.startswith(("api-ms-win-", "ext-ms-")):
                missing.setdefault(dll, []).append(name)
    return missing


def imports(path: Path) -> list[str]:
    out = subprocess.run(["objdump", "-p", str(path)], capture_output=True, text=True, check=True).stdout
    return re.findall(r"^\s*DLL Name: (\S+)", out, re.M)


def main() -> int:
    if len(sys.argv) != 2:
        print(__doc__)
        return 2
    files = {path.name: imports(path) for path in Path(sys.argv[1]).rglob("*") if path.suffix.lower() in (".dll", ".exe", ".pyd")}
    if "flickterm.exe" not in files:
        print("no flickterm.exe: nothing to check", file=sys.stderr)
        return 1
    missing = needed(files)
    for dll, users in sorted(missing.items()):
        print(f"{dll} is neither in the package nor in Windows; needed by {', '.join(sorted(users)[:4])}", file=sys.stderr)
    if not missing:
        print(f"{len(files)} programs and libraries, nothing missing")
    return 1 if missing else 0


if __name__ == "__main__":
    sys.exit(main())
