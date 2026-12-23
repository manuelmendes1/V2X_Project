import json
import unittest

from v2x_analyzer.metrics.ssem import compute
from v2x_analyzer.parser import LogEntry, ParseStats
from v2x_analyzer.report import build_report, render_json, render_text


def event(module, name, **kwargs):
    return LogEntry(
        step=1,
        t=kwargs.get("t"),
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


class TestSsemMetrics(unittest.TestCase):
    def test_counts_legacy_payload_statuses_and_events(self):
        entries = [
            event(
                "SSEM",
                "SSEM_ENCODE_OK",
                payload_type="SSEM",
                msg="SSEM status granted request=1",
            ),
            event(
                "SSEM",
                "SSEM_REJECTED",
                msg="SSEM rejected request=2",
            ),
        ]
        metrics = compute(entries)
        self.assertEqual(metrics.messages, 1)
        self.assertEqual(metrics.tx_messages, 1)
        self.assertGreaterEqual(metrics.statuses, 1)
        self.assertEqual(metrics.granted, 1)
        self.assertEqual(metrics.rejected, 1)
        self.assertEqual(metrics.events["SSEM_ENCODE_OK"], 1)
        # Encoding a message is not physical TX completion.
        self.assertEqual(metrics.payload_packets, 0)

    def test_tx_packet_message_intersections_and_responses_are_distinct(self):
        fields = (
            "protocol_version=2 ssm_sequence=9 "
            "intersection_count=2 response_count=3 "
            "status_histogram=granted:2,processing:1 "
            "status_sequences=4,5 requester_packages=3 "
            "requester_station=4711 request_id=7 request_sequence=5"
        )
        entries = [
            event(
                "SSEM",
                "SSEM_GENERATE_OK",
                pkt=41,
                node=1,
                station=4711,
                payload_type="SSEM",
                msg="station=4711 " + fields,
            ),
            event(
                "SSEM",
                "SSEM_ENCODE_OK",
                pkt=41,
                node=1,
                station=4711,
                payload_type="SSEM",
                payload_size=88,
                msg=(
                    "encoded_bytes=88 statuses=2 aid=637 port=2008 "
                    + fields
                ),
            ),
            event(
                "BTP",
                "BTP_TX_OK",
                pkt=41,
                node=1,
                station=4711,
                payload_type="SSEM",
            ),
            event(
                "ACCESS",
                "SEND_OK",
                pkt=41,
                node=1,
                station=4711,
                payload_type="SSEM",
            ),
            event(
                "TX",
                "TX_COMPLETE",
                pkt=41,
                node=1,
                station=4711,
                payload_type="SSEM",
                result="OK",
            ),
            # Repeated observation of the same completed packet.
            event(
                "TX",
                "TX_COMPLETE",
                pkt=41,
                node=1,
                station=4711,
                payload_type="SSEM",
                result="OK",
            ),
            # Failed TX completion does not establish a physical packet.
            event(
                "TX",
                "TX_COMPLETE",
                pkt=42,
                node=1,
                station=4711,
                payload_type="SSEM",
                result="FAIL",
            ),
        ]

        metrics = compute(entries)

        self.assertEqual(metrics.tx_packets, 1)
        self.assertEqual(metrics.tx_messages, 1)
        self.assertEqual(metrics.payload_packets, 1)
        self.assertEqual(metrics.messages, 1)
        self.assertEqual(metrics.tx_intersections, 2)
        self.assertEqual(metrics.tx_responses, 3)
        self.assertEqual(metrics.intersections, 2)
        self.assertEqual(metrics.responses, 3)
        self.assertEqual(metrics.statuses, 3)
        self.assertEqual(metrics.granted, 2)
        self.assertEqual(metrics.rejected_statuses, 0)
        self.assertEqual(metrics.rejected, 0)
        self.assertEqual(
            metrics.status_histogram,
            {"granted": 2, "processing": 1},
        )
        self.assertEqual(metrics.tx_status_histogram, metrics.status_histogram)
        self.assertEqual(metrics.tx_encoded_bytes_total, 88)
        self.assertEqual(metrics.tx_encoded_size_samples, 1)
        self.assertEqual(metrics.tx_encoded_size_min, 88)
        self.assertEqual(metrics.tx_encoded_size_max, 88)
        self.assertEqual(metrics.tx_encoded_size_mean, 88.0)
        self.assertEqual(metrics.tx_encoded_size_distribution, {88: 1})
        self.assertEqual(metrics.protocol_versions, {"2": 1})
        self.assertEqual(metrics.events["TX_COMPLETE"], 3)

    def test_rx_dispatch_messages_and_packet_ids_are_distinct(self):
        fields = (
            "protocol_version=2 ssm_sequence=9 "
            "intersection_count=2 response_count=3 "
            "status_histogram=granted:2,processing:1 "
            "status_sequences=4,5 requester_packages=3 "
            "requester_station=4711 request_id=7 request_sequence=5"
        )
        entries = [
            event(
                "SSEM",
                "SSEM_RX_DISPATCH",
                pkt=77,
                node=2,
                station=800,
                payload_type="SSEM",
                payload_size=60,
                msg="port=2008 payload=60 aid=637",
            ),
            # Repeated log observation of the same RX packet.
            event(
                "SSEM",
                "SSEM_RX_DISPATCH",
                pkt=77,
                node=2,
                station=800,
                payload_type="SSEM",
                payload_size=60,
                msg="port=2008 payload=60 aid=637",
            ),
            event(
                "SSEM",
                "SSEM_SECURITY_VERIFY_OK",
                pkt=77,
                node=2,
                station=800,
                payload_type="SSEM",
                msg="aid=637 verified_aid=637",
            ),
            event(
                "SSEM",
                "SSEM_DECODE_OK",
                pkt=77,
                node=2,
                station=800,
                payload_type="SSEM",
                payload_size=60,
                msg="payload_bytes=60 " + fields,
            ),
            event(
                "SSEM",
                "SSEM_REPLAY_OK",
                pkt=77,
                node=2,
                station=800,
                payload_type="SSEM",
                msg="ssm_sequence=9",
            ),
            event(
                "SSEM",
                "SSEM_RX_DELIVER_OK",
                pkt=77,
                node=2,
                station=800,
                payload_type="SSEM",
                msg=fields,
            ),
        ]

        metrics = compute(entries)

        self.assertEqual(metrics.rx_dispatches, 2)
        self.assertEqual(metrics.rx_unique_packet_ids, 1)
        self.assertEqual(metrics.payload_packets, 1)
        self.assertEqual(metrics.rx_messages, 1)
        self.assertEqual(metrics.messages, 1)
        self.assertEqual(metrics.rx_intersections, 2)
        self.assertEqual(metrics.rx_responses, 3)
        self.assertEqual(metrics.intersections, 2)
        self.assertEqual(metrics.responses, 3)
        self.assertEqual(metrics.statuses, 3)
        self.assertEqual(metrics.granted, 2)
        self.assertEqual(metrics.verify_ok, 1)
        self.assertEqual(metrics.decode_ok, 1)
        self.assertEqual(metrics.replay_ok, 1)
        self.assertEqual(metrics.delivered, 1)
        self.assertEqual(metrics.rx_payload_bytes_total, 60)
        self.assertEqual(metrics.rx_payload_size_samples, 1)
        self.assertEqual(metrics.rx_payload_size_min, 60)
        self.assertEqual(metrics.rx_payload_size_max, 60)
        self.assertEqual(metrics.rx_payload_size_mean, 60.0)
        self.assertEqual(
            metrics.rx_status_histogram,
            {"granted": 2, "processing": 1},
        )
        self.assertEqual(metrics.protocol_versions, {"2": 1})

    def test_only_rx_dispatch_defines_unique_rx_packet_ids(self):
        entries = [
            # Decode and delivery are later stages, not new arrivals.
            event(
                "SSEM",
                "SSEM_DECODE_OK",
                pkt=61,
                node=2,
                station=800,
                payload_type="SSEM",
                msg=(
                    "payload_bytes=50 protocol_version=2 "
                    "intersection_count=1 response_count=1 "
                    "status_histogram=granted:1"
                ),
            ),
            event(
                "SSEM",
                "SSEM_RX_DELIVER_OK",
                pkt=61,
                node=2,
                station=800,
                payload_type="SSEM",
                msg=(
                    "protocol_version=2 intersection_count=1 "
                    "response_count=1 status_histogram=granted:1"
                ),
            ),
            # Exactly one dispatch establishes one observed RX Packet ID.
            event(
                "SSEM",
                "SSEM_RX_DISPATCH",
                pkt=62,
                node=2,
                station=800,
                payload_type="SSEM",
                msg="port=2008 payload=50 aid=637",
            ),
            # Security stage with another context ID must not add a packet.
            event(
                "SSEM",
                "SSEM_SECURITY_VERIFY_OK",
                pkt=63,
                node=2,
                station=800,
                payload_type="SSEM",
            ),
            # Delivery without decode must not create a message or counts.
            event(
                "SSEM",
                "SSEM_RX_DELIVER_OK",
                pkt=70,
                node=2,
                station=800,
                payload_type="SSEM",
                msg=(
                    "protocol_version=2 intersection_count=5 "
                    "response_count=5 status_histogram=granted:5"
                ),
            ),
        ]

        metrics = compute(entries)

        self.assertEqual(metrics.rx_dispatches, 1)
        self.assertEqual(metrics.rx_unique_packet_ids, 1)
        self.assertEqual(metrics.payload_packets, 1)
        self.assertEqual(metrics.rx_messages, 1)
        self.assertEqual(metrics.messages, 1)
        self.assertEqual(metrics.intersections, 1)
        self.assertEqual(metrics.responses, 1)
        self.assertEqual(metrics.statuses, 1)
        self.assertEqual(metrics.protocol_versions, {"2": 1})
        self.assertEqual(metrics.delivered, 2)

    def test_status_histogram_protocol_version_and_rejection_are_distinct(self):
        entries = [
            event(
                "SSEM",
                "SSEM_ENCODE_OK",
                pkt=10,
                payload_type="SSEM",
                payload_size=120,
                msg=(
                    "encoded_bytes=120 protocol_version=2 "
                    "intersection_count=2 response_count=9 "
                    "status_histogram=requested:1,processing:1,"
                    "watch_other_traffic:1,granted:2,rejected:1,"
                    "max_presence:1,reservice_locked:1,extension:1"
                ),
            ),
        ]

        metrics = compute(entries)

        self.assertEqual(metrics.tx_messages, 1)
        self.assertEqual(metrics.messages, 1)
        self.assertEqual(metrics.intersections, 2)
        self.assertEqual(metrics.responses, 9)
        self.assertEqual(metrics.statuses, 9)
        self.assertEqual(metrics.granted, 2)
        self.assertEqual(metrics.rejected_statuses, 1)
        # A valid "rejected" response status is not a transport/parser failure.
        self.assertEqual(metrics.rejected, 0)
        self.assertEqual(
            metrics.status_histogram,
            {
                "extension": 1,
                "granted": 2,
                "max_presence": 1,
                "processing": 1,
                "rejected": 1,
                "requested": 1,
                "reservice_locked": 1,
                "watch_other_traffic": 1,
            },
        )
        self.assertEqual(metrics.protocol_versions, {"2": 1})

    def test_security_decode_semantic_replay_and_reasons_are_distinct(self):
        entries = [
            event(
                "SSEM",
                "SSEM_GENERATE_FAIL",
                result="FAIL",
                reason_field="ssem_sender_station_id_mismatch",
            ),
            event(
                "SSEM",
                "SSEM_ENCODE_FAIL",
                result="FAIL",
                reason_field="ssem_encode_failed",
            ),
            event(
                "SSEM",
                "SSEM_TRANSPORT_FAIL",
                result="FAIL",
                reason_field="ssem_transport_send_failed",
            ),
            event(
                "SSEM",
                "SSEM_SECURITY_VERIFY_FAIL",
                result="FAIL",
                reason_field="ssem_security_verification_failed",
            ),
            event(
                "SSEM",
                "SSEM_SSP_DENIED",
                result="FAIL",
                reason_field="ssem_ssp_not_authorized",
            ),
            event(
                "SSEM",
                "SSEM_DECODE_FAIL",
                result="FAIL",
                reason_field="ssem_decode_failed",
                msg="payload_bytes=12",
            ),
            event(
                "SSEM",
                "SSEM_SEMANTIC_REJECTED",
                result="FAIL",
                reason_field="invalid_ssem_timestamp",
            ),
            event(
                "SSEM",
                "SSEM_FRESHNESS_REJECTED",
                result="DROP",
                reason_field="ssem_stale",
            ),
            event(
                "SSEM",
                "SSEM_FRESHNESS_REJECTED",
                result="DROP",
                reason_field="ssem_future",
            ),
            event(
                "SSEM",
                "SSEM_FRESHNESS_REJECTED",
                result="DROP",
                reason_field="ssem_freshness_invalid",
            ),
            event(
                "SSEM",
                "SSEM_REPLAY_REJECTED",
                result="DROP",
                reason_field="ssem_duplicate",
            ),
            event(
                "SSEM",
                "SSEM_REPLAY_REJECTED",
                result="DROP",
                reason_field="ssem_out_of_order",
            ),
            event(
                "SSEM",
                "SSEM_REPLAY_REJECTED",
                result="DROP",
                reason_field="ssem_replay_conflict",
            ),
            event(
                "SSEM",
                "SSEM_RX_DELIVER_FAIL",
                result="FAIL",
                reason_field="ssem_consumer_rejected",
            ),
            event(
                "SSEM",
                "SSEM_RX_REJECTED",
                result="FAIL",
                reason_field="wrong_ssem_btp_port",
            ),
        ]

        metrics = compute(entries)

        self.assertEqual(metrics.tx_generate_fail, 1)
        self.assertEqual(metrics.tx_encode_fail, 1)
        self.assertEqual(metrics.tx_transport_fail, 1)
        self.assertEqual(metrics.verify_fail, 1)
        self.assertEqual(metrics.ssp_denied, 1)
        self.assertEqual(metrics.decode_fail, 1)
        self.assertEqual(metrics.semantic_validation_fail, 1)
        self.assertEqual(metrics.freshness_reject, 3)
        self.assertEqual(metrics.freshness_stale, 1)
        self.assertEqual(metrics.freshness_future, 1)
        self.assertEqual(metrics.freshness_invalid, 1)
        self.assertEqual(metrics.replay_drop, 3)
        self.assertEqual(metrics.replay_duplicate, 1)
        self.assertEqual(metrics.replay_out_of_order, 1)
        self.assertEqual(metrics.replay_conflict, 1)
        self.assertEqual(metrics.consumer_rejected, 1)
        self.assertEqual(metrics.rejected_events, 1)
        self.assertEqual(metrics.rejected, 15)
        self.assertEqual(metrics.messages, 0)
        self.assertEqual(metrics.decode_ok, 0)
        self.assertEqual(
            metrics.rejection_reasons,
            {
                "invalid_ssem_timestamp": 1,
                "ssem_consumer_rejected": 1,
                "ssem_decode_failed": 1,
                "ssem_duplicate": 1,
                "ssem_encode_failed": 1,
                "ssem_freshness_invalid": 1,
                "ssem_future": 1,
                "ssem_out_of_order": 1,
                "ssem_replay_conflict": 1,
                "ssem_security_verification_failed": 1,
                "ssem_sender_station_id_mismatch": 1,
                "ssem_ssp_not_authorized": 1,
                "ssem_stale": 1,
                "ssem_transport_send_failed": 1,
                "wrong_ssem_btp_port": 1,
            },
        )

    def test_srem_to_ssem_response_latency(self):
        entries = [
            event(
                "SREM",
                "SREM_REQUEST_RECEIVED",
                t=10.0,
                node=2,
                station=800,
                payload_type="SREM",
                msg=(
                    "requester_station=4711 request_id=7 "
                    "request_sequence=5 request_count=1"
                ),
            ),
            event(
                "SREM",
                "SREM_RX_DELIVER_OK",
                t=10.0,
                node=2,
                station=800,
                payload_type="SREM",
                msg="requester_station=4711 request_count=1",
            ),
            event(
                "SSEM",
                "SSEM_ENCODE_OK",
                t=10.04,
                pkt=41,
                node=1,
                station=4711,
                payload_type="SSEM",
                msg=(
                    "encoded_bytes=48 protocol_version=2 "
                    "intersection_count=1 response_count=1 "
                    "status_histogram=granted:1 requester_packages=1 "
                    "requester_station=4711 request_id=7 "
                    "request_sequence=5"
                ),
            ),
            event(
                "SREM",
                "SREM_REQUEST_RECEIVED",
                t=20.0,
                node=2,
                station=800,
                payload_type="SREM",
                msg=(
                    "requester_station=4712 request_id=8 "
                    "request_sequence=9 request_count=1"
                ),
            ),
            event(
                "SSEM",
                "SSEM_ENCODE_OK",
                t=20.125,
                pkt=42,
                node=1,
                station=4712,
                payload_type="SSEM",
                msg=(
                    "encoded_bytes=50 protocol_version=2 "
                    "intersection_count=1 response_count=1 "
                    "status_histogram=granted:1 requester_packages=1 "
                    "requester_station=4712 request_id=8 "
                    "request_sequence=9"
                ),
            ),
            # Response without an observed SREM request is not a sample.
            event(
                "SSEM",
                "SSEM_ENCODE_OK",
                t=30.0,
                pkt=43,
                node=1,
                station=4713,
                payload_type="SSEM",
                msg=(
                    "encoded_bytes=51 protocol_version=2 "
                    "intersection_count=1 response_count=1 "
                    "status_histogram=granted:1 requester_packages=1 "
                    "requester_station=4713 request_id=1 "
                    "request_sequence=1"
                ),
            ),
        ]

        metrics = compute(entries)

        self.assertEqual(metrics.srem_response_latency_samples, 2)
        self.assertAlmostEqual(metrics.srem_response_latency_min_ms, 40.0)
        self.assertAlmostEqual(metrics.srem_response_latency_max_ms, 125.0)
        self.assertAlmostEqual(
            metrics.srem_response_latency_mean_ms, 82.5
        )

    def test_updates_repeats_and_omissions_are_aggregated(self):
        entries = [
            event(
                "SSEM",
                "SSEM_CONTROLLER_SUMMARY",
                msg=(
                    "update_count=2 repeat_count=3 omission_count=4"
                ),
            ),
            event("SSEM", "SSEM_UPDATE"),
            event("SSEM", "SSEM_REPEAT"),
            event("SSEM", "SSEM_OMISSION"),
            event(
                "SSEM",
                "SSEM_RESPONSE_SENT",
                msg=(
                    "status_sequence=1 protocol_version=2 "
                    "intersection_count=1 response_count=1 "
                    "status_histogram=granted:1 requester_station=4711 "
                    "request_id=7 request_sequence=5 omitted=2"
                ),
            ),
        ]

        metrics = compute(entries)

        self.assertEqual(metrics.updates, 3)
        self.assertEqual(metrics.repeats, 4)
        self.assertEqual(metrics.omissions, 7)
        self.assertEqual(metrics.response_sent, 1)

    def test_report_exposes_full_ssem_metrics(self):
        fields = (
            "protocol_version=2 ssm_sequence=9 "
            "intersection_count=2 response_count=3 "
            "status_histogram=granted:2,processing:1 "
            "status_sequences=4,5 requester_packages=3 "
            "requester_station=4711 request_id=7 request_sequence=5"
        )
        entries = [
            event(
                "SREM",
                "SREM_REQUEST_RECEIVED",
                t=5.0,
                node=2,
                station=800,
                payload_type="SREM",
                msg=(
                    "requester_station=4711 request_id=7 "
                    "request_sequence=5 request_count=1"
                ),
            ),
            event(
                "SSEM",
                "SSEM_GENERATE_OK",
                pkt=41,
                node=1,
                station=4711,
                payload_type="SSEM",
                msg="station=4711 " + fields,
            ),
            event(
                "SSEM",
                "SSEM_ENCODE_OK",
                t=5.04,
                pkt=41,
                node=1,
                station=4711,
                payload_type="SSEM",
                payload_size=88,
                msg="encoded_bytes=88 " + fields,
            ),
            event(
                "TX",
                "TX_COMPLETE",
                pkt=41,
                node=1,
                station=4711,
                payload_type="SSEM",
                result="OK",
            ),
            event(
                "SSEM",
                "SSEM_RX_DISPATCH",
                pkt=77,
                node=2,
                station=4714,
                payload_type="SSEM",
                payload_size=88,
                msg="port=2008 payload=88 aid=637",
            ),
            event(
                "SSEM",
                "SSEM_SECURITY_VERIFY_OK",
                pkt=77,
                node=2,
                station=4714,
                payload_type="SSEM",
            ),
            event(
                "SSEM",
                "SSEM_DECODE_OK",
                pkt=77,
                node=2,
                station=4714,
                payload_type="SSEM",
                payload_size=88,
                msg="payload_bytes=88 " + fields,
            ),
            event(
                "SSEM",
                "SSEM_REPLAY_OK",
                pkt=77,
                node=2,
                station=4714,
                payload_type="SSEM",
            ),
            event(
                "SSEM",
                "SSEM_RX_DELIVER_OK",
                pkt=77,
                node=2,
                station=4714,
                payload_type="SSEM",
                msg=fields,
            ),
            event(
                "SSEM",
                "SSEM_REPLAY_REJECTED",
                pkt=78,
                node=2,
                station=4714,
                payload_type="SSEM",
                result="DROP",
                reason_field="ssem_duplicate",
            ),
        ]

        report = build_report(entries, ParseStats())
        text = render_text(report)

        for label in (
            "SSEM",
            "Payload packets",
            "TX packets",
            "RX dispatches",
            "Intersections",
            "Responses",
            "Protocol versions",
            "Status histogram",
            "Rejection reasons",
            "SREM response latency",
            "TX UPER size",
            "Updates",
            "Repeats",
            "Omissions",
        ):
            self.assertIn(label, text)

        data = json.loads(render_json(report))
        self.assertIn("ssem", data)
        ssem_data = data["ssem"]
        self.assertEqual(ssem_data["payload_packets"], 2)
        self.assertEqual(ssem_data["messages"], 2)
        self.assertEqual(ssem_data["intersections"], 4)
        self.assertEqual(ssem_data["responses"], 6)
        self.assertEqual(ssem_data["statuses"], 6)
        self.assertEqual(ssem_data["granted"], 4)
        self.assertEqual(ssem_data["rejected"], 1)
        self.assertEqual(ssem_data["tx_packets"], 1)
        self.assertEqual(ssem_data["rx_unique_packet_ids"], 1)
        self.assertEqual(ssem_data["tx_encoded_bytes_total"], 88)
        self.assertEqual(ssem_data["rx_payload_bytes_total"], 88)
        self.assertEqual(ssem_data["protocol_versions"], {"2": 2})
        self.assertEqual(
            ssem_data["status_histogram"],
            {"granted": 4, "processing": 2},
        )
        self.assertEqual(
            ssem_data["rejection_reasons"],
            {"ssem_duplicate": 1},
        )
        self.assertEqual(ssem_data["srem_response_latency_samples"], 1)
        self.assertAlmostEqual(
            ssem_data["srem_response_latency_min_ms"], 40.0
        )
        # The shared TX/RX pipeline reports include the SSEM stage events.
        self.assertEqual(data["tx"]["generate_ok"], 1)
        self.assertEqual(data["tx"]["encode_ok"], 1)
        self.assertEqual(data["rx"]["verify_ok"], 1)
        self.assertEqual(data["rx"]["decode_ok"], 1)
        self.assertEqual(data["rx"]["replay_ok"], 1)
        self.assertEqual(data["rx"]["replay_drop"], 1)
        self.assertEqual(data["rx"]["deliver_ok"], 1)


if __name__ == "__main__":
    unittest.main(verbosity=2)
