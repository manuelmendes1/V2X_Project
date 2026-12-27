import unittest
from pathlib import Path


class SremPacketContextLoggingTests(unittest.TestCase):
    def test_packet_type_and_rx_pipeline_use_packet_context(self):
        root = Path(__file__).resolve().parents[4]
        base = root / "scratch/vanetza_integration"

        packet_types = (base / "context/packet/packet_types.h").read_text()
        self.assertIn("SREM,", packet_types)

        rx_pipeline = (base / "srem/rx/srem_rx_pipeline.cc").read_text()
        self.assertIn("PacketContext& context", rx_pipeline)

    def test_analyzer_has_srem_metrics_and_report_section(self):
        root = Path(__file__).resolve().parents[4]
        metrics = root / "scratch/v2x_analyzer/metrics/srem.py"
        report = root / "scratch/v2x_analyzer/report.py"
        self.assertTrue(metrics.is_file())
        self.assertIn("SREM", report.read_text())


if __name__ == "__main__":
    unittest.main()
