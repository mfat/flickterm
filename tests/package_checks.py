#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""packaging/ci's scripts, with good and deliberately bad input; and that
the workflow and the README agree with them. No display needed.

    package_checks.py path/to/source
"""
from __future__ import annotations

import importlib.util
import os
import re
import struct
import subprocess
import sys
import tempfile
import unittest

SOURCE = os.path.abspath(sys.argv.pop(1)) if len(sys.argv) > 1 else os.getcwd()
CHECK = os.path.join(SOURCE, "packaging", "ci", "check-text.sh")
NAMES = os.path.join(SOURCE, "packaging", "ci", "release-names.sh")

LDD_GOOD = "\tlibghostty-vt.so.1 => /usr/bin/../lib64/flickterm/libghostty-vt.so.1 (0x1)\n\tlibc.so.6 => /lib64/libc.so.6 (0x2)\n"
LDD_MISSING = LDD_GOOD + "\tlibpeas-2.so.0 => not found\n"
LDD_SYSTEM = "\tlibghostty-vt.so.1 => /usr/lib64/libghostty-vt.so.1 (0x1)\n"
OTOOL_BAD = "/x/flickterm:\n\t@executable_path/../Frameworks/libgtk-4.1.dylib (compat)\n\t/opt/homebrew/lib/libpeas.dylib (compat)\n"
ENV_BAD = "HOME=/root\nAPPDIR=/tmp/x\n"

PACKAGES = ["flickterm-9.9.9-1.fc43.aarch64.rpm", "flickterm-9.9.9-1.fc43.x86_64.rpm",
            "flickterm-9.9.9-1-x86_64.pkg.tar.zst", "flickterm-9.9.9-aarch64.AppImage",
            "flickterm-9.9.9-x86_64.AppImage", "flickterm-x86_64.flatpak",
            "flickterm-aarch64.flatpak", "flickterm_9.9.9_amd64.deb", "flickterm_9.9.9_arm64.deb",
            "flickterm-9.9.9-macos-arm64.dmg", "flickterm-9.9.9-windows-x86_64-setup.exe",
            "flickterm-9.9.9-windows-x86_64-portable.zip", "flickterm-9.9.9-windows-x86_64-plugin-sdk.zip",
            "flickterm-9.9.9-macos-arm64-plugin-sdk.tar.gz"]


def read(*path: str) -> str:
    with open(os.path.join(SOURCE, *path), encoding="utf-8") as handle:
        return handle.read()


class CheckText(unittest.TestCase):
    def check(self, mode: str, pattern: str, text: str | None) -> subprocess.CompletedProcess:
        with tempfile.TemporaryDirectory() as folder:
            path = os.path.join(folder, "out.txt")
            if text is not None:
                with open(path, "w", encoding="utf-8") as handle:
                    handle.write(text)
            # As a step runs it: what follows a failed check must not run.
            script = f'set -e\n"{CHECK}" "$1" "$2" "$3"\necho went-on'
            return subprocess.run(["sh", "-c", script, "sh", mode, pattern, path], capture_output=True, text=True)

    def passes(self, *args) -> None:
        result = self.check(*args)
        self.assertEqual((result.returncode, result.stdout), (0, "went-on\n"), result.stderr)

    def fails(self, *args, shows: str = "") -> None:
        result = self.check(*args)
        self.assertNotEqual(result.returncode, 0)
        self.assertNotIn("went-on", result.stdout)
        self.assertIn(shows, result.stderr)

    def test_libraries(self):
        private = "libghostty-vt.so.1 => /usr/bin/../lib64/flickterm/"
        self.passes("require", private, LDD_GOOD)
        self.passes("forbid", "not found", LDD_GOOD)
        self.fails("require", private, LDD_SYSTEM, shows="/usr/lib64/libghostty-vt.so.1")
        self.fails("forbid", "not found", LDD_MISSING, shows="libpeas-2.so.0 => not found")

    def test_macos_libraries(self):
        pattern = "^[[:space:]]+/(opt/homebrew|usr/local)/"
        self.fails("forbid", pattern, OTOOL_BAD, shows="/opt/homebrew/lib/libpeas.dylib")
        self.passes("forbid", pattern, OTOOL_BAD.replace("/opt/homebrew", "/usr"))

    def test_environment(self):
        pattern = "^(GSETTINGS_SCHEMA_DIR=|FLICKTERM_BUNDLE|APPDIR=)"
        self.fails("forbid", pattern, ENV_BAD, shows="APPDIR=/tmp/x")
        self.passes("forbid", pattern, "HOME=/root\nMY_APPDIR=/x\n")

    def test_nothing_to_inspect(self):
        for mode in ("require", "forbid"):
            self.fails(mode, "x", "", shows="missing or empty")
            self.fails(mode, "x", None, shows="missing or empty")
            self.fails(mode, "(", "x\n")   # not a pattern


class ReleaseNames(unittest.TestCase):
    def rename(self, names: list[str]) -> tuple[int, set[str]]:
        with tempfile.TemporaryDirectory() as folder:
            for name in names:
                open(os.path.join(folder, name), "w").close()
            status = subprocess.run(["sh", NAMES, folder], capture_output=True).returncode
            return status, set(os.listdir(folder))

    def test_readme_links_to_them(self):
        status, names = self.rename(PACKAGES)
        self.assertEqual(status, 0)
        self.assertEqual(names, set(re.findall(r"releases/latest/download/([^)\s]+)", read("README.md") + read("docs", "PLUGINS.md"))))

    def test_refuses(self):
        self.assertNotEqual(self.rename(["notes.txt"])[0], 0)
        self.assertNotEqual(self.rename(["flickterm_1.0_amd64.deb", "flickterm_2.0_amd64.deb"])[0], 0)


class ReleasePage(unittest.TestCase):
    def setUp(self):
        spec = importlib.util.spec_from_file_location(
            "release_notes", os.path.join(SOURCE, "packaging", "ci", "release-notes.py"))
        self.notes = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(self.notes)
        self.names = [name for row in self.notes.PACKAGES for name in row[1:] if name]

    def test_every_file_once_under_its_processor(self):
        renamed = ReleaseNames().rename(PACKAGES)[1]
        self.assertEqual(sorted(self.names), sorted(renamed))
        page = self.notes.page("v1.0", self.names, "## New\n\n- A thing.\n")
        rows = [line.split(" | ") for line in page.splitlines() if line.startswith("| ")][1:]
        for name in self.names:
            found = [i for row in rows for i, cell in enumerate(row) if f"/download/v1.0/{name})" in cell]
            self.assertEqual(found, [2 if "arm64" in name or "aarch64" in name else 1], name)
        self.assertTrue(page.endswith("## What's new\n\n### New\n\n- A thing.\n"))
        self.assertEqual(self.notes.page("v1.0", self.names, page), page)   # made again

    def test_a_missing_file_is_not_offered(self):
        page = self.notes.page("v1.0", ["flickterm-amd64.deb"], "")
        self.assertIn("Debian", page)
        self.assertNotIn("arm64", page)
        self.assertNotIn("Fedora", page)
        with self.assertRaises(SystemExit):
            self.notes.page("v1.0", ["flickterm-new.zip"], "")

    def test_the_readme_names_the_same_systems(self):
        systems = re.findall(r"^\| ([^|]+) \| \[.*releases|^\| (Arch Linux) \|", read("README.md"), re.M)
        self.assertGreaterEqual(len(systems), 6)
        for system in (one or other for one, other in systems):
            self.assertTrue(any(label.startswith(system) for label, *_ in self.notes.PACKAGES), system)


class WindowsLibraries(unittest.TestCase):
    def test_what_a_clean_windows_lacks(self):
        spec = importlib.util.spec_from_file_location(
            "check_dlls", os.path.join(SOURCE, "packaging", "windows", "check-dlls.py"))
        check = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(check)
        files = {"flickterm.exe": ["KERNEL32.dll", "libgtk-4-1.dll", "api-ms-win-crt-heap-l1-1-0.dll"],
                 "libgtk-4-1.dll": ["vulkan-1.dll", "WINSPOOL.DRV", "ntdll.dll"]}
        self.assertEqual(check.needed(files), {"vulkan-1.dll": ["libgtk-4-1.dll"]})
        self.assertEqual(check.needed(files | {"Vulkan-1.dll": ["CFGMGR32.dll"]}), {})


class MacLibraries(unittest.TestCase):
    def test_what_a_mac_without_homebrew_lacks(self):
        spec = importlib.util.spec_from_file_location(
            "check_libraries", os.path.join(SOURCE, "packaging", "macos", "check-libraries.py"))
        check = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(check)

        def program(*libraries: str) -> bytes:
            commands = b""
            for library in libraries:
                name = library.encode() + b"\0"
                name += b"\0" * (-len(name) % 8)
                commands += struct.pack("<IIIIII", 0xC, 24 + len(name), 24, 0, 0, 0) + name
            return struct.pack("<IIIIIIII", 0xFEEDFACF, 0, 0, 6, len(libraries), len(commands), 0, 0) + commands

        brew = "/opt/homebrew/opt/python@3.15/Frameworks/Python.framework/Versions/3.15/Python"
        inside = "@executable_path/../Frameworks/libpython3.15.dylib"
        with tempfile.TemporaryDirectory() as app:
            def put(path: str, data: bytes) -> None:
                path = os.path.join(app, "Contents", path)
                os.makedirs(os.path.dirname(path), exist_ok=True)
                with open(path, "wb") as file:
                    file.write(data)

            put("MacOS/flickterm", program("/usr/lib/libSystem.B.dylib", "/System/Library/Frameworks/AppKit"))
            put("Resources/notes.txt", brew.encode())
            put("Resources/loader.so", program(brew))
            loader = os.path.join("Contents", "Resources", "loader.so")
            self.assertEqual(check.missing(app), [(loader, brew)])
            put("Resources/loader.so", program(inside))
            self.assertEqual(check.missing(app), [(loader, inside)])
            put("Frameworks/libpython3.15.dylib", program())
            self.assertEqual(check.missing(app), [])


class Workflow(unittest.TestCase):
    def test_no_negated_commands(self):
        """"! command" never stops a step."""
        for name in ("ci.yml", "packages.yml"):
            self.assertEqual(re.findall(r"^\s+! .*$", read(".github", "workflows", name), re.M), [])


if __name__ == "__main__":
    unittest.main()
