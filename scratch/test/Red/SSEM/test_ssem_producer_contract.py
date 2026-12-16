#!/usr/bin/env python3

"""RED contract for the production SSEM producer (SREM response path)."""

import unittest
from pathlib import Path


ROOT = Path(__file__).resolve().parents[4]
INTEGRATION = ROOT / "scratch/vanetza_integration"
SSEM = INTEGRATION / "ssem"
PACKET_TYPES_H = INTEGRATION / "context/packet/packet_types.h"
PACKET_TYPES_CC = INTEGRATION / "context/packet/packet_types.cc"
CMAKE = ROOT / "scratch/CMakeLists.txt"


class TestSsemProducerContract(unittest.TestCase):

    @classmethod
    def setUpClass(cls):
        cls.gateway = (SSEM / "transport/ssem_transport_gateway.h").read_text()
        cls.service_h = (SSEM / "service/ssem_service.h").read_text()
        cls.service_cc = (SSEM / "service/ssem_service.cc").read_text()
        cls.builder_h = (
            SSEM / "correlation/srem_ssem_status_builder.h"
        ).read_text()
        cls.builder_cc = (
            SSEM / "correlation/srem_ssem_status_builder.cc"
        ).read_text()
        cls.packet_h = PACKET_TYPES_H.read_text()
        cls.packet_cc = PACKET_TYPES_CC.read_text()
        cls.cmake = CMAKE.read_text()

    def test_ssem_payload_type_is_classified(self):
        self.assertIn("SSEM", self.packet_h)
        self.assertIn("case PayloadType::SSEM", self.packet_cc)
        self.assertIn('return "SSEM"', self.packet_cc)

    def test_transport_gateway_uses_ssem_policy(self):
        self.assertIn("class SsemTransportGateway", self.gateway)
        self.assertIn("MakeSsemBtpRequest()", self.gateway)
        self.assertIn("bool Submit(", self.gateway)
        self.assertIn("kSsemBtpPort", self.gateway)

    def test_service_encodes_and_submits(self):
        self.assertIn("class SsemService", self.service_h)
        self.assertIn("SsemService::Send", self.service_cc)
        self.assertIn("VanetzaSsemCodec::Encode", self.service_cc)
        self.assertIn("SetPacketContextTxBtpMetadata", self.service_cc)
        self.assertIn("PayloadType::SSEM", self.service_cc)

    def test_status_builder_preserves_correlation_key(self):
        for token in (
            "intersectionId",
            "requesterStationId",
            "requestId",
            "requestSequence",
            "statusSequence",
            "SsemResponseStatus::Granted",
        ):
            with self.subTest(token=token):
                self.assertIn(token, self.builder_cc)

    def test_build_objects_linked_into_production(self):
        for source in (
            "ssem_transport_gateway",
            "ssem_service.cc",
            "srem_ssem_status_builder.cc",
        ):
            with self.subTest(source=source):
                self.assertIn(source, self.cmake)


if __name__ == "__main__":
    unittest.main(verbosity=2)
