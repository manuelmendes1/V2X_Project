import json
import unittest

from v2x_analyzer.metrics.srem import compute
from v2x_analyzer.parser import LogEntry, ParseStats
from v2x_analyzer.report import build_report, render_json, render_text


def event(module, name, **kwargs):
    return LogEntry(
        step=1,
        t=None,
        level="INFO",
        module=module,
        event=name,
        veh="",
        node=kwargs.get("node", 1),
        station=kwargs.get("station", 9001),
        seq=1,
        pkt=kwargs.get("pkt", 1),
        veh_pkt=None,
        pipe_step=None,
        pipe_stage=None,
        result=kwargs.get("result"),
        duration=None,
        payload_type=kwargs.get("payload_type"),
        payload_size=kwargs.get("payload_size"),
        msg=kwargs.get("msg", ""),
        line_no=1,
        source_file="fixture.log",
        reason_field=kwargs.get("reason_field"),
    )


class TestSremMetrics(unittest.TestCase):
    def test_counts_events_payload_and_failures(self):
        entries = [
            event(
                "SREM",
                "SREM_ENCODE_OK",
                payload_type="SREM",
                msg="request_count=1 encoded_bytes=24",
            ),
            event(
                "TX",
                "TX_COMPLETE",
                pkt=1,
                node=1,
                station=9001,
                payload_type="SREM",
                result="OK",
            ),
            event(
                "SREM",
                "SREM_RX_DISPATCH",
                pkt=2,
                node=2,
                station=9002,
                payload_type="SREM",
                msg="payload=24",
            ),
            event(
                "SREM",
                "SREM_DECODE_OK",
                pkt=2,
                node=2,
                station=9002,
                payload_type="SREM",
                msg="request_count=1 new_request_count=1",
            ),
            event(
                "SREM",
                "SREM_RX_DELIVER_OK",
                pkt=2,
                node=2,
                station=9002,
                payload_type="SREM",
                result="OK",
            ),
            event(
                "SREM",
                "SREM_SSP_DENIED",
                pkt=None,
                reason_field="srem_ssp_not_authorized",
            ),
        ]
        metrics = compute(entries)
        self.assertEqual(metrics.payload_packets, 2)
        self.assertEqual(metrics.messages, 2)
        self.assertEqual(metrics.requests, 2)
        self.assertEqual(metrics.delivered, 1)
        self.assertEqual(metrics.rejected, 1)
        self.assertEqual(metrics.events["SREM_ENCODE_OK"], 1)
        self.assertEqual(metrics.events["SREM_SSP_DENIED"], 1)

    def test_report_exposes_srem_in_text_and_json(self):
        entries = [
            event(
                "SREM",
                "SREM_ENCODE_OK",
                payload_type="SREM",
                msg="SREM request",
            ),
            event(
                "TX",
                "TX_COMPLETE",
                pkt=1,
                node=1,
                station=9001,
                payload_type="SREM",
                result="OK",
            ),
        ]
        report = build_report(entries, ParseStats())
        text = render_text(report)
        self.assertIn("SREM", text)
        self.assertIn("Payload packets", text)
        self.assertIn("TX packets", text)
        self.assertIn("RX dispatches", text)
        data = json.loads(render_json(report))
        self.assertIn("srem", data)
        self.assertEqual(data["srem"]["payload_packets"], 1)
        self.assertIn("tx_packets", data["srem"])
        self.assertIn("rx_dispatches", data["srem"])


class TestSremMetricsRedContracts(unittest.TestCase):
    def test_tx_packet_message_request_and_size_are_distinct(self):
        entries = [
            event(
                "SREM",
                "SREM_ENCODE_OK",
                pkt=41,
                node=1,
                station=4711,
                payload_type="SREM",
                payload_size=24,
                msg=(
                    "encoded_bytes=24 request_count=3 "
                    "new_request_count=1 update_count=1 "
                    "cancellation_count=1"
                ),
            ),
            event(
                "BTP", "BTP_TX_OK",
                pkt=41, node=1, station=4711,
                payload_type="SREM",
            ),
            event(
                "ACCESS", "SEND_OK",
                pkt=41, node=1, station=4711,
                payload_type="SREM",
            ),
            event(
                "TX", "TX_COMPLETE",
                pkt=41, node=1, station=4711,
                payload_type="SREM", result="OK",
            ),
            # Repeated log observation of the same completed packet.
            event(
                "TX", "TX_COMPLETE",
                pkt=41, node=1, station=4711,
                payload_type="SREM", result="OK",
            ),
        ]

        metrics = compute(entries)

        self.assertEqual(metrics.tx_packets, 1)
        self.assertEqual(metrics.tx_messages, 1)
        self.assertEqual(metrics.tx_requests, 3)
        self.assertEqual(metrics.tx_new_requests, 1)
        self.assertEqual(metrics.tx_updates, 1)
        self.assertEqual(metrics.tx_cancellations, 1)
        self.assertEqual(metrics.tx_encoded_bytes_total, 24)
        self.assertEqual(metrics.tx_encoded_size_samples, 1)

    def test_rx_dispatches_messages_and_packet_ids_are_distinct(self):
        entries = [
            event(
                "SREM", "SREM_RX_DISPATCH",
                pkt=77, node=2, station=800,
                payload_type="SREM",
                msg="payload=31",
            ),
            event(
                "SREM", "SREM_DECODE_OK",
                pkt=77, node=2, station=800,
                payload_type="SREM",
                msg=(
                    "request_count=2 new_request_count=2 "
                    "update_count=0 cancellation_count=0"
                ),
            ),
            event(
                "SREM", "SREM_RX_DELIVER_OK",
                pkt=77, node=2, station=800,
                payload_type="SREM", result="OK",
            ),
            # A second reception of the same tagged packet at this node.
            event(
                "SREM", "SREM_RX_DISPATCH",
                pkt=77, node=2, station=800,
                payload_type="SREM",
                msg="payload=31",
            ),
            event(
                "SREM", "SREM_DECODE_OK",
                pkt=77, node=2, station=800,
                payload_type="SREM",
                msg=(
                    "request_count=2 new_request_count=2 "
                    "update_count=0 cancellation_count=0"
                ),
            ),
            event(
                "SREM", "SREM_REPLAY_DROP",
                pkt=77, node=2, station=800,
                payload_type="SREM",
                result="DROP",
                reason_field="srem_duplicate",
            ),
        ]

        metrics = compute(entries)

        self.assertEqual(metrics.rx_dispatches, 2)
        self.assertEqual(metrics.rx_unique_packet_ids, 1)
        self.assertEqual(metrics.rx_messages, 2)
        self.assertEqual(metrics.rx_requests, 4)
        self.assertEqual(metrics.delivered, 1)
        self.assertEqual(metrics.replay_drop, 1)

    def test_security_decode_semantic_and_replay_failures_are_distinct(self):
        entries = [
            event(
                "SREM", "SREM_SECURITY_VERIFY_FAIL",
                pkt=1, payload_type="SREM",
                result="FAIL",
                reason_field="srem_security_verification_failed",
            ),
            event(
                "SREM", "SREM_SSP_DENIED",
                pkt=2, payload_type="SREM",
                result="FAIL",
                reason_field="srem_requests_not_authorized",
            ),
            event(
                "SREM", "SREM_DECODE_FAIL",
                pkt=3, payload_type="SREM",
                result="FAIL",
                reason_field="srem_uper_decode_failed",
            ),
            event(
                "SREM", "SREM_SEMANTIC_VALIDATION_FAIL",
                pkt=4, payload_type="SREM",
                result="FAIL",
                reason_field="decoded_srem_failed_validation",
            ),
            event(
                "SREM", "SREM_REPLAY_DROP",
                pkt=5, payload_type="SREM",
                result="DROP",
                reason_field="srem_duplicate",
            ),
            event(
                "SREM", "SREM_REPLAY_DROP",
                pkt=6, payload_type="SREM",
                result="DROP",
                reason_field="srem_out_of_order",
            ),
            event(
                "SREM", "SREM_REPLAY_DROP",
                pkt=7, payload_type="SREM",
                result="DROP",
                reason_field="srem_replay_conflict",
            ),
        ]

        metrics = compute(entries)

        self.assertEqual(metrics.verify_fail, 1)
        self.assertEqual(metrics.ssp_denied, 1)
        self.assertEqual(metrics.decode_fail, 1)
        self.assertEqual(metrics.semantic_validation_fail, 1)
        self.assertEqual(metrics.replay_drop, 3)
        self.assertEqual(metrics.replay_duplicate, 1)
        self.assertEqual(metrics.replay_out_of_order, 1)
        self.assertEqual(metrics.replay_conflict, 1)


    def test_only_tx_complete_and_rx_dispatch_define_packet_counts(self):
        entries = [
            # Encoding and transport acceptance are not physical TX completion.
            event(
                "SREM", "SREM_ENCODE_OK",
                pkt=50, node=1, station=500,
                payload_type="SREM",
                msg="encoded_bytes=24 request_count=1",
            ),
            event(
                "BTP", "SREM_BTP_TX_OK",
                pkt=50, node=1, station=500,
                payload_type="SREM",
            ),
            event(
                "ACCESS", "SEND_OK",
                pkt=50, node=1, station=500,
                payload_type="SREM",
            ),

            # RX decode/delivery without dispatch must not create an
            # observed RX Packet ID.
            event(
                "SREM", "SREM_DECODE_OK",
                pkt=61, node=2, station=800,
                payload_type="SREM",
                msg="request_count=1 new_request_count=1",
            ),
            event(
                "SREM", "SREM_RX_DELIVER_OK",
                pkt=61, node=2, station=800,
                payload_type="SREM", result="OK",
            ),

            # Only this event establishes an observed RX packet identity.
            event(
                "SREM", "SREM_RX_DISPATCH",
                pkt=62, node=2, station=800,
                payload_type="SREM",
                msg="payload=31",
            ),

            # A later RX stage must not add another packet identity.
            event(
                "SREM", "SREM_SECURITY_VERIFY_OK",
                pkt=63, node=2, station=800,
                payload_type="SREM", result="OK",
            ),
        ]

        metrics = compute(entries)

        self.assertEqual(metrics.tx_packets, 0)
        self.assertEqual(metrics.rx_dispatches, 1)
        self.assertEqual(metrics.rx_unique_packet_ids, 1)
        self.assertEqual(metrics.payload_packets, 1)

    def test_delivery_without_decode_does_not_count_rx_message(self):
        entries = [
            event(
                "SREM", "SREM_RX_DELIVER_OK",
                pkt=70, node=2, station=800,
                payload_type="SREM", result="OK",
            ),
        ]

        metrics = compute(entries)

        self.assertEqual(metrics.rx_messages, 0)
        self.assertEqual(metrics.messages, 0)


    def test_only_rx_dispatch_defines_unique_rx_packet_ids(self):
        entries = [
            # Decode and delivery are later stages, not new packet arrivals.
            event(
                "SREM", "SREM_DECODE_OK",
                pkt=61, node=2, station=800,
                payload_type="SREM",
                msg="request_count=1 new_request_count=1",
            ),
            event(
                "SREM", "SREM_RX_DELIVER_OK",
                pkt=61, node=2, station=800,
                payload_type="SREM", result="OK",
            ),
            # Exactly one dispatch establishes one observed RX Packet ID.
            event(
                "SREM", "SREM_RX_DISPATCH",
                pkt=62, node=2, station=800,
                payload_type="SREM",
                msg="payload=31",
            ),
            # A security event with another context ID must not inflate
            # the unique RX packet count.
            event(
                "SREM", "SREM_SECURITY_VERIFY_OK",
                pkt=63, node=2, station=800,
                payload_type="SREM", result="OK",
            ),
        ]

        metrics = compute(entries)
        self.assertEqual(metrics.rx_unique_packet_ids, 1)


if __name__ == "__main__":
    unittest.main(verbosity=2)
