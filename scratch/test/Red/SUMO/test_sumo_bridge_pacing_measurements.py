#!/usr/bin/env python3
import re
import unittest
from pathlib import Path


ROOT = Path(__file__).resolve().parents[4]
BRIDGE = ROOT / "scratch/sumo/current/integration/v2x_bridge_16.py"
SOURCE = BRIDGE.read_text(encoding="utf-8")


class TestSumoBridgePacingMeasurements(unittest.TestCase):

    def test_requested_actual_and_overshoot_metrics_are_recorded(self):
        for metric in (
            "pacing_requested_sleep",
            "pacing_actual_sleep",
            "pacing_overshoot",
        ):
            with self.subTest(metric=metric):
                self.assertRegex(
                    SOURCE,
                    rf'_record_timed_duration\(\s*timing_metrics\s*,\s*"{metric}"\s*,',
                )

    def test_requested_sleep_is_derived_from_remaining_seconds(self):
        self.assertRegex(
            SOURCE,
            r"pacing_requested_sleep_ns\s*=\s*max\(\s*0,\s*"
            r"int\(round\(remaining\s*\*\s*1_000_000_000\)\)\s*,?\s*\)",
        )

    def test_actual_sleep_measurement_brackets_time_sleep(self):
        start = SOURCE.index(
            "sleep_started_ns = time.perf_counter_ns()"
        )
        sleep = SOURCE.index("time.sleep(remaining)", start)

        # Normalize whitespace so formatting and line wrapping do not
        # affect this structural assertion.
        after_sleep = SOURCE[sleep:]
        normalized = " ".join(after_sleep.split())
        expected = (
            "pacing_actual_sleep_ns = ( "
            "time.perf_counter_ns() - sleep_started_ns )"
        )
        self.assertIn(expected, normalized)

        finish = sleep + after_sleep.index(
            "pacing_actual_sleep_ns ="
        )
        self.assertLess(start, sleep)
        self.assertLess(sleep, finish)

    def test_overshoot_is_non_negative_actual_minus_requested(self):
        self.assertRegex(
            SOURCE,
            r"pacing_overshoot_ns\s*=\s*max\(\s*0,\s*"
            r"pacing_actual_sleep_ns\s*-\s*pacing_requested_sleep_ns\s*,?\s*\)",
        )

    def test_legacy_pacing_sleep_metric_is_preserved(self):
        self.assertRegex(
            SOURCE,
            r'_record_timed_duration\(\s*timing_metrics\s*,\s*"pacing_sleep"\s*,'
            r"\s*pacing_actual_sleep_ns\s*\,",
        )


if __name__ == "__main__":
    unittest.main(verbosity=2)
