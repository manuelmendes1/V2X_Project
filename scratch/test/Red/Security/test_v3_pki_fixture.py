#!/usr/bin/env python3

from pathlib import Path
import re
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "support"))

from pki_fixture import certificate_map, temporary_pki


class TestV3PkiFixture(unittest.TestCase):
    def test_temporary_vehicle_run_is_complete_and_cleaned(self):
        with tempfile.TemporaryDirectory(prefix="v2x-fixture-test-") as tmp:
            with temporary_pki("vehicle-dual-aid", vehicles=2) as run:
                self.assertTrue(run.is_dir())
                self.assertTrue((run / "revocation/crl.oer").is_file())
                self.assertTrue((run / "manifest.txt").is_file())
                mapping = certificate_map(run)
                self.assertTrue(mapping.is_file())
                self.assertEqual(len(mapping.read_text(encoding="utf-8").splitlines()), 2)
                captured = run
            self.assertFalse(captured.exists())

    def test_temporary_revoking_run_is_created(self):
        with temporary_pki("spatem-rsu", revoke_aa=True) as run:
            self.assertTrue((run / "ns3-runtime/spatem-root.cert").is_file())
            self.assertTrue((run / "revocation/crl.oer").is_file())

    def test_temporary_pki_honors_crl_validity(self):
        with temporary_pki("vehicle-dual-aid", crl_validity_seconds=120) as run:
            manifest = (run / "manifest.txt").read_text(encoding="utf-8")
            self.assertIn("crl_validity_seconds=120", manifest)
            this_update = re.search(r"^crl_this_update=(\d+)$", manifest, re.MULTILINE)
            next_update = re.search(r"^crl_next_update=(\d+)$", manifest, re.MULTILINE)
            self.assertIsNotNone(this_update)
            self.assertIsNotNone(next_update)
            self.assertEqual(int(next_update.group(1)) - int(this_update.group(1)), 120)


if __name__ == "__main__":
    unittest.main(verbosity=2)
