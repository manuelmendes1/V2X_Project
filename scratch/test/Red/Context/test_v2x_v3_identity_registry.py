#!/usr/bin/env python3

import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "support"))

from cpp_harness import build_cpp_test


class TestV2xV3IdentityRegistry(unittest.TestCase):
    def test_registry_contract(self):
        root = Path(__file__).resolve().parents[4]
        integration = root / "scratch/vanetza_integration"
        with tempfile.TemporaryDirectory(prefix="v2x-identity-registry-") as directory:
            binary = Path(directory) / "test_v2x_v3_identity_registry"
            build_cpp_test(
                root / "scratch/test/Red/Context/test_v2x_v3_identity_registry.cc",
                [
                    integration / "context/its_station_identity/v2x_v3_identity_registry.cc",
                    integration / "wrappers/vanetza/security/v2x_v3_certificate_id.cc",
                    integration / "context/packet/packet_context.cc",
                    integration / "context/packet/packet_payload.cc",
                    integration / "context/packet/packet_types.cc",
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
            self.assertIn("V2X_V3_IDENTITY_REGISTRY=PASS", output)


if __name__ == "__main__":
    unittest.main(verbosity=2)
