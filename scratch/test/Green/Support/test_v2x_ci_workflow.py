#!/usr/bin/env python3

import re
import unittest
from pathlib import Path


ROOT = Path(__file__).resolve().parents[4]
WORKFLOW = ROOT / ".github/workflows/v2x-ci.yml"


class TestV2xCiWorkflow(unittest.TestCase):
    def test_full_v2x_timeout_covers_clean_build_and_suite(self):
        workflow = WORKFLOW.read_text(encoding="utf-8")
        job = re.search(
            r"(?ms)^  full-v2x:\n(.*?)(?=^  [A-Za-z0-9_-]+:\n|\Z)",
            workflow,
        )
        self.assertIsNotNone(job, "full-v2x job is missing")

        timeout = re.search(
            r"(?m)^    timeout-minutes:\s*(\d+)\s*$",
            job.group(1),
        )
        self.assertIsNotNone(timeout, "full-v2x timeout is missing")
        self.assertGreaterEqual(
            int(timeout.group(1)),
            120,
            "full-v2x must allow a clean build plus the complete suite",
        )


if __name__ == "__main__":
    unittest.main(verbosity=2)
