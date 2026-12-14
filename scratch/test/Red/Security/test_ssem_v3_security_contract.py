#!/usr/bin/env python3

"""Contract for SSEM AID 637 in the shared V3 sign/verify services."""

import unittest
from pathlib import Path


BASE = (
    Path(__file__).resolve().parents[4]
    / "scratch/vanetza_integration/wrappers/vanetza/security"
)


class TestSsemV3SecurityContract(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.profile = (BASE / "v2x_v3_security_profile.h").read_text()
        cls.sign_header = (BASE / "denm_v3_sign_service.h").read_text()
        cls.sign_source = (BASE / "denm_v3_sign_service.cc").read_text()
        cls.verify_header = (BASE / "denm_v3_verify_service.h").read_text()
        cls.verify_source = (BASE / "denm_v3_verify_service.cc").read_text()
        cls.dispatch = (BASE / "v2x_v3_verify_service.cc").read_text()

    def test_aid_637_is_classified(self):
        self.assertIn("case 637:", self.profile)
        self.assertIn("V2xV3SecurityProfile::SsemVehicle", self.profile)

    def test_signer_authorizes_aid_637_per_ticket(self):
        self.assertIn("kSsemItsAid = 637", self.sign_source)
        self.assertIn("bool m_ssemAuthorized = false;", self.sign_header)
        self.assertIn("validFor(kSsemItsAid)", self.sign_source)
        self.assertIn(': "SSEM";', self.sign_source)

    def test_verifier_has_dedicated_ssem_profile(self):
        self.assertIn("Ssem", self.verify_header)
        self.assertIn(
            "profile == DenmV3VerifyProfile::Ssem && aid == 637",
            self.verify_source,
        )
        self.assertIn('"ssem_pki_not_configured"', self.verify_source)
        self.assertIn("m_ssemVerifier", self.dispatch)
        self.assertIn(
            "return m_ssemVerifier->verify(request);",
            self.dispatch,
        )


if __name__ == "__main__":
    unittest.main(verbosity=2)
