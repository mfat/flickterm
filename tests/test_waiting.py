#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""A wait that times out ends the test, and no test ignores the answer of
those that only say whether something came."""
from __future__ import annotations

import ast
import os
import sys
import tempfile
import unittest

sys.dont_write_bytecode = True
from waiting import Log, TimedOut, happens, wait_for   # noqa: E402

ASKS = {"happens", "follows", "takes_input", "finds"}


def ignored(source: str) -> list[int]:
    """The lines that ask whether something happens, and do not use the answer."""
    lines = []
    for node in ast.walk(ast.parse(source)):
        if isinstance(node, ast.Expr) and isinstance(node.value, ast.Call):
            called = node.value.func
            if getattr(called, "attr", getattr(called, "id", "")) in ASKS:
                lines.append(node.lineno)
    return lines


class Waiting(unittest.TestCase):
    def test_a_timeout_raises(self):
        with self.assertRaises(TimedOut):
            wait_for(lambda: False, 0.1)
        self.assertIs(happens(lambda: False, 0.1), False)
        wait_for(lambda: True, 0.1)
        self.assertIs(happens(lambda: True, 0.1), True)

    def test_the_log(self):
        # Not a NamedTemporaryFile: Windows does not open one a second time.
        with tempfile.TemporaryDirectory() as folder, open(os.path.join(folder, "log"), "w") as file:
            says, write = Log(file.name), lambda: print("bell", file=file, flush=True)
            with self.assertRaisesRegex(TimedOut, "'bell'"):
                says.wait("bell", 0.1)
            says.then("bell", write, 0.1)
            says.wait("bell", 0.1)
            # Once more, not the one from before.
            with self.assertRaises(TimedOut):
                says.then("bell", lambda: None, 0.1)
            self.assertFalse(says.follows("bell", lambda: None, 0.1))
            self.assertTrue(says.follows("bell", write, 0.1))

    def test_no_answer_is_ignored(self):
        self.assertEqual(ignored("happens(x)\nok = happens(x)\nd.says.follows(x, y)\n"), [1, 3])
        folder = os.path.dirname(os.path.abspath(__file__))
        for name in sorted(os.listdir(folder)):
            if name.endswith(".py"):
                with open(os.path.join(folder, name), encoding="utf-8") as file:
                    self.assertEqual(ignored(file.read()), [], f"{name}: use wait_for(), wait() or then()")


if __name__ == "__main__":
    unittest.main()
