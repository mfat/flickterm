#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""How the File Browser plugin reads ssh's command line. No display.

    ssh_command.py path/to/plugins/filemanager
"""
import os
import shlex
import shutil
import struct
import subprocess
import sys
import tempfile
import time
import unittest

sys.dont_write_bytecode = True
sys.path.insert(0, sys.argv.pop(1))
import sshcommand   # noqa: E402


def parse(line):
    return sshcommand.parse(shlex.split(line))


class Parse(unittest.TestCase):
    def test_login_is_kept_and_the_session_is_not(self):
        c = parse("ssh -p 2222 -i keys/work -J bastion -L 8080:localhost:80 -D1080 -tt -N me@example.com")
        self.assertEqual(c.login, ["-p", "2222", "-i", "keys/work", "-J", "bastion"])
        self.assertEqual((c.destination, c.port, c.shell), ("me@example.com", 2222, []))

    def test_alias_alone(self):
        c = parse("ssh work")
        self.assertEqual((c.destination, c.login), ("work", []))

    def test_letters_together_and_values_attached(self):
        c = parse("ssh -4CAtp22 -lme host")
        self.assertEqual(c.login, ["-4", "-C", "-p", "22", "-l", "me"])
        self.assertEqual((c.shell, c.user, c.port), (["-A"], "me", 22))

    def test_options_after_the_server_and_its_command(self):
        c = parse("ssh host -p 22 tail -f -L x")
        self.assertEqual((c.destination, c.login), ("host", ["-p", "22"]))

    def test_dashes_before_the_server(self):
        self.assertEqual(parse("ssh -4 -- host ls -l").login, ["-4"])

    def test_settings(self):
        c = parse("ssh -o User=me -oLocalForward='1 a:2' -o 'remotecommand top' -o IdentityFile=k host")
        self.assertEqual(c.login, ["-o", "User=me", "-o", "IdentityFile=k"])

    def test_what_is_not_understood(self):
        for line in ("ssh", "ssh -Z host", "ssh -p", "ssh -p x host", "ssh -- -oProxyCommand=x"):
            with self.subTest(line), self.assertRaises(sshcommand.UnknownCommand):
                parse(line)

    def test_a_folder_is_quoted(self):
        self.assertEqual(sshcommand.shell_in("/a b/$(x)"), "cd '/a b/$(x)'; exec $SHELL -l")

    def test_what_a_mac_gives(self):
        data = struct.pack("i", 3) + b"/usr/bin/ssh\0\0\0\0ssh\0-p\x0022\0SSH_AUTH_SOCK=/a\0HOME=/b\0\0"
        argv, program, environment = sshcommand.split_procargs(data)
        self.assertEqual((argv, program), ([b"ssh", b"-p", b"22"], "/usr/bin/ssh"))
        self.assertIn(b"SSH_AUTH_SOCK=/a", environment)

    @unittest.skipUnless(shutil.which("ssh") and sys.platform in ("linux", "darwin"), "needs ssh, on Linux or a Mac")
    def test_a_running_one(self):
        # It waits for the proxy: no server, and nothing is sent.
        with tempfile.TemporaryDirectory() as folder:
            process = subprocess.Popen(["ssh", "-F", "/dev/null", "-p", "2222", "-o", "ProxyCommand=sleep 30", "me@host"],
                                       cwd=folder, stdin=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            try:
                deadline = time.monotonic() + 10
                while True:   # until it is ssh, not yet Python's fork
                    try:
                        c = sshcommand.read(process.pid)
                        break
                    except (OSError, sshcommand.UnknownCommand):
                        if time.monotonic() > deadline:
                            raise
                        time.sleep(0.02)
                self.assertEqual((c.destination, c.user, c.port), ("me@host", "", 2222))
                self.assertEqual(os.path.realpath(c.folder), os.path.realpath(folder))
                self.assertEqual(os.path.basename(c.program), "ssh")
            finally:
                process.kill()
                process.wait()
        with self.assertRaises(OSError):
            sshcommand.read(process.pid)

    @unittest.skipUnless(shutil.which("ssh"), "needs ssh")
    def test_ssh_takes_the_commands(self):
        c = parse("ssh -F /dev/null -p 2222 -4 -A -o User=me -L 1:a:2 host")
        for argv in (c.files()[5:], c.terminal("/srv")):
            out = subprocess.run([argv[0], "-G", *argv[1:]], capture_output=True, text=True)
            self.assertEqual(out.returncode, 0, out.stderr)
            for line in ("host host", "user me", "port 2222", "clearallforwardings yes"):
                self.assertIn(line + "\n", out.stdout)


if __name__ == "__main__":
    unittest.main()
