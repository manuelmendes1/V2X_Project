#!/usr/bin/env python3

import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "support"))

from cpp_harness import build_cpp_test


class TestV2xV3CertificateId(unittest.TestCase):
    def test_canonical_hex_conversion(self):
        root = Path(__file__).resolve().parents[4]
        integration = root / "scratch/vanetza_integration"
        with tempfile.TemporaryDirectory(prefix="v2x-certificate-id-") as directory:
            binary = Path(directory) / "test_v2x_v3_certificate_id"
            build_cpp_test(
                root / "scratch/test/Red/Context/test_v2x_v3_certificate_id.cc",
                [
                    integration / "wrappers/vanetza/security/v2x_v3_certificate_id.cc"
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
            self.assertIn("V2X_V3_CERTIFICATE_ID=PASS", output)


if __name__ == "__main__":
    unittest.main(verbosity=2)
