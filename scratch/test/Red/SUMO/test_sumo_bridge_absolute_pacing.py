#!/usr/bin/env python3
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[4]
BRIDGE = ROOT / "scratch/sumo/current/integration/v2x_bridge_16.py"
SOURCE = BRIDGE.read_text(encoding="utf-8")


class TestSumoBridgeAbsolutePacing(unittest.TestCase):

    def test_deadline_is_initialized_before_the_loop(self):
        loop = SOURCE.index(
            "        while should_continue_simulation_us("
        )
        initialization = SOURCE.rfind(
            "        next_step_deadline = None",
            0,
            loop,
        )
        self.assertNotEqual(initialization, -1)
        self.assertLess(initialization, loop)

    def test_first_cycle_anchors_the_deadline_once(self):
        loop = SOURCE.index(
            "        while should_continue_simulation_us("
        )
        cycle = SOURCE.index(
            "            cycle_started_ns = time.perf_counter_ns()",
            loop,
        )
        guard = SOURCE.index(
            "            if next_step_deadline is None:",
            cycle,
        )
        anchor = SOURCE.index(
            "                next_step_deadline = time.monotonic()",
            guard,
        )
        self.assertLess(cycle, guard)
        self.assertLess(guard, anchor)

    def test_deadline_advances_by_fixed_step_before_sleep(self):
        loop = SOURCE.index(
            "        while should_continue_simulation_us("
        )
        advance = SOURCE.index(
            "            next_step_deadline += STEP_LENGTH",
            loop,
        )
        remaining = SOURCE.index(
            "            remaining = next_step_deadline - time.monotonic()",
            advance,
        )
        self.assertLess(advance, remaining)

    def test_relative_per_cycle_pacing_is_removed(self):
        self.assertNotIn(
            "STEP_LENGTH - (time.monotonic() - step_started)",
            SOURCE,
        )
        self.assertNotIn(
            "step_started = time.monotonic()",
            SOURCE,
        )


if __name__ == "__main__":
    unittest.main(verbosity=2)
