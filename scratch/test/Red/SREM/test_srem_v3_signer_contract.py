#!/usr/bin/env python3

"""Contract for per-AID V3 signing authorization of SREM (AID 140)."""

import unittest
from pathlib import Path


ROOT = Path(__file__).resolve().parents[4]
SIGN_HEADER = (
    ROOT / "scratch/vanetza_integration/wrappers/vanetza/security/"
    "denm_v3_sign_service.h"
)
SIGN_SOURCE = (
    ROOT / "scratch/vanetza_integration/wrappers/vanetza/security/"
    "denm_v3_sign_service.cc"
)


class TestSremV3SignerContract(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.header = SIGN_HEADER.read_text()
        cls.source = SIGN_SOURCE.read_text()

    def test_srem_aid_is_explicit(self):
        self.assertIn("kSremItsAid = 140", self.source)

    def test_ticket_authorization_is_per_application(self):
        self.assertIn("bool m_sremAuthorized = false;", self.header)
        self.assertIn("const bool sremAuthorized = validFor(kSremItsAid);",
                      self.source)
        self.assertIn("m_sremAuthorized = sremAuthorized;", self.source)
        self.assertIn("request.its_aid != kSremItsAid", self.source)

    def test_srem_signer_does_not_fall_back_to_vam(self):
        self.assertIn(': m_sremAuthorized;', self.source)
        self.assertIn(': "SREM";', self.source)


if __name__ == "__main__":
    unittest.main(verbosity=2)
