#!/usr/bin/env python3

"""Contract for the dedicated SREM V3 verifier (AID 140)."""

import unittest
from pathlib import Path


ROOT = Path(__file__).resolve().parents[4]
BASE = ROOT / "scratch/vanetza_integration/wrappers/vanetza/security"
VERIFY_HEADER = BASE / "denm_v3_verify_service.h"
VERIFY_SOURCE = BASE / "denm_v3_verify_service.cc"
DISPATCH_SOURCE = BASE / "v2x_v3_verify_service.cc"
DISPATCH_HEADER = BASE / "v2x_v3_verify_service.h"


class TestSremV3VerifyContract(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.verify_header = VERIFY_HEADER.read_text()
        cls.verify_source = VERIFY_SOURCE.read_text()
        cls.dispatch_source = DISPATCH_SOURCE.read_text()
        cls.dispatch_header = DISPATCH_HEADER.read_text()

    def test_dedicated_profile_restricts_aid(self):
        self.assertIn("Srem", self.verify_header)
        self.assertIn(
            "profile == DenmV3VerifyProfile::Srem && aid == 140",
            self.verify_source,
        )
        self.assertIn('"SREM_V3"', self.verify_source)
        self.assertIn('"srem_pki_not_configured"', self.verify_source)

    def test_dispatch_never_uses_another_profile_for_aid_140(self):
        self.assertIn("m_sremVerifier", self.dispatch_header)
        self.assertIn(
            "DenmV3VerifyProfile::Srem",
            self.dispatch_source,
        )
        case = self.dispatch_source.find(
            "case V2xV3SecurityProfile::SremVehicle:"
        )
        self.assertGreaterEqual(case, 0)
        self.assertLess(
            case,
            self.dispatch_source.find("case V2xV3SecurityProfile::Unsupported:"),
        )
        self.assertIn(
            "return m_sremVerifier->verify(request);",
            self.dispatch_source[case:case + 400],
        )
        self.assertNotIn(
            "return m_vehicleVerifier->verify(request);",
            self.dispatch_source[case:case + 400],
        )


if __name__ == "__main__":
    unittest.main(verbosity=2)
