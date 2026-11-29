#!/usr/bin/env python3

from pathlib import Path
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


if __name__ == "__main__":
    unittest.main(verbosity=2)
