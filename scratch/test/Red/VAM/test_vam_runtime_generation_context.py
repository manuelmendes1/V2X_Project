#!/usr/bin/env python3

"""Contract for explicit scenario-owned VBS generation context inputs."""

import unittest
from pathlib import Path


ROOT = Path(__file__).resolve().parents[4]
CONTEXT_H = (
    ROOT / "scratch/vanetza_integration/context/"
    "simulation_context/simulation_context.h"
)
CONTEXT_CC = (
    ROOT / "scratch/vanetza_integration/context/"
    "simulation_context/simulation_context.cc"
)
CONTROLLER = (
    ROOT / "scratch/vanetza_integration/context/"
    "simulation_controller/simulation_controller.cc"
)
MAIN = ROOT / "scratch/v2x/v2x_sumo.cc"


class TestVamRuntimeGenerationContext(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.context_h = CONTEXT_H.read_text()
        cls.context_cc = CONTEXT_CC.read_text()
        cls.controller = CONTROLLER.read_text()
        cls.main = MAIN.read_text()

    def test_context_has_explicit_optional_inputs(self):
        self.assertIn(
            "extern std::optional<std::uint32_t> vamDccTGenVamMs;",
            self.context_h,
        )
        self.assertIn(
            "extern std::optional<double>\n"
            "        vamTrajectoryInterceptionProbabilityPercent;",
            self.context_h,
        )
        self.assertIn(
            "std::optional<std::uint32_t> vamDccTGenVamMs;",
            self.context_cc,
        )

    def test_cli_declares_and_validates_explicit_inputs(self):
        self.assertIn('"vamDccTGenVamMs"', self.main)
        self.assertIn(
            '"vamTrajectoryInterceptionProbabilityPercent"',
            self.main,
        )
        self.assertIn(
            "vamDccTGenVamMs == 0\n            ? std::nullopt",
            self.main,
        )
        self.assertIn("--vamDccTGenVamMs must be 0 or within", self.main)
        self.assertIn(
            "--vamTrajectoryInterceptionProbabilityPercent must be NaN",
            self.main,
        )

    def test_controller_feeds_generation_context(self):
        self.assertIn(
            "context.dccTGenVamMs = SimulationContext::vamDccTGenVamMs;",
            self.controller,
        )
        self.assertIn(
            "context.trajectoryInterceptionProbabilityPercent =\n"
            "        SimulationContext::vamTrajectoryInterceptionProbabilityPercent;",
            self.controller,
        )


if __name__ == "__main__":
    unittest.main(verbosity=2)
