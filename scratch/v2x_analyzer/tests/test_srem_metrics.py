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
                msg="SREM request state=granted",
            ),
            event(
                "SREM",
                "SREM_RX_DELIVER_OK",
                payload_type="SREM",
                result="OK",
            ),
            event(
                "SREM",
                "SREM_SSP_DENIED",
                reason_field="srem_ssp_not_authorized",
            ),
        ]
        metrics = compute(entries)
        self.assertEqual(metrics.payload_packets, 2)
        self.assertEqual(metrics.messages, 2)
        self.assertEqual(metrics.requests, 1)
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
            )
        ]
        report = build_report(entries, ParseStats())
        text = render_text(report)
        self.assertIn("SREM", text)
        self.assertIn("Payload packets", text)
        data = json.loads(render_json(report))
        self.assertIn("srem", data)
        self.assertEqual(data["srem"]["payload_packets"], 1)


if __name__ == "__main__":
    unittest.main(verbosity=2)
