#!/usr/bin/env python3
import ast
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[4]
BRIDGE = ROOT / "scratch/sumo/current/integration/v2x_bridge_16.py"
SOURCE = BRIDGE.read_text(encoding="utf-8")


def function_body(name, next_name):
    start = SOURCE.index(f"def {name}(")
    end = SOURCE.index(f"\ndef {next_name}(", start)
    return SOURCE[start:end]


class TestSumoBridgeVehiclePublishPhases(unittest.TestCase):

    def test_process_vehicle_accepts_optional_timing_collector(self):
        body = function_body("process_vehicle", "serialize_vehicle_remove")
        self.assertIn("timing_metrics=None", body)

    def test_state_publication_and_denm_have_separate_metrics(self):
        body = function_body("process_vehicle", "serialize_vehicle_remove")
        self.assertIn('"vehicle_state_publish"', body)
        self.assertIn('"vehicle_denm_process"', body)

    def test_each_vehicle_phase_has_a_call_counter(self):
        body = function_body("process_vehicle", "serialize_vehicle_remove")
        self.assertIn('"vehicle_state_publish_calls"', body)
        self.assertIn('"vehicle_denm_process_calls"', body)

    def test_vehicle_publisher_propagates_timing_collector(self):
        body = function_body("publish_vehicle_updates", "serialize_denm_event")
        self.assertIn("timing_metrics=None", body)
        self.assertIn("timing_metrics=timing_metrics", body)

    def test_main_wires_timing_collector_into_vehicle_publisher(self):
        tree = ast.parse(SOURCE)
        main_node = next(
            node for node in tree.body
            if isinstance(node, ast.FunctionDef) and node.name == 'main'
        )

        vehicle_calls = [
            node for node in ast.walk(main_node)
            if isinstance(node, ast.Call)
            and isinstance(node.func, ast.Name)
            and node.func.id == 'publish_vehicle_updates'
        ]

        calls_with_detector = [
            call for call in vehicle_calls
            if any(keyword.arg == 'detector' for keyword in call.keywords)
        ]
        self.assertEqual(len(calls_with_detector), 1)

        keywords = {
            keyword.arg: keyword.value
            for keyword in calls_with_detector[0].keywords
        }

        for argument, expected_name in (
            ('detector', 'detector'),
            ('timing_metrics', 'timing_metrics'),
        ):
            value = keywords.get(argument)
            self.assertIsInstance(
                value,
                ast.Name,
                f'main() must pass {argument} as a named variable',
            )
            self.assertEqual(value.id, expected_name)


if __name__ == "__main__":
    unittest.main(verbosity=2)
