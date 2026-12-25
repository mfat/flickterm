# SPDX-License-Identifier: GPL-3.0-or-later
"""How a running ssh was started, and the commands to reach the same server
again: for its files, and for a shell in one of its folders."""

import os
import shlex
from dataclasses import dataclass, field

# ssh's options (its getopt string), by what becomes of them.
# Where and how to log in: kept.
LOGIN = "46CKk"
LOGIN_VALUE = "BFIJPSbcilmop"
# For a shell: kept for a terminal, not for files.
SHELL = "AXYax"
SHELL_VALUE = "e"
# Of that one session: port forwarding (the ports are taken), running
# without a terminal or a shell, logging.
DROPPED = "12GMNTVfgnqstvy"
DROPPED_VALUE = "DELOQRWw"
# The same, as settings given with -o.
DROPPED_SETTINGS = {
    "clearallforwardings", "controlmaster", "controlpersist", "dynamicforward", "exitonforwardfailure",
    "forkafterauthentication", "localcommand", "localforward", "loglevel", "permitlocalcommand", "remotecommand",
    "remoteforward", "requesttty", "sessiontype", "stdinnull", "tunnel", "tunneldevice",
}
# First, as ssh takes the first value it finds: also over ~/.ssh/config.
# An open shared connection is used, but none is made.
OURS = ["-o", "ClearAllForwardings=yes", "-o", "RemoteCommand=none", "-o", "PermitLocalCommand=no",
        "-o", "ControlMaster=no"]
KEEP_ALIVE = ["-o", "ConnectTimeout=15", "-o", "ServerAliveInterval=15", "-o", "ServerAliveCountMax=3"]
# From the program's environment, which can differ from Flickterm's.
ENVIRONMENT = ("SSH_AUTH_SOCK", "KRB5CCNAME")


class UnknownCommand(ValueError):
    """Not a command line this understands: better to ask than to guess."""


@dataclass
class SshCommand:
    destination: str
    login: list = field(default_factory=list)
    shell: list = field(default_factory=list)
    user: str = ""
    port: int = 0
    program: str = "ssh"
    folder: str = "/"
    environment: dict = field(default_factory=dict)

    def files(self):
        """For SFTP. In the folder ssh was started in: paths can be relative."""
        return ["/bin/sh", "-c", 'cd "$1" 2>/dev/null; shift; exec "$@"', "sh", self.folder,
                self.program, *OURS, "-o", "RequestTTY=no", *self.login, *KEEP_ALIVE, "-s", self.destination, "sftp"]

    def terminal(self, path):
        """For a shell in @path there. To be run in the folder too."""
        return [self.program, *OURS, *self.login, *self.shell, "-t", self.destination, shell_in(path)]


def shell_in(path):
    # What sh, csh and fish all understand.
    return f"cd {shlex.quote(path)}; exec $SHELL -l"


def parse(argv):
    """An SshCommand from ssh's arguments, with its name first."""
    command = SshCommand("")
    words = list(argv[1:])
    while words:
        word = words.pop(0)
        if word == "--" and not command.destination:
            if words:
                command.destination = words.pop(0)
            continue
        if len(word) < 2 or not word.startswith("-") or word == "--":
            if command.destination:
                break   # what it runs there
            command.destination = word
            continue
        letters = word[1:]
        while letters:
            letter, letters = letters[0], letters[1:]
            if letter in LOGIN:
                command.login.append("-" + letter)
            elif letter in SHELL:
                command.shell.append("-" + letter)
            elif letter in LOGIN_VALUE + SHELL_VALUE + DROPPED_VALUE:
                if not letters and not words:
                    raise UnknownCommand(f"-{letter} without a value")
                value, letters = letters or words.pop(0), ""
                keep_value(command, letter, value)
            elif letter not in DROPPED:
                raise UnknownCommand(f"-{letter}")
    if not command.destination or command.destination.startswith("-"):
        raise UnknownCommand("no server")
    return command


def keep_value(command, letter, value):
    if letter in DROPPED_VALUE:
        return
    if letter == "o":
        name = value.strip().replace("=", " ").split(None, 1)[:1]
        if name and name[0].lower() in DROPPED_SETTINGS:
            return
    # ssh takes the first of each.
    if letter == "l" and not command.user:
        command.user = value
    if letter == "p" and not command.port:
        if not value.isdigit():
            raise UnknownCommand("-p")
        command.port = int(value)
    (command.shell if letter in SHELL_VALUE else command.login).extend(["-" + letter, value])


def read(pid):
    """The SshCommand of a running ssh; OSError if it is gone."""
    with open(f"/proc/{pid}/cmdline", "rb") as file:
        argv = [os.fsdecode(word) for word in file.read().split(b"\0")[:-1]]
    if not argv or os.path.basename(argv[0]) != "ssh":
        raise UnknownCommand("not ssh")
    command = parse(argv)
    command.folder = os.readlink(f"/proc/{pid}/cwd")
    program = os.readlink(f"/proc/{pid}/exe")
    if os.path.basename(program) == "ssh" and os.access(program, os.X_OK):
        command.program = program
    with open(f"/proc/{pid}/environ", "rb") as file:
        for entry in file.read().split(b"\0"):
            name, _, value = os.fsdecode(entry).partition("=")
            if name in ENVIRONMENT:
                command.environment[name] = value
    return command
