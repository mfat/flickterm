#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""The File Browser plugin in a terminal that runs ssh. The server is this
computer: an sshd of the test's own, on a port of 127.0.0.1, that takes one
key and has its files in a throwaway folder.

    file_manager_ssh.py path/to/flickterm path/to/compiled/schemas path/to/source

Linux, on a display of its own (tests/run-headless.sh), with openssh-server
installed (it need not run). FILE_MANAGER_SHOTS: as in file_manager.py.
"""
from __future__ import annotations

import getpass
import json
import os
import shutil
import socket
import subprocess
import sys
import time

sys.dont_write_bytecode = True
from plugin_driver import Driver, can_run   # noqa: E402

PASSPHRASE = "open sesame"


def free_port() -> int:
    with socket.socket() as sock:
        sock.bind(("127.0.0.1", 0))
        return sock.getsockname()[1]


def main() -> int:
    if not can_run():
        return 77
    sshd = shutil.which("sshd", path=os.environ.get("PATH", "") + ":/usr/sbin:/usr/lib/ssh")
    if not sshd or not shutil.which("ssh-keygen"):
        print("skipped: needs sshd and ssh-keygen")
        return 77
    flickterm, schemas, source = sys.argv[1:4]
    driver = Driver("file-manager-ssh", flickterm, schemas, ["filemanager", "fmprobe"])
    home = driver.home
    here, server = os.path.join(home, "probe dir"), os.path.join(home, "server")
    folder, other = os.path.join(server, "web site"), os.path.join(server, "it's $HOME")
    for path in (os.path.join(here, "keys"), folder, other, os.path.join(home, "etc")):
        os.makedirs(path)
    open(os.path.join(folder, "on the server.txt"), "w").close()

    def keygen(path: str, passphrase: str) -> None:
        subprocess.run(["ssh-keygen", "-q", "-t", "ed25519", "-N", passphrase, "-f", path], check=True)

    etc, port = os.path.join(home, "etc"), free_port()
    keygen(os.path.join(etc, "host"), "")
    keygen(os.path.join(here, "keys", "work"), PASSPHRASE)
    with open(os.path.join(etc, "sshd_config"), "w") as file:
        file.write(f"""ListenAddress 127.0.0.1
Port {port}
HostKey {etc}/host
AuthorizedKeysFile "{here}/keys/work.pub"
AuthenticationMethods publickey
PidFile none
StrictModes no
UsePAM no
SetEnv HOME={server} SHELL=/bin/sh "PS1=$ "
Subsystem sftp internal-sftp -d {server}
""")
    with open(os.path.join(etc, "ssh_config"), "w") as file:
        file.write(f"""Host *
  UserKnownHostsFile {etc}/known_hosts
  StrictHostKeyChecking accept-new
  IdentitiesOnly yes
  IdentityAgent none
Host work
  HostName 127.0.0.1
  User {getpass.getuser()}
  LocalForward {free_port()} 127.0.0.1:1
""")
    if os.getuid() == 0:
        os.makedirs("/run/sshd", exist_ok=True)
    # The key's path is relative, the forwarded port is taken once ssh runs.
    says = f"printf \"\\033]7;file://far-away{folder.replace(' ', '%%20')}\\033\\\\\\\\logged-%s\" in; exec sleep 100"
    command = f"ssh -F ../etc/ssh_config -p {port} -i keys/work -L {free_port()}:127.0.0.1:1 work '{says}'"
    driver.env.update(PROBE_DIR=here, HOME=home, PWD=here, PROBE_SSH=json.dumps(
        {"command": command, "passphrase": PASSPHRASE, "folder": folder, "other": other, "home": server}))
    driver.env.pop("SSH_AUTH_SOCK", None)
    driver.add_plugin(os.path.join(source, "plugins", "filemanager"))
    driver.add_plugin(os.path.join(source, "tests", "plugin-py", "fmprobe"))
    driver.home = here   # it starts there
    log = open(os.path.join(home, "sshd.log"), "w+")
    daemon = subprocess.Popen([os.path.abspath(sshd), "-D", "-e", "-f", os.path.join(etc, "sshd_config")], stderr=log)
    try:
        deadline = time.monotonic() + 20
        while time.monotonic() < deadline and daemon.poll() is None:
            with socket.socket() as sock:
                if sock.connect_ex(("127.0.0.1", port)) == 0:
                    break
            time.sleep(0.05)
        else:
            raise RuntimeError("the SSH server did not start")
        with driver as d:
            d.wait_for("probe shown ssh\n", 60)
            if os.environ.get("FILE_MANAGER_SHOTS"):
                subprocess.run(["import", "-window", "root", os.path.join(os.environ["FILE_MANAGER_SHOTS"], "ssh.png")])
            open(os.path.join(home, "seen-ssh"), "w").close()
            d.probe()
            d.check("it logs that a server does not say its folder",
                    "File Browser: work does not say which folder its shell is in: opening the home folder" in d.log())
            d.check("and that a folder is not there", "File Browser: cannot open '/no/such/folder' on work:" in d.log())
            d.check("not for those that are", d.log().count("File Browser: cannot open") == 2)
            d.check("no errors", "Traceback" not in d.log())
            d.gsettings("set", "enabled-plugins", "['fmprobe']")
            d.check("it goes when turned off", d.happens("plugin filemanager: unloaded from a window\n"))
    finally:
        daemon.terminate()
        daemon.wait(10)
        if driver.failures:
            log.seek(0)
            print("sshd:\n" + log.read())
    return 1 if driver.failures else 0


if __name__ == "__main__":
    sys.exit(main())
