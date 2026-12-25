#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Copy mfatfm and mfatsftp into the File Browser plugin, from checkouts
beside this one (or the folders given), as they are in their last commit.

    update-mfatfm.py [path/to/mfatfm path/to/mfatsftp]
"""
import io
import shutil
import subprocess
import sys
import tarfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
PLUGIN = ROOT / "plugins" / "filemanager"


def git(folder, *args):
    return subprocess.run(["git", "-C", str(folder), *args], check=True, capture_output=True).stdout


def main():
    sources = [Path(p) for p in sys.argv[1:]] or [ROOT.parent / "mfatfm", ROOT.parent / "mfatsftp"]
    lines = ["Copied by scripts/update-mfatfm.py: do not edit here.\n"]
    for source, name in zip(sources, ("mfatfm", "mfatsftp"), strict=True):
        shutil.rmtree(PLUGIN / name, ignore_errors=True)
        with tarfile.open(fileobj=io.BytesIO(git(source, "archive", f"HEAD:src/{name}"))) as archive:
            archive.extractall(PLUGIN / name, filter="data")
        (PLUGIN / name / "LICENSE").write_bytes(git(source, "show", "HEAD:LICENSE"))
        lines.append(f"{name}: https://github.com/mfat/{name} {git(source, 'rev-parse', 'HEAD').decode()}")
    (PLUGIN / "VENDORED").write_text("".join(lines), encoding="utf-8")


if __name__ == "__main__":
    main()
