#!/usr/bin/env python3

import unittest
from pathlib import Path


ROOT = Path(__file__).resolve().parents[4]
SOURCE = (
    ROOT
    / "scratch/vanetza_integration/context/simulation_sync/simulation_sync.cc"
)


def extract_function(source, signature):
    start = source.index(signature)
    opening = source.index("{", start)
    depth = 0

    for index in range(opening, len(source)):
        if source[index] == "{":
            depth += 1
        elif source[index] == "}":
            depth -= 1
            if depth == 0:
                return source[opening + 1:index]

    raise AssertionError("Unbalanced function body")


class TestFirstVehicleStateBeforeRuntime(unittest.TestCase):

    @classmethod
    def setUpClass(cls):
        cls.source = SOURCE.read_text()
        cls.body = extract_function(
            cls.source,
            "void SimulationSync::ProcessVehicle(",
        )

    def test_first_sumo_snapshot_is_applied_before_runtime_creation(self):
        registry_index = self.body.find("registry.CreateOrGet(")
        apply_index = self.body.find(
            "VehicleStateUpdater::Apply(*state, parsedVs);"
        )
        factory_index = self.body.find(
            "VehicleFactory::CreateVehicle(parsedVs.identity.vehId);"
        )

        self.assertGreaterEqual(
            registry_index, 0,
            "PERSISTENT_VEHICLE_STATE_NOT_ACQUIRED",
        )
        self.assertGreaterEqual(
            apply_index, 0,
            "SUMO_SNAPSHOT_NOT_APPLIED",
        )
        self.assertGreaterEqual(
            factory_index, 0,
            "VEHICLE_FACTORY_CALL_NOT_FOUND",
        )

        self.assertLess(
            registry_index,
            apply_index,
            "STATE_MUST_EXIST_BEFORE_FIRST_SNAPSHOT_APPLICATION",
        )
        self.assertLess(
            apply_index,
            factory_index,
            "FIRST_SUMO_SNAPSHOT_MUST_PRECEDE_RUNTIME_INITIALIZATION",
        )


if __name__ == "__main__":
    unittest.main(verbosity=2)
