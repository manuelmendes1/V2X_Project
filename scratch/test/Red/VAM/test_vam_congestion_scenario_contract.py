#!/usr/bin/env python3

"""Contract for the explicit VRU count used by congestion runs."""

import unittest
from pathlib import Path


ROOT = Path(__file__).resolve().parents[4]
HEADER = (
    ROOT / "scratch/vanetza_integration/vam/scenario/"
    "vam_scenario_subjects.h"
)
SOURCE = (
    ROOT / "scratch/vanetza_integration/vam/scenario/"
    "vam_scenario_subjects.cc"
)
MAIN = ROOT / "scratch/v2x/v2x_sumo.cc"


class TestVamCongestionScenarioContract(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.header = HEADER.read_text()
        cls.source = SOURCE.read_text()
        cls.main = MAIN.read_text()

    def test_factory_has_explicit_count_overload(self):
        self.assertIn(
            "MakeVamEvaluationScenarioSubjects(std::size_t count);",
            self.header,
        )
        self.assertIn(
            "MakeVamEvaluationScenarioSubjects(std::size_t count)",
            self.source,
        )
        self.assertIn("vam-eval-peer-\"", self.source)

    def test_cli_validates_and_uses_count(self):
        self.assertIn('"vamEvaluationVruCount"', self.main)
        self.assertIn(
            "--vamEvaluationVruCount must be within",
            self.main,
        )
        self.assertIn(
            "MakeVamEvaluationScenarioSubjects(vamEvaluationVruCount)",
            self.main,
        )


if __name__ == "__main__":
    unittest.main(verbosity=2)
