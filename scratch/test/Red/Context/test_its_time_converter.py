#!/usr/bin/env python3

import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "support"))

from cpp_harness import build_cpp_test


class TestItsTimeConverter(unittest.TestCase):
    def test_converter_contract(self):
        root = Path(__file__).resolve().parents[4]
        integration = root / "scratch/vanetza_integration"
        with tempfile.TemporaryDirectory(prefix="its-time-converter-") as directory:
            binary = Path(directory) / "test_its_time_converter"
            build_cpp_test(
                root / "scratch/test/Red/Context/test_its_time_converter.cc",
                [
                    integration / "context/its_time/its_time_converter.cc",
                    integration / "context/its_time/its_start_time_parser.cc",
                ],
                ["-lvanetza_common"],
                binary,
                root,
            )
            result = subprocess.run(
                [str(binary)], cwd=root, text=True, capture_output=True, timeout=20
            )
            output = result.stdout + result.stderr
            self.assertEqual(result.returncode, 0, output)
            self.assertIn("ITS_TIME_CONVERTER=PASS", output)


if __name__ == "__main__":
    unittest.main(verbosity=2)
