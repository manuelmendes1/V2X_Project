#!/usr/bin/env python3
import ast
import importlib.util
import sys
import types
import unittest
from collections import Counter
from pathlib import Path
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[4]
BRIDGE_PATH = ROOT / "scratch/sumo/current/integration/v2x_bridge_16.py"


class FakeTrafficLight:
    def __init__(self):
        self.calls = []

    def _getter(self, name, value):
        def invoke(tls_id):
            self.calls.append(name)
            return value
        return invoke

    def namespace(self):
        return types.SimpleNamespace(
            getProgram=self._getter("getProgram", 2),
            getPhase=self._getter("getPhase", 1),
            getPhaseDuration=self._getter("getPhaseDuration", 82.0),
            getNextSwitch=self._getter("getNextSwitch", 262.0),
            getRedYellowGreenState=self._getter(
                "getRedYellowGreenState", "Gr"
            ),
        )


class FakeSocket:
    def __init__(self):
        self.sent = []

    def sendto(self, payload, address):
        self.sent.append((payload, address))
        return len(payload)


class TestSumoBridgeTlsOperationPhases(unittest.TestCase):

    @classmethod
    def setUpClass(cls):
        if not BRIDGE_PATH.is_file():
            raise RuntimeError(f"Bridge ausente: {BRIDGE_PATH}")

        cls.fake_tls = FakeTrafficLight()

        traci_stub = types.ModuleType("traci")
        traci_stub.trafficlight = cls.fake_tls.namespace()

        spec = importlib.util.spec_from_file_location(
            "v2x_bridge_tls_operation_contract",
            BRIDGE_PATH,
        )
        cls.bridge = importlib.util.module_from_spec(spec)

        with patch.dict(sys.modules, {"traci": traci_stub}):
            sys.modules[spec.name] = cls.bridge
            spec.loader.exec_module(cls.bridge)

    def test_tls_publisher_accepts_optional_timing_collector(self):
        node = next(
            n for n in ast.parse(
                BRIDGE_PATH.read_text(encoding="utf-8")
            ).body
            if isinstance(n, ast.FunctionDef)
            and n.name == "publish_traffic_light_updates"
        )

        args = (
            list(node.args.posonlyargs)
            + list(node.args.args)
            + list(node.args.kwonlyargs)
        )
        self.assertIn(
            "timing_metrics",
            [arg.arg for arg in args],
        )

        defaults = dict(
            zip(
                [arg.arg for arg in node.args.args[-len(node.args.defaults):]],
                node.args.defaults,
            )
        )
        self.assertIsInstance(defaults.get("timing_metrics"), ast.Constant)
        self.assertIsNone(defaults["timing_metrics"].value)

    def test_five_traci_getters_have_individual_metrics(self):
        source = BRIDGE_PATH.read_text(encoding="utf-8")
        tree = ast.parse(source)

        function = next(
            n for n in tree.body
            if isinstance(n, ast.FunctionDef)
            and n.name == "publish_traffic_light_updates"
        )
        body = ast.get_source_segment(source, function)

        expected = (
            "tls_traci_get_program",
            "tls_traci_get_phase",
            "tls_traci_get_phase_duration",
            "tls_traci_get_next_switch",
            "tls_traci_get_ryg",
        )

        for metric in expected:
            with self.subTest(metric=metric):
                self.assertIn(f'"{metric}"', body)

    def test_tls_serialization_transport_and_logging_are_separated(self):
        source = BRIDGE_PATH.read_text(encoding="utf-8")
        tree = ast.parse(source)

        function = next(
            n for n in tree.body
            if isinstance(n, ast.FunctionDef)
            and n.name == "publish_traffic_light_updates"
        )
        body = ast.get_source_segment(source, function)

        expected = (
            "tls_record_serialize",
            "tls_marker_serialize",
            "tls_udp_send",
            "tls_record_log",
            "tls_marker_udp_send",
            "tls_marker_log",
        )

        for metric in expected:
            with self.subTest(metric=metric):
                self.assertIn(f'"{metric}"', body)

    def test_tls_runtime_metrics_preserve_batch_contract(self):
        node = next(
            n for n in ast.parse(
                BRIDGE_PATH.read_text(encoding="utf-8")
            ).body
            if isinstance(n, ast.FunctionDef)
            and n.name == "publish_traffic_light_updates"
        )

        parameters = [
            arg.arg
            for arg in (
                list(node.args.posonlyargs)
                + list(node.args.args)
                + list(node.args.kwonlyargs)
            )
        ]
        self.assertIn(
            "timing_metrics",
            parameters,
            "TLS publisher has no timing_metrics parameter",
        )

        sock = FakeSocket()
        metrics = self.bridge.BridgeStepTiming(top_limit=8)
        logs = []
        self.fake_tls.calls.clear()

        controlled_links = (
            (("in0", "out0", "via0"),),
            (("in1", "out1", "via1"),),
        )

        with patch.object(self.bridge, "log", side_effect=logs.append):
            result = self.bridge.publish_traffic_light_updates(
                sock,
                "tls0",
                controlled_links,
                100_000,
                timing_metrics=metrics,
            )

        self.assertEqual(result, 2)
        self.assertEqual(
            Counter(self.fake_tls.calls),
            Counter({
                "getProgram": 1,
                "getPhase": 1,
                "getPhaseDuration": 1,
                "getNextSwitch": 1,
                "getRedYellowGreenState": 1,
            }),
        )

        # Two TLS state datagrams plus one complete-batch marker.
        self.assertEqual(len(sock.sent), 3)

        # Two log records per link plus one completion-marker log.
        self.assertEqual(len(logs), 5)

        snapshot = metrics.snapshot()
        durations = snapshot["durations_ms"]
        events = snapshot["top_events"]

        expected_samples = {
            "tls_traci_get_program": 1,
            "tls_traci_get_phase": 1,
            "tls_traci_get_phase_duration": 1,
            "tls_traci_get_next_switch": 1,
            "tls_traci_get_ryg": 1,
            "tls_record_serialize": 1,
            "tls_marker_serialize": 1,
            "tls_udp_send": 2,
            "tls_record_log": 4,
            "tls_marker_udp_send": 1,
            "tls_marker_log": 1,
        }

        for metric, expected_count in expected_samples.items():
            with self.subTest(metric=metric):
                self.assertEqual(
                    durations[metric]["samples"],
                    expected_count,
                )
                self.assertEqual(
                    len(events[metric]),
                    expected_count,
                )
                for event in events[metric]:
                    self.assertEqual(
                        event["logical_time_us"],
                        100_000,
                    )

    def test_tls_metrics_use_normalized_timestamp_without_changing_wire_timestamp(self):
        sock = FakeSocket()
        metrics = self.bridge.BridgeStepTiming(top_limit=8)
        logs = []
        self.fake_tls.calls.clear()

        controlled_links = (
            (("in0", "out0", "via0"),),
            (("in1", "out1", "via1"),),
        )

        with patch.object(self.bridge, "log", side_effect=logs.append):
            with patch.object(
                self.bridge,
                "serialize_tls_step_complete",
                wraps=self.bridge.serialize_tls_step_complete,
            ) as marker_serializer:
                result = self.bridge.publish_traffic_light_updates(
                    sock,
                    "tls0",
                    controlled_links,
                    0,
                    timing_metrics=metrics,
                    metrics_timestamp_us=1,
                )

        self.assertEqual(result, 2)
        marker_serializer.assert_called_once_with("tls0", 0, 2)

        snapshot = metrics.snapshot()
        events = snapshot["top_events"]

        expected_metrics = (
            "tls_traci_get_program",
            "tls_traci_get_phase",
            "tls_traci_get_phase_duration",
            "tls_traci_get_next_switch",
            "tls_traci_get_ryg",
            "tls_record_serialize",
            "tls_marker_serialize",
            "tls_udp_send",
            "tls_record_log",
            "tls_marker_udp_send",
            "tls_marker_log",
        )

        for metric in expected_metrics:
            with self.subTest(metric=metric):
                self.assertTrue(events[metric], f"Missing events for {metric}")
                for event in events[metric]:
                    self.assertEqual(event["logical_time_us"], 1)

    def test_main_wires_tls_timing_collector_and_step_marker_metrics(self):
        source = BRIDGE_PATH.read_text(encoding="utf-8")
        tree = ast.parse(source)

        main_node = next(
            n for n in tree.body
            if isinstance(n, ast.FunctionDef)
            and n.name == "main"
        )
        main_source = ast.get_source_segment(source, main_node)

        tls_calls = [
            node for node in ast.walk(main_node)
            if isinstance(node, ast.Call)
            and isinstance(node.func, ast.Name)
            and node.func.id == "publish_traffic_light_updates"
        ]
        self.assertEqual(len(tls_calls), 1)

        self.assertTrue(
            any(
                keyword.arg == "timing_metrics"
                and isinstance(keyword.value, ast.Name)
                and keyword.value.id == "timing_metrics"
                for keyword in tls_calls[0].keywords
            ),
            "main() must pass timing_metrics to the TLS publisher",
        )

        self.assertTrue(
            any(
                keyword.arg == "metrics_timestamp_us"
                and isinstance(keyword.value, ast.Name)
                and keyword.value.id == "timestamp_us"
                for keyword in tls_calls[0].keywords
            ),
            "main() must pass the normalized timestamp to TLS metrics",
        )
        self.assertIn('"step_end_udp_send"', main_source)
        self.assertIn('"step_end_log"', main_source)


if __name__ == "__main__":
    unittest.main(verbosity=2)
