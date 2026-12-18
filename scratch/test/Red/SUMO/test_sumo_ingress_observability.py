#!/usr/bin/env python3

"""Contract for observable and correctly classified SUMO UDP ingress."""

import unittest
from pathlib import Path


def find_repository_root(start):
    for candidate in (start.resolve(), *start.resolve().parents):
        if (
            (candidate / "ns3").is_file()
            and (candidate / "scratch" / "CMakeLists.txt").is_file()
        ):
            return candidate
    raise RuntimeError("Unable to locate ns-3 repository root.")


ROOT = find_repository_root(Path(__file__))

SOCKET_HEADER = (
    ROOT / "scratch/vanetza_integration/sumo_adapter/sumo_socket.h"
)
SOCKET_SOURCE = (
    ROOT / "scratch/vanetza_integration/sumo_adapter/sumo_socket.cc"
)
ADAPTER_HEADER = (
    ROOT / "scratch/vanetza_integration/sumo_adapter/sumo_adapter.h"
)
ADAPTER_SOURCE = (
    ROOT / "scratch/vanetza_integration/sumo_adapter/sumo_adapter.cc"
)


def function_body(source, signature):
    start = source.find(signature)
    if start < 0:
        raise AssertionError(f"Function not found: {signature}")

    opening = source.find("{", start)
    if opening < 0:
        raise AssertionError(f"Opening brace not found: {signature}")

    depth = 0
    for index in range(opening, len(source)):
        if source[index] == "{":
            depth += 1
        elif source[index] == "}":
            depth -= 1
            if depth == 0:
                return source[opening + 1:index]

    raise AssertionError(f"Unclosed function body: {signature}")


class TestSumoIngressObservability(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.socket_header = SOCKET_HEADER.read_text()
        cls.socket_source = SOCKET_SOURCE.read_text()
        cls.adapter_header = ADAPTER_HEADER.read_text()
        cls.adapter_source = ADAPTER_SOURCE.read_text()

        cls.poll_body = function_body(
            cls.adapter_source,
            "SumoAdapter::Poll()",
        )

    def test_receive_api_distinguishes_datagram_and_socket_conditions(self):
        self.assertIn("enum class SumoReceiveStatus", self.socket_header)
        self.assertIn("struct SumoReceiveResult", self.socket_header)

        enum_body = (
            self.socket_header
            .split("enum class SumoReceiveStatus", 1)[1]
            .split("};", 1)[0]
        )

        for status in (
            "Datagram",
            "WouldBlock",
            "Interrupted",
            "Error",
        ):
            with self.subTest(status=status):
                self.assertRegex(enum_body, rf"\b{status}\b")

        self.assertIn(
            "SumoReceiveResult Receive(",
            self.socket_header,
        )

    def test_socket_uses_recvmsg_and_reads_kernel_overflow_metadata(self):
        self.assertIn("::recvmsg(", self.socket_source)
        self.assertIn("MSG_DONTWAIT | MSG_TRUNC", self.socket_source)
        self.assertIn("SO_RXQ_OVFL", self.socket_source)
        self.assertIn("MSG_CTRUNC", self.socket_source)
        self.assertIn("CMSG_FIRSTHDR", self.socket_source)
        self.assertIn("CMSG_NXTHDR", self.socket_source)

    def test_poll_classifies_receive_statuses_independently(self):
        for status in (
            "Datagram",
            "WouldBlock",
            "Interrupted",
            "Error",
        ):
            with self.subTest(status=status):
                self.assertIn(
                    f"SumoReceiveStatus::{status}",
                    self.poll_body,
                )

        self.assertNotIn(
            "bytes <= 0",
            self.poll_body,
            "A zero-length UDP datagram must not terminate queue draining.",
        )

    def test_zero_length_datagrams_are_counted_separately(self):
        self.assertIn(
            "zeroLengthDatagrams",
            self.adapter_header + self.adapter_source,
        )
        self.assertIn(
            "bytes == 0",
            self.poll_body,
        )

    def test_parser_rejections_are_counted_by_message_type(self):
        expected_counters = (
            "sumoStepEndRejected",
            "tlsMarkerRejected",
            "tlsStateRejected",
            "denmRejected",
            "personRejected",
            "vehicleRemovalRejected",
            "vehicleRejected",
        )

        source = self.adapter_header + self.adapter_source

        for counter in expected_counters:
            with self.subTest(counter=counter):
                self.assertIn(counter, source)

    def test_receive_and_overflow_counters_are_exposed(self):
        expected_counters = (
            "datagramsReceived",
            "wouldBlock",
            "interrupted",
            "receiveErrors",
            "truncatedDatagrams",
            "controlTruncatedDatagrams",
            "senderRejected",
            "rxQueueOverflowSamples",
            "kernelQueueDrops",
        )

        source = self.adapter_header + self.adapter_source

        for counter in expected_counters:
            with self.subTest(counter=counter):
                self.assertIn(counter, source)

    def test_adapter_emits_aggregate_ingress_summary(self):
        self.assertIn(
            "INGRESS_SUMMARY",
            self.adapter_source,
        )
        self.assertIn(
            "kernelQueueDrops",
            self.adapter_source,
        )


if __name__ == "__main__":
    unittest.main(verbosity=2)
