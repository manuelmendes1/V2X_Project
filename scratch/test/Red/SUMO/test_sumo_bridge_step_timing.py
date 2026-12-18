import importlib.util
import sys
import types
import unittest
from pathlib import Path
from unittest.mock import patch


ROOT = Path(__file__).resolve().parents[4]
BRIDGE_PATH = (
    ROOT / "scratch/sumo/current/integration/v2x_bridge_16.py"
)


class TestSumoBridgeStepTiming(unittest.TestCase):

    @classmethod
    def setUpClass(cls):
        if not BRIDGE_PATH.is_file():
            raise RuntimeError(f"Bridge ausente: {BRIDGE_PATH}")

        stub = types.ModuleType("traci")
        spec = importlib.util.spec_from_file_location(
            "v2x_bridge_step_timing_contract",
            BRIDGE_PATH,
        )
        cls.bridge = importlib.util.module_from_spec(spec)

        with patch.dict(sys.modules, {"traci": stub}):
            sys.modules[spec.name] = cls.bridge
            spec.loader.exec_module(cls.bridge)

    def test_timing_collector_exposes_required_api(self):
        timing_type = getattr(
            self.bridge,
            "BridgeStepTiming",
            None,
        )
        self.assertIsNotNone(
            timing_type,
            "BRIDGE_STEP_TIMING_CLASS_MISSING",
        )

        metrics = timing_type()
        self.assertTrue(callable(metrics.record_duration))
        self.assertTrue(callable(metrics.record_count))
        self.assertTrue(callable(metrics.step_completed))
        self.assertTrue(callable(metrics.snapshot))

    def test_duration_statistics_use_nearest_rank_percentiles(self):
        metrics = self.bridge.BridgeStepTiming()

        for value in (1_000_000, 2_000_000, 3_000_000, 4_000_000):
            metrics.record_duration("vehicle_publish", value)

        result = metrics.snapshot()
        stats = result["durations_ms"]["vehicle_publish"]

        self.assertEqual(stats["samples"], 4)
        self.assertAlmostEqual(stats["mean"], 2.5)
        self.assertAlmostEqual(stats["p95"], 4.0)
        self.assertAlmostEqual(stats["p99"], 4.0)
        self.assertAlmostEqual(stats["max"], 4.0)

    def test_sample_storage_is_bounded(self):
        metrics = self.bridge.BridgeStepTiming(sample_limit=3)

        for value in (1_000_000, 2_000_000, 3_000_000, 4_000_000):
            metrics.record_duration("cycle_total", value)

        stats = metrics.snapshot()["durations_ms"]["cycle_total"]

        self.assertEqual(stats["samples"], 3)
        self.assertAlmostEqual(stats["mean"], 3.0)
        self.assertAlmostEqual(stats["max"], 4.0)

    def test_top_events_are_bounded_and_keep_logical_context(self):
        metrics = self.bridge.BridgeStepTiming(
            sample_limit=2,
            top_limit=2,
        )

        metrics.record_event(
            "vehicle_publish",
            4_000_000,
            logical_time_us=100_000,
        )
        metrics.record_event(
            "vehicle_publish",
            10_000_000,
            logical_time_us=200_000,
        )
        metrics.record_event(
            "vehicle_publish",
            7_000_000,
            logical_time_us=300_000,
        )

        events = metrics.snapshot()["top_events"]["vehicle_publish"]

        self.assertEqual(len(events), 2)
        self.assertEqual(
            [event["duration_ms"] for event in events],
            [10.0, 7.0],
        )
        self.assertEqual(
            [event["logical_time_us"] for event in events],
            [200_000, 300_000],
        )

    def test_top_events_keep_vehicle_identity(self):
        metrics = self.bridge.BridgeStepTiming(top_limit=2)

        metrics.record_event(
            "vehicle_traci_get_position",
            9_000_000,
            logical_time_us=195_400_000,
            vehicle_id="veh17",
        )

        event = metrics.snapshot()["top_events"][
            "vehicle_traci_get_position"
        ][0]

        self.assertEqual(event["logical_time_us"], 195_400_000)
        self.assertEqual(event["vehicle_id"], "veh17")
        self.assertEqual(event["duration_ms"], 9.0)

    def test_top_event_metadata_is_validated(self):
        metrics = self.bridge.BridgeStepTiming()

        with self.assertRaises((TypeError, ValueError)):
            metrics.record_event(
                "vehicle_publish",
                1,
                logical_time_us=True,
            )

        with self.assertRaises((TypeError, ValueError)):
            metrics.record_event(
                "vehicle_publish",
                1,
                vehicle_id="",
            )


    def test_step_aggregates_sum_calls_and_slowest_vehicle(self):
        metrics = self.bridge.BridgeStepTiming(top_limit=4)
        step = 179_400_000

        metrics.record_event(
            "vehicle_traci_get_position",
            8_000_000,
            logical_time_us=step,
            vehicle_id="veh1",
        )
        metrics.record_event(
            "vehicle_traci_get_position",
            2_000_000,
            logical_time_us=step,
            vehicle_id="veh2",
        )
        metrics.record_event(
            "vehicle_state_publish",
            12_000_000,
            logical_time_us=step,
            vehicle_id="veh1",
        )
        metrics.record_event(
            "vehicle_publish",
            25_000_000,
            logical_time_us=step,
        )
        metrics.record_event(
            "cycle_total",
            140_000_000,
            logical_time_us=step,
        )

        result = metrics.snapshot()
        self.assertEqual(result["pending_step_count"], 0)
        self.assertEqual(len(result["top_steps"]), 1)

        record = result["top_steps"][0]
        self.assertEqual(record["logical_time_us"], step)
        self.assertAlmostEqual(record["cycle_total_ms"], 140.0)

        position = record["phases"]["vehicle_traci_get_position"]
        self.assertEqual(position["calls"], 2)
        self.assertAlmostEqual(position["total_ms"], 10.0)
        self.assertAlmostEqual(position["max_ms"], 8.0)
        self.assertEqual(position["max_vehicle_id"], "veh1")

        publish = record["phases"]["vehicle_publish"]
        self.assertEqual(publish["calls"], 1)
        self.assertAlmostEqual(publish["total_ms"], 25.0)

    def test_step_aggregate_top_n_is_bounded_and_sorted(self):
        metrics = self.bridge.BridgeStepTiming(top_limit=2)

        for timestamp, duration in (
            (100_000, 10_000_000),
            (200_000, 30_000_000),
            (300_000, 20_000_000),
        ):
            metrics.record_event(
                "vehicle_publish",
                duration // 2,
                logical_time_us=timestamp,
            )
            metrics.record_event(
                "cycle_total",
                duration,
                logical_time_us=timestamp,
            )

        steps = metrics.snapshot()["top_steps"]

        self.assertEqual(len(steps), 2)
        self.assertEqual(
            [record["logical_time_us"] for record in steps],
            [200_000, 300_000],
        )
        self.assertEqual(
            [record["cycle_total_ms"] for record in steps],
            [30.0, 20.0],
        )



    def test_step_and_entity_counts_are_accumulated(self):
        metrics = self.bridge.BridgeStepTiming()

        metrics.step_completed()
        metrics.step_completed()
        metrics.record_count("vehicles", 12)
        metrics.record_count("vehicles", 8)
        metrics.record_count("persons", 3)
        metrics.record_count("tls_records", 2)

        result = metrics.snapshot()

        self.assertEqual(result["steps"], 2)
        self.assertEqual(result["counts"]["vehicles"], 20)
        self.assertEqual(result["counts"]["persons"], 3)
        self.assertEqual(result["counts"]["tls_records"], 2)

    def test_invalid_timing_samples_are_rejected(self):
        metrics = self.bridge.BridgeStepTiming()

        for value in (-1, True, 1.5, "1000"):
            with self.subTest(value=value):
                with self.assertRaises((TypeError, ValueError)):
                    metrics.record_duration("invalid", value)

    def test_invalid_counts_are_rejected(self):
        metrics = self.bridge.BridgeStepTiming()

        for value in (-1, True, 1.5, "2"):
            with self.subTest(value=value):
                with self.assertRaises((TypeError, ValueError)):
                    metrics.record_count("vehicles", value)

    def test_main_loop_wires_all_required_timing_phases(self):
        source = BRIDGE_PATH.read_text(encoding="utf-8")

        required = (
            "vehicle_ids",
            "vehicle_publish",
            "person_ids",
            "person_publish",
            "tls_publish",
            "receive_from_ns3",
            "traci_simulation_step",
            "work_total",
            "pacing_sleep",
            "cycle_total",
        )

        self.assertIn("BridgeStepTiming(", source)
        self.assertIn("time.perf_counter_ns()", source)

        for phase in required:
            with self.subTest(phase=phase):
                self.assertIn(
                    f'"{phase}"',
                    source,
                    f"TIMING_PHASE_NOT_INSTRUMENTED: {phase}",
                )


if __name__ == "__main__":
    unittest.main(verbosity=2)
