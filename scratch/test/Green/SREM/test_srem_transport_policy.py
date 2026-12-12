import unittest
from pathlib import Path


class SremTransportPolicyTests(unittest.TestCase):
    def test_transport_contract_isolated(self):
        root = Path(__file__).resolve().parents[4]
        policy = (root / "scratch/vanetza_integration/srem/transport/srem_transport_policy.h").read_text()
        self.assertIn("kSremBtpPort = 2007", policy)
        self.assertIn("kSremItsAid = 140", policy)
        self.assertIn("BtpTransportType::SHB", policy)
        runtime = (root / "scratch/vanetza_integration/vanetza_runtime/vanetza_runtime.cc").read_text()
        self.assertIn("SetBtpRxHandler(", runtime)
        self.assertIn("kSremBtpPort", runtime)


if __name__ == "__main__":
    unittest.main()
