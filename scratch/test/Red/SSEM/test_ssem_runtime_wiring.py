#!/usr/bin/env python3

"""Contract for the SSEM BTP 2008 receive boundary in the production runtime."""

import unittest
from pathlib import Path


ROOT = Path(__file__).resolve().parents[4]
RUNTIME = (
    ROOT / "scratch/vanetza_integration/vanetza_runtime/vanetza_runtime.cc"
)
TYPES = (
    ROOT / "scratch/vanetza_integration/ssem/types/ssem_message.h"
)
POLICY = (
    ROOT / "scratch/vanetza_integration/ssem/transport/ssem_transport_policy.h"
)
CMAKE = ROOT / "scratch/CMakeLists.txt"


class TestSsemRuntimeWiring(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.runtime = RUNTIME.read_text()
        cls.types = TYPES.read_text()
        cls.policy = POLICY.read_text()
        cls.cmake = CMAKE.read_text()

    def test_consumer_contract(self):
        self.assertIn("class ISsemStatusConsumer", self.types)
        self.assertIn("struct SsemReceiveMetadata", self.types)
        self.assertIn("class SsemRuntimeConsumer", self.runtime)
        self.assertIn("OnSsem(", self.runtime)

    def test_handler_registered_for_port_2008(self):
        self.assertIn("kSsemBtpPort = 2008", self.policy)
        self.assertIn("kSsemItsAid = 637", self.policy)
        self.assertIn("m_geonet->SetBtpRxHandler(", self.runtime)
        self.assertIn("kSsemBtpPort,", self.runtime)
        self.assertIn("SSEM_RX_DISPATCH", self.runtime)
        self.assertIn("VanetzaSsemCodec::Decode", self.runtime)
        self.assertIn("ssem_decode_failed", self.runtime)

    def test_codec_linked_into_production(self):
        self.assertIn("vanetza_ssem_obj", self.cmake)
        self.assertIn("vanetza_ssem_codec.cc", self.cmake)


if __name__ == "__main__":
    unittest.main(verbosity=2)
