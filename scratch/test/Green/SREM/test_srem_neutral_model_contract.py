import unittest
from pathlib import Path


class SremNeutralModelTests(unittest.TestCase):
    def test_neutral_model_has_no_asn_or_traci_dependencies(self):
        root = Path(__file__).resolve().parents[4]
        model = (root / "scratch/vanetza_integration/srem/types/srem_message.h").read_text()
        self.assertIn("enum class SremRequestType", model)
        self.assertIn("SremRequestPackage", model)
        self.assertIn("SremRequestor", model)
        self.assertNotIn("vanetza/asn1", model)
        self.assertNotIn("TraCI", model)


if __name__ == "__main__":
    unittest.main()
