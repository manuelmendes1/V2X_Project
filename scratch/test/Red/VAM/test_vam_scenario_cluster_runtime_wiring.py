#!/usr/bin/env python3

"""Structural contract for the runtime VAM cluster lifecycle caller.

The scenario subject declaration is explicit: a cluster is never inferred
from SUMO mobility, person IDs or station IDs. Activation applies the
declared cluster through the lifecycle API and rolls back on rejection.
"""

import unittest
from pathlib import Path


ROOT = Path(__file__).resolve().parents[4]
HEADER = (
    ROOT
    / "scratch/vanetza_integration/context/"
      "simulation_controller/simulation_controller.h"
)
CONTROLLER = (
    ROOT
    / "scratch/vanetza_integration/context/"
      "simulation_controller/simulation_controller.cc"
)
FACTORY = (
    ROOT
    / "scratch/vanetza_integration/vam/scenario/"
      "vam_scenario_subjects.cc"
)


def braced_block_after(source: str, marker: str) -> str:
    start = source.find(marker)
    if start < 0:
        return ""

    opening = source.find("{", start)
    if opening < 0:
        return ""

    depth = 0
    for index in range(opening, len(source)):
        if source[index] == "{":
            depth += 1
        elif source[index] == "}":
            depth -= 1
            if depth == 0:
                return source[opening + 1:index]

    return ""


class TestVamScenarioClusterRuntimeWiring(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.header = HEADER.read_text()
        cls.controller = CONTROLLER.read_text()
        cls.factory = FACTORY.read_text()

    def test_scenario_config_declares_cluster_explicitly(self):
        self.assertIn(
            "struct VamVruScenarioSubjectClusterConfig",
            self.header,
        )
        self.assertIn(
            "vanetza_integration::vam::VamClusterId clusterId;",
            self.header,
        )
        self.assertIn(
            "vanetza_integration::vam::VamClusterInformation information;",
            self.header,
        )
        self.assertIn(
            "std::optional<VamVruScenarioSubjectClusterConfig> cluster{};",
            self.header,
        )

    def test_configuration_validates_declared_cluster_payload(self):
        marker = "if (subject.cluster.has_value())"
        self.assertIn(marker, self.controller)
        validation = braced_block_after(self.controller, marker)
        self.assertIn("clusterId.value == 0", validation)
        self.assertIn("ValidateVamClusterInformation", validation)
        self.assertIn("must match the", validation)

    def test_activation_applies_create_cluster_through_lifecycle(self):
        marker = "SimulationController::ApplyVamVruScenarioSubjectConfiguration("
        block = braced_block_after(self.controller, marker)
        self.assertTrue(block, "SCENARIO_ACTIVATION_BLOCK_MISSING")
        self.assertIn("subject.cluster.has_value()", block)
        self.assertIn(
            "ApplyVruSubjectClusterLifecycle(",
            block,
        )
        self.assertIn(
            "vanetza_integration::vam::CreateCluster{",
            block,
        )
        self.assertIn("CLUSTER_CREATION_REJECTED", block)
        self.assertIn("DeactivateVruSubject(personId)", block)

    def test_evaluator_factory_declares_nonzero_cluster_for_ego(self):
        block = braced_block_after(
            self.factory,
            "MakeVamEvaluationScenarioSubjects(std::size_t count)",
        )
        self.assertIn("vam-eval-ego-001", block)
        self.assertIn("kEvaluationClusterId = 7U", self.factory)
        self.assertIn(
            "VamVruScenarioSubjectClusterConfig{",
            block,
        )
        self.assertIn("MakeEvaluationClusterInformation()", block)
        self.assertIn("VamClusterId{kEvaluationClusterId}", self.factory)
        self.assertIn(
            "VamClusterProfile::Pedestrian",
            self.factory,
        )


if __name__ == "__main__":
    unittest.main(verbosity=2)
