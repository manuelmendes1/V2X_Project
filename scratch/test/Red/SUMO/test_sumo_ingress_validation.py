#!/usr/bin/env python3

"""Contract for fail-closed SUMO UDP ingress validation."""

import unittest
from pathlib import Path


ROOT = Path(__file__).resolve().parents[4]
HEADER = (
    ROOT / "scratch/vanetza_integration/sumo_adapter/sumo_socket.h"
)
SOCKET = (
    ROOT / "scratch/vanetza_integration/sumo_adapter/sumo_socket.cc"
)
ADAPTER = (
    ROOT / "scratch/vanetza_integration/sumo_adapter/sumo_adapter.cc"
)


class TestSumoIngressValidation(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.header = HEADER.read_text()
        cls.socket = SOCKET.read_text()
        cls.adapter = ADAPTER.read_text()

    def test_socket_exposes_sender_allowlist(self):
        self.assertIn("IsAllowedSender(", self.header)
        self.assertIn(
            "sender.sin_addr.s_addr == expectedPeer.sin_addr.s_addr",
            self.socket,
        )
        self.assertNotIn(
            "sender.sin_port == expectedPeer.sin_port",
            self.socket,
        )

    def test_receive_detects_truncated_datagrams(self):
        self.assertIn("MSG_DONTWAIT | MSG_TRUNC", self.socket)

    def test_adapter_rejects_untrusted_and_oversized_datagrams(self):
        self.assertIn(
            "!SumoSocket::IsAllowedSender(sender, m_sumoAddr)",
            self.adapter,
        )
        self.assertIn('"SENDER_REJECTED"', self.adapter)
        self.assertIn('"DATAGRAM_TRUNCATED"', self.adapter)
        self.assertIn(
            "static_cast<std::size_t>(bytes) > sizeof(buffer) - 1",
            self.adapter,
        )


if __name__ == "__main__":
    unittest.main(verbosity=2)
