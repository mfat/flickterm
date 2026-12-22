#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""ci_complete.py reports what is missing. No display needed."""
from __future__ import annotations

import sys
import unittest

from ci_complete import TESTS, TOOLS, problems_after, problems_before, short


class CompleteTest(unittest.TestCase):
    def test_all_there(self):
        self.assertEqual(problems_before(sorted(TESTS), lambda tool: True), [])
        self.assertEqual(problems_after(dict.fromkeys(TESTS, "OK")), [])

    def test_missing_tool(self):
        self.assertIn("xclip", TOOLS)
        self.assertEqual(problems_before(sorted(TESTS), lambda tool: tool != "xclip"), ["tool not installed: xclip"])

    def test_unregistered_and_unlisted(self):
        problems = problems_before(sorted(TESTS - {"paste"} | {"new"}), lambda tool: True)
        self.assertEqual(problems, ["test not registered: paste", "test not listed in ci_complete.py: new"])

    def test_skipped_and_not_run(self):
        results = dict.fromkeys(TESTS - {"focus"}, "OK") | {"paste": "SKIP"}
        self.assertEqual(problems_after(results), ["test did not run: focus", "test paste: SKIP"])

    def test_names(self):
        self.assertEqual(short("flickterm:gui / paste"), "paste")
        self.assertEqual(short("gui - flickterm:paste"), "paste")
        self.assertEqual(short("flickterm / theme"), "theme")
        self.assertEqual(short("paste"), "paste")


if __name__ == "__main__":
    sys.exit(unittest.main())
