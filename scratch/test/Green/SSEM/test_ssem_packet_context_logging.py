from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest


def repository_root(start: Path) -> Path:
    for candidate in (start.resolve(), *start.resolve().parents):
        if (
            (candidate / "ns3").is_file()
            and (candidate / "scratch" / "CMakeLists.txt").is_file()
        ):
            return candidate
    raise RuntimeError("Raiz do repositorio ns-3 não encontrada")


class TestSsemPacketContextLogging(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.root = repository_root(Path(__file__))

        def read(relative):
            return (cls.root / relative).read_text(encoding="utf-8")

        cls.packet_types_h = read(
            "scratch/vanetza_integration/context/packet/packet_types.h"
        )
        cls.packet_types_cc = read(
            "scratch/vanetza_integration/context/packet/packet_types.cc"
        )
        cls.logger = read("scratch/vanetza_integration/core/v2x_log.cc")
        cls.log_fields = read(
            "scratch/vanetza_integration/ssem/logging/ssem_log_fields.h"
        )
        cls.ssem_service = read(
            "scratch/vanetza_integration/ssem/service/ssem_service.cc"
        )
        cls.ssem_rx = read(
            "scratch/vanetza_integration/ssem/rx/ssem_rx_pipeline.cc"
        )
        cls.srem_rx = read(
            "scratch/vanetza_integration/srem/rx/srem_rx_pipeline.cc"
        )
        cls.runtime = read(
            "scratch/vanetza_integration/vanetza_runtime/vanetza_runtime.cc"
        )
        cls.access = read(
            "scratch/vanetza_integration/wrappers/vanetza/access/"
            "ns3_access_adapter.cc"
        )
        cls.ssem_metrics = read(
            "scratch/v2x_analyzer/metrics/ssem.py"
        )
        cls.rx_pipeline = read(
            "scratch/v2x_analyzer/metrics/rx_pipeline.py"
        )
        cls.tx_pipeline = read(
            "scratch/v2x_analyzer/metrics/tx_pipeline.py"
        )
        cls.report = read("scratch/v2x_analyzer/report.py")
        cls.ssem_metrics_test = (
            cls.root
            / "scratch/v2x_analyzer/tests/test_ssem_metrics.py"
        )

    def assert_tokens(self, source, tokens):
        for token in tokens:
            with self.subTest(token=token):
                self.assertIn(token, source)

    def test_payload_type_ssem_is_classified(self):
        self.assert_tokens(self.packet_types_h, [
            "// SSEM",
            "SSEM",
        ])
        self.assert_tokens(self.packet_types_cc, [
            "case PayloadType::SSEM:",
            'return "SSEM";',
        ])

    def test_structured_logger_exposes_packet_identity_and_metadata(self):
        self.assert_tokens(self.logger, [
            "[PKT=",
            "[STATION=",
            "[SENDER_STATION_ID=",
            "[RECEIVER_STATION_ID=",
            "[PAYLOAD_TYPE=",
            "[PAYLOAD_SIZE=",
            "[BTP_PORT=",
            "[ITS_AID=",
            "[STAGE=",
            "[RESULT=",
            "[REASON=",
            "[VERIFY_PERFORMED=",
            "[VERIFY_OK=",
            "[VERIFY_REPORT=",
            "[VERIFY_AID=",
        ])

    def test_ssem_log_fields_distinguish_message_intersections_and_responses(self):
        self.assert_tokens(self.log_fields, [
            "kSsemProtocolVersion = 2",
            "SummarizeSsemMessage",
            "SsemMessageLogFields",
            "SsemResponseStatusName",
            "SsemStatusHistogram",
            "SsemStatusSequences",
            "protocol_version=",
            "ssm_sequence=",
            "intersection_count=",
            "response_count=",
            "status_histogram=",
            "status_sequences=",
            "requester_packages=",
            "requester_station=",
            "requester_stations=",
            "request_id=",
            "request_ids=",
            "request_sequence=",
            "request_sequences=",
        ])

    def test_ssem_tx_logs_generation_encoding_and_transport_results(self):
        self.assert_tokens(self.ssem_service, [
            "V2XWriteLog",
            "SSEM_GENERATE_OK",
            "SSEM_GENERATE_FAIL",
            "SSEM_ENCODE_OK",
            "SSEM_ENCODE_FAIL",
            "SSEM_TRANSPORT_FAIL",
            "SsemMessageLogFields(message)",
            "ctx.payload.type = PayloadType::SSEM;",
            "encoded_bytes=",
            "statuses=",
            "station=",
            "aid=",
            "port=",
        ])

    def test_ssem_rx_logs_security_decode_semantic_and_replay_stages(self):
        self.assert_tokens(self.ssem_rx, [
            "V2XWriteLog",
            "SSEM_RX_REJECTED",
            "SSEM_SECURITY_VERIFY_OK",
            "SSEM_SECURITY_VERIFY_FAIL",
            "SSEM_DECODE_OK",
            "SSEM_DECODE_FAIL",
            "SSEM_SSP_DENIED",
            "SSEM_SEMANTIC_REJECTED",
            "SSEM_FRESHNESS_REJECTED",
            "SSEM_REPLAY_REJECTED",
            "SSEM_REPLAY_OK",
            "SSEM_RX_DELIVER_OK",
            "SSEM_RX_DELIVER_FAIL",
            "SsemMessageLogFields(message)",
            "context.payload.type = PayloadType::SSEM;",
            "payload_bytes=",
        ])

    def test_ssem_runtime_dispatch_and_response_log_with_packet_context(self):
        self.assert_tokens(self.runtime, [
            "ctx->payload.type = PayloadType::SSEM;",
            "SSEM_RX_DISPATCH",
            "SSEM_RESPONSE_SENT",
            "SSEM_RESPONSE_FAILED",
            "SsemMessageLogFields(answer)",
            "[SSEM_RESPONSE]",
        ])

    def test_srem_reception_is_logged_for_ssem_response_latency(self):
        self.assert_tokens(self.srem_rx, [
            "V2XWriteLog",
            "SREM_REQUEST_RECEIVED",
            "SREM_RX_DELIVER_OK",
            "requester_station=",
            "request_id=",
            "request_sequence=",
        ])

    def test_packet_id_tag_tx_rx_correlation_remains_intact(self):
        self.assert_tokens(self.access, [
            "PacketIdTag tag(ctx->packetId)",
            "AddPacketTag(tag)",
            "[TX_PACKET_ID_TAG]",
        ])
        self.assert_tokens(self.runtime, [
            "PeekPacketTag(rxTag)",
            "ctx.packetId = taggedPacketId",
            "[RX_PACKET_ID_TAG]",
            "[RX_PACKET_ID_TAG_MISSING]",
        ])

    def test_analyzer_distinguishes_ssem_packet_message_intersection_response(self):
        self.assert_tokens(self.ssem_metrics, [
            "payload_packets",
            "tx_packets",
            "rx_unique_packet_ids",
            "tx_messages",
            "rx_messages",
            "tx_intersections",
            "rx_intersections",
            "tx_responses",
            "rx_responses",
            "status_histogram",
            "protocol_versions",
            "rejection_reasons",
            "srem_response_latency",
            "updates",
            "repeats",
            "omissions",
        ])
        self.assert_tokens(self.rx_pipeline, [
            '("SSEM", "SSEM_RX_DISPATCH"): "btp_rx_ok"',
            '("SSEM", "SSEM_SECURITY_VERIFY_OK"): "verify_ok"',
            '("SSEM", "SSEM_DECODE_OK"): "decode_ok"',
            '("SSEM", "SSEM_SEMANTIC_REJECTED")',
            '("SSEM", "SSEM_REPLAY_OK"): "replay_ok"',
            '("SSEM", "SSEM_RX_DELIVER_OK"): "deliver_ok"',
        ])
        self.assert_tokens(self.tx_pipeline, [
            '("SSEM", "SSEM_GENERATE_OK"): "generate_ok"',
            '("SSEM", "SSEM_GENERATE_FAIL"): "generate_fail"',
            '("SSEM", "SSEM_ENCODE_OK"): "encode_ok"',
            '("SSEM", "SSEM_ENCODE_FAIL"): "encode_fail"',
            '("SSEM", "SSEM_TRANSPORT_FAIL"): "btp_tx_fail"',
        ])
        self.assert_tokens(self.report, [
            "Intersections",
            "Responses",
            "Protocol versions:",
            "Status histogram:",
            "Rejection reasons:",
            "SREM response latency (ms):",
            "TX UPER size distribution:",
        ])
        self.assertTrue(self.ssem_metrics_test.is_file())
        print("SSEM_PACKET_CONTEXT=PASS", flush=True)

    def test_ssem_log_fields_keep_one_message_for_n_intersections_m_responses(self):
        compiler = shutil.which("g++-11") or shutil.which("g++")
        self.assertIsNotNone(compiler, "g++-11/g++ não encontrado")
        source_code = r"""
#include <iostream>

#include "vanetza_integration/ssem/logging/ssem_log_fields.h"

int main()
{
    ns3::SsemMessage message;
    message.stationId = 4711;
    message.timestamp = {1000, 500};
    message.sequenceNumber = 9;

    ns3::SsemStatus first;
    first.sequenceNumber = 4;
    first.intersection.id = 42;
    for (int i = 0; i < 2; ++i)
    {
        ns3::SsemStatusPackage package;
        ns3::SsemRequester requester;
        requester.stationId = 4711;
        requester.requestId = 7;
        requester.sequenceNumber = 5;
        package.requester = requester;
        package.inbound.lane = 2;
        package.status = (i == 0)
            ? ns3::SsemResponseStatus::Granted
            : ns3::SsemResponseStatus::Processing;
        first.packages.push_back(package);
    }

    ns3::SsemStatus second;
    second.sequenceNumber = 5;
    second.intersection.id = 43;
    ns3::SsemStatusPackage package;
    ns3::SsemRequester requester;
    requester.stationId = 4711;
    requester.requestId = 7;
    requester.sequenceNumber = 5;
    package.requester = requester;
    package.inbound.lane = 10;
    package.status = ns3::SsemResponseStatus::Granted;
    second.packages.push_back(package);

    message.statuses.push_back(first);
    message.statuses.push_back(second);

    std::cout << ns3::SsemMessageLogFields(message) << '\n';
    return 0;
}
"""
        with tempfile.TemporaryDirectory(
            prefix="ssem-packet-context-"
        ) as temporary:
            temp = Path(temporary)
            source = temp / "check_ssem_fields.cc"
            binary = temp / "check_ssem_fields"
            source.write_text(source_code, encoding="utf-8")

            build = subprocess.run(
                [
                    compiler,
                    "-std=c++23",
                    "-Wall",
                    "-Wextra",
                    "-Wpedantic",
                    f"-I{self.root / 'scratch'}",
                    str(source),
                    "-o",
                    str(binary),
                ],
                cwd=self.root,
                capture_output=True,
                text=True,
                timeout=120,
                check=False,
            )
            self.assertEqual(
                build.returncode,
                0,
                f"SSEM_LOG_FIELDS_BUILD=FAIL\n"
                f"STDOUT:\n{build.stdout}\nSTDERR:\n{build.stderr}",
            )

            run = subprocess.run(
                [str(binary)],
                cwd=self.root,
                capture_output=True,
                text=True,
                timeout=30,
                check=False,
            )

        output = (run.stdout + run.stderr).strip()
        self.assertEqual(run.returncode, 0, output)
        self.assertIn("protocol_version=2", output)
        self.assertIn("ssm_sequence=9", output)
        self.assertIn("intersection_count=2", output)
        self.assertIn("response_count=3", output)
        self.assertIn("status_histogram=processing:1,granted:2", output)
        self.assertIn("status_sequences=4,5", output)
        self.assertIn("requester_packages=3", output)
        self.assertIn("requester_station=4711", output)
        self.assertIn("request_id=7", output)
        self.assertIn("request_sequence=5", output)
        self.assertNotIn("intersection_count=3", output)
        self.assertNotIn("response_count=2", output)
        print("SSEM_PACKET_CONTEXT_FIELDS=PASS", flush=True)


if __name__ == "__main__":
    unittest.main(verbosity=2)
