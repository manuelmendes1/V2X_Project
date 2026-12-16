#!/usr/bin/env python3

"""RED contract for the SSEM responder scenario configuration."""

import unittest
from pathlib import Path


ROOT = Path(__file__).resolve().parents[4]
CONTEXT_H = (
    ROOT / "scratch/vanetza_integration/context/simulation_context/"
    "simulation_context.h"
)
CONTEXT_CC = (
    ROOT / "scratch/vanetza_integration/context/simulation_context/"
    "simulation_context.cc"
)
CLI = ROOT / "scratch/v2x/v2x_sumo.cc"
RUNTIME = (
    ROOT / "scratch/vanetza_integration/vanetza_runtime/vanetza_runtime.cc"
)


class TestSsemResponderCli(unittest.TestCase):

    @classmethod
    def setUpClass(cls):
        cls.context_h = CONTEXT_H.read_text()
        cls.context_cc = CONTEXT_CC.read_text()
        cls.cli = CLI.read_text()
        cls.runtime = RUNTIME.read_text()

    def test_context_flag_defaults_to_false(self):
        self.assertIn(
            "extern bool sremSsemResponderEnabled;", self.context_h
        )
        self.assertIn(
            "bool sremSsemResponderEnabled = false;", self.context_cc
        )

    def test_cli_exposes_opt_in_flag(self):
        self.assertIn('"enableSremSsemResponder"', self.cli)
        self.assertIn(
            "SimulationContext::sremSsemResponderEnabled", self.cli
        )

    def test_runtime_initializes_responder_from_context(self):
        self.assertIn(
            "SetSsemResponderEnabled(", self.runtime
        )
        self.assertIn(
            "SimulationContext::sremSsemResponderEnabled", self.runtime
        )


if __name__ == "__main__":
    unittest.main(verbosity=2)
