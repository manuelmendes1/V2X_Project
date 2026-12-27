import unittest
from pathlib import Path


class SremPkiFixtureTests(unittest.TestCase):
    def test_pki_issuer_has_vehicle_srem_profile(self):
        root = Path(__file__).resolve().parents[4]
        source = (root / "scratch/test/support/v3_pki_issuer/main.cpp").read_text()
        self.assertIn("vehicle-srem", source)
        self.assertIn("kSremAid", source)


if __name__ == "__main__":
    unittest.main()
