#!/usr/bin/env python3
import ast
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[4]
BRIDGE = ROOT / "scratch/sumo/current/integration/v2x_bridge_16.py"
SOURCE = BRIDGE.read_text(encoding="utf-8")
TREE = ast.parse(SOURCE)


def function_source(name):
    for node in TREE.body:
        if isinstance(node, (ast.FunctionDef, ast.AsyncFunctionDef)):
            if node.name == name:
                return ast.get_source_segment(SOURCE, node)
    raise AssertionError(f"Function not found: {name}")


def function_node(name):
    for node in TREE.body:
        if isinstance(node, (ast.FunctionDef, ast.AsyncFunctionDef)):
            if node.name == name:
                return node
    raise AssertionError(f"Function not found: {name}")


def accepts_timing_metrics(name):
    node = function_node(name)
    return any(
        argument.arg == "timing_metrics"
        for argument in node.args.args
    )


class TestSumoBridgeVehicleOperationPhases(unittest.TestCase):

    def test_timing_helper_records_duration_and_call_count(self):
        vehicle_body = function_source("_record_vehicle_phase")
        duration_body = function_source("_record_timed_duration")

        self.assertIn("_record_timed_duration", vehicle_body)
        self.assertIn("record_count", vehicle_body)
        self.assertIn("record_duration", duration_body)
        self.assertIn("record_event", duration_body)

    def test_vehicle_state_reader_accepts_timing_collector(self):
        self.assertTrue(accepts_timing_metrics("send_vehicle_to_ns3"))

    def test_vehicle_state_operations_are_measured_separately(self):
        reader_body = function_source("_read_vehicle_sample")
        publisher_body = function_source("send_vehicle_to_ns3")
        for metric in (
            "vehicle_state_traci_read",
            "vehicle_geo_convert",
            "vehicle_udp_send",
            "vehicle_state_log",
        ):
            owner = (
                reader_body
                if metric == "vehicle_state_traci_read"
                else publisher_body
            )
            with self.subTest(metric=metric):
                self.assertIn(metric, owner)

    def test_denm_processor_accepts_timing_collector(self):
        self.assertTrue(
            accepts_timing_metrics("emit_denm_event_for_vehicle")
        )

    def test_denm_operations_are_measured_separately(self):
        body = function_source("emit_denm_event_for_vehicle")
        for metric in (
            "vehicle_denm_traci_read",
            "vehicle_denm_detector_evaluate",
            "vehicle_denm_emit",
        ):
            with self.subTest(metric=metric):
                self.assertIn(metric, body)

    def test_process_vehicle_propagates_timing_collector(self):
        body = function_source("process_vehicle")
        self.assertIn(
            "timing_metrics=timing_metrics",
            body,
        )
        self.assertIn("send_vehicle_to_ns3", body)
        self.assertIn("emit_denm_event_for_vehicle", body)


if __name__ == "__main__":
    unittest.main(verbosity=2)
