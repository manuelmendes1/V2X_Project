from pathlib import Path
import re
import unittest


ROOT = Path(__file__).resolve().parents[4]
SOURCE = (
    ROOT
    / "scratch/vanetza_integration/context/simulation_controller/"
      "simulation_controller.cc"
)


def extract_function(source: str, signature: str) -> str:
    assert source.count(signature) == 1, (
        f"Expected exactly one definition of {signature}"
    )

    start = source.index(signature)
    opening_brace = source.index("{", start)

    depth = 0
    for index in range(opening_brace, len(source)):
        if source[index] == "{":
            depth += 1
        elif source[index] == "}":
            depth -= 1
            if depth == 0:
                return source[start:index + 1]

    raise AssertionError(f"Could not find end of {signature}")

class TestVamVehicleReceptionDrain(unittest.TestCase):
    def test_vehicle_runtime_vam_queue_is_drained(self):
        source = SOURCE.read_text()
        function = extract_function(
            source,
            "SimulationController::DrainVamReceptionQueues()",
        )

        assert "VehicleRegistry::Instance().GetAllVehicles()" in function
        assert "for (const auto& [vehicleId, vehiclePtr] : vehicles)" in function
        assert "if (!vehiclePtr)" in function
        assert "VehicleState& receiver = *vehiclePtr;" in function
        assert re.search(
            r"if\s*\(\s*!receiver\.runtime\s*\|\|\s*"
            r"!receiver\.runtime->IsInitialized\(\)\s*\)",
            function,
        )
        assert re.search(
            r"while\s*\(\s*receiver\.runtime->TryReceiveVam\(message\)\s*\)",
            function,
        )
        assert '"[VAM_APP_RX] DELIVER_OK"' in function
        assert "receiver.identity.stationId" in function
        assert "message.originatingStation.stationId.value" in function


    def test_vru_endpoint_vam_queue_drain_is_preserved(self):
        source = SOURCE.read_text()
        function = extract_function(
            source,
            "SimulationController::DrainVamReceptionQueues()",
        )

        assert "m_vamVruEndpointStore.ForEachActive(" in function
        assert "endpoint.Runtime()" in function
        assert "runtime->TryReceiveVam(message)" in function


    def test_vehicle_and_vru_drain_paths_are_both_present(self):
        source = SOURCE.read_text()
        function = extract_function(
            source,
            "SimulationController::DrainVamReceptionQueues()",
        )

        vehicle_drain = function.index(
            "VehicleRegistry::Instance().GetAllVehicles()"
        )
        vru_drain = function.index(
            "m_vamVruEndpointStore.ForEachActive("
        )

        assert vehicle_drain < vru_drain
