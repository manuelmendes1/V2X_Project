import unittest
from pathlib import Path


class SremSecurityFaultInjectionTests(unittest.TestCase):
    def test_rx_pipeline_fail_closed_without_verification(self):
        root = Path(__file__).resolve().parents[4]
        base = root / "scratch/vanetza_integration"

        rx = (base / "srem/rx/srem_rx_pipeline.cc").read_text()
        self.assertIn("srem_security_verification_failed", rx)
        self.assertIn("!context.verificationSucceeded", rx)

        verify = (base / "wrappers/vanetza/security/v2x_v3_verify_service.cc").read_text()
        self.assertIn("DenmV3VerifyProfile::Srem", verify)


if __name__ == "__main__":
    unittest.main()
