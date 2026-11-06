#!/usr/bin/env python3

import unittest
from pathlib import Path


def find_repository_root(start):
    for candidate in (start.resolve(), *start.resolve().parents):
        if (
            (candidate / "ns3").is_file()
            and (candidate / "scratch" / "CMakeLists.txt").is_file()
        ):
            return candidate
    raise RuntimeError("Não foi possível localizar a raiz do ns-3.")


ROOT = find_repository_root(Path(__file__))
SOURCE = ROOT / (
    "scratch/vanetza_integration/context/"
    "simulation_controller/simulation_controller.cc"
)


def function_body(source, signature):
    start = source.find(signature)
    if start < 0:
        raise AssertionError(f"Function not found: {signature}")

    opening = source.find("{", start)
    if opening < 0:
        raise AssertionError(f"Opening brace not found: {signature}")

    depth = 0
    for index in range(opening, len(source)):
        if source[index] == "{":
            depth += 1
        elif source[index] == "}":
            depth -= 1
            if depth == 0:
                return source[opening + 1:index]

    raise AssertionError(f"Unclosed function body: {signature}")


class TestSpatemTxSuppression(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.source = SOURCE.read_text()
        cls.sender = function_body(
            cls.source,
            "SimulationController::SendSpatemSnapshot()",
        )
        cls.sumo_callback = function_body(
            cls.source,
            "SimulationController::HandleTrafficLightUpdateFromSumo(",
        )

    def test_suppression_flag_is_checked_inside_snapshot_sender(self):
        self.assertIn(
            'std::getenv("V2X_SPATEM_SUPPRESS_TX")',
            self.sender,
            "TX suppression must be controlled by V2X_SPATEM_SUPPRESS_TX",
        )
        self.assertIn(
            'std::string(spatemSuppressTxEnv) == "1"',
            self.sender,
            "Only the explicit value 1 may suppress SPATEM transmission",
        )

    def test_suppression_returns_without_consuming_dirty_snapshot(self):
        guard = (
            "if (spatemSuppressTxEnv != nullptr &&\n"
            '        std::string(spatemSuppressTxEnv) == "1")'
        )
        guard_position = self.sender.find(guard)
        send_position = self.sender.find(
            "m_spatemRuntime->Send(context, input)"
        )

        self.assertGreaterEqual(
            guard_position,
            0,
            "The explicit suppression guard must exist",
        )
        self.assertGreater(
            send_position,
            guard_position,
            "The suppression guard must precede the runtime Send call",
        )

        suppressed_path = self.sender[guard_position:send_position]
        self.assertIn("return;", suppressed_path)
        self.assertIn("TX_SUPPRESSED", suppressed_path)
        self.assertNotIn(
            "m_spatemDirty = false;",
            suppressed_path,
            "Suppression must preserve the accumulated snapshot",
        )

    def test_default_transmission_path_remains_available(self):
        send_position = self.sender.find(
            "m_spatemRuntime->Send(context, input)"
        )
        self.assertGreaterEqual(
            send_position,
            0,
            "The normal SPATEM runtime transmission path must remain",
        )
        self.assertIn("if (accepted)", self.sender)
        self.assertIn("m_spatemDirty = false;", self.sender)

    def test_suppression_does_not_disable_rsu_initialization(self):
        self.assertNotIn(
            "V2X_SPATEM_SUPPRESS_TX",
            self.sumo_callback,
            "TX suppression must not gate the SUMO callback or RSU creation",
        )
        self.assertIn("SpatemEmitterEndpoint::Create(config)", self.sumo_callback)
        self.assertIn(
            "VehicleNetworkBuilder::InitializeSpatemEmitter(*endpoint)",
            self.sumo_callback,
        )
        self.assertIn("runtime->Initialize()", self.sumo_callback)


if __name__ == "__main__":
    unittest.main(verbosity=2)
