#!/usr/bin/env python3

"""RED contract for the SREM -> SSEM responder inside VanetzaRuntime."""

import unittest
from pathlib import Path


ROOT = Path(__file__).resolve().parents[4]
RUNTIME_H = (
    ROOT / "scratch/vanetza_integration/vanetza_runtime/vanetza_runtime.h"
)
RUNTIME_CC = (
    ROOT / "scratch/vanetza_integration/vanetza_runtime/vanetza_runtime.cc"
)


class TestSsemResponderWiring(unittest.TestCase):

    @classmethod
    def setUpClass(cls):
        cls.header = RUNTIME_H.read_text()
        cls.source = RUNTIME_CC.read_text()

    def test_responder_is_opt_in(self):
        self.assertIn("SetSsemResponderEnabled", self.header)
        self.assertIn("SsemResponderEnabled", self.header)
        self.assertIn("m_ssemResponderEnabled = false", self.header)

    def test_srem_consumer_has_responder_hook(self):
        self.assertIn("class SremRuntimeConsumer", self.source)
        self.assertIn("Responder", self.source)
        self.assertIn("RespondWithSsem", self.source)
        self.assertIn("SremSsemStatusBuilder", self.source)

    def test_responder_uses_production_send_path(self):
        self.assertIn("SsemService::Send", self.source)
        self.assertIn("SsemTransportGateway", self.source)
        self.assertIn("SendBtpB(", self.source)
        self.assertIn("SSEM_RESPONSE", self.source)

    def test_response_sequence_is_bounded(self):
        self.assertIn("m_ssemStatusSequence", self.header)
        self.assertIn("statusSequence", self.source)


if __name__ == "__main__":
    unittest.main(verbosity=2)
