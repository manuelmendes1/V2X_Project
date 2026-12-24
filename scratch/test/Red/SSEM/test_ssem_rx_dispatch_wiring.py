#!/usr/bin/env python3

"""Contract for the isolated SSEM BTP 2008 RX dispatch in the runtime."""

import unittest
from pathlib import Path


ROOT = Path(__file__).resolve().parents[4]
RUNTIME = (
    ROOT / "scratch/vanetza_integration/vanetza_runtime/vanetza_runtime.cc"
)
POLICY = (
    ROOT / "scratch/vanetza_integration/ssem/transport/ssem_transport_policy.h"
)
GATEWAY = (
    ROOT / "scratch/vanetza_integration/ssem/transport/ssem_transport_gateway.h"
)
PIPELINE = (
    ROOT / "scratch/vanetza_integration/ssem/rx/ssem_rx_pipeline.h"
)
CMAKE = ROOT / "scratch/CMakeLists.txt"


class TestSsemRxDispatchWiring(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.runtime = RUNTIME.read_text()
        cls.policy = POLICY.read_text()
        cls.gateway = GATEWAY.read_text()
        cls.pipeline = PIPELINE.read_text()
        cls.cmake = CMAKE.read_text()

    def test_ssem_handler_uses_dedicated_port_and_aid(self):
        self.assertIn("kSsemBtpPort = 2008", self.policy)
        self.assertIn("kSsemItsAid = 637", self.policy)
        self.assertIn("kSsemBtpPort == 2008", self.gateway)
        self.assertIn("m_geonet->SetBtpRxHandler(", self.runtime)
        self.assertIn("kSsemBtpPort,", self.runtime)
        self.assertIn("SSEM_RX_DISPATCH", self.runtime)
        self.assertIn("SsemRxPipeline::Process(", self.runtime)
        print("SSEM_RX_DISPATCH=PASS", flush=True)

    def test_existing_btp_handlers_are_preserved(self):
        self.assertIn("SetBtpRxHandler(\n        2001,", self.runtime)
        self.assertIn("SetBtpRxHandler(\n    2002,", self.runtime)
        self.assertIn("SetBtpRxHandler(\n        kCpmBtpPort,", self.runtime)
        self.assertIn("SetBtpRxHandler(\n        2004,", self.runtime)
        self.assertIn("SetBtpRxHandler(\n        kSremBtpPort,", self.runtime)
        self.assertIn("SetBtpRxHandler(\n        kVamBtpPort,", self.runtime)
        self.assertGreaterEqual(
            self.runtime.count("m_geonet->SetBtpRxHandler("),
            7,
        )

    def test_pipeline_is_linked_into_production(self):
        self.assertIn("class SsemRxPipeline", self.pipeline)
        self.assertIn("vanetza_ssem_obj", self.cmake)
        self.assertIn("ssem/rx/ssem_rx_pipeline.cc", self.cmake)


if __name__ == "__main__":
    unittest.main(verbosity=2)
