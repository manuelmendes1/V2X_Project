#!/usr/bin/env python3

import unittest
from pathlib import Path


ROOT = Path(__file__).resolve().parents[4]
MAIN = ROOT / "scratch/v2x/v2x_sumo.cc"
CONTROLLER = (
    ROOT / "scratch/vanetza_integration/context/"
    "simulation_controller/simulation_controller.cc"
)
CONTROLLER_HEADER = (
    ROOT / "scratch/vanetza_integration/context/"
    "simulation_controller/simulation_controller.h"
)


class TestVamGenerationCliContract(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.main = MAIN.read_text()
        cls.controller = CONTROLLER.read_text()
        cls.header = CONTROLLER_HEADER.read_text()

    def test_help_describes_generation_and_transmission(self):
        self.assertIn('"enableVamGeneration"', self.main)
        start = self.main.find('"enableVamGeneration"')
        end = self.main.find("cmd.AddValue", start + 1)
        block = self.main[start:end]

        self.assertIn("geração", block)
        self.assertIn("transmissão", block)
        self.assertIn("--vamPkiDir", block)
        self.assertIn("--vamCredentialMapFile", block)
        self.assertNotIn("não transmite VAM", block)

    def test_no_stale_evaluation_only_mode_is_advertised(self):
        self.assertNotIn("mode=EVALUATION_ONLY", self.controller)
        self.assertIn("mode=TX_ENABLED", self.controller)

    def test_controller_header_does_not_deny_transmission(self):
        self.assertNotIn(
            "This does not encode, sign,\n    // or transmit VAM packets",
            self.header,
        )
        self.assertIn("generation and transmission", self.header)


if __name__ == "__main__":
    unittest.main(verbosity=2)
