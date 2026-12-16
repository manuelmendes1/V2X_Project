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
HEADER = ROOT / (
    "scratch/vanetza_integration/context/"
    "simulation_controller/simulation_controller.h"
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


class TestSpatemPollBatch(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.source = SOURCE.read_text()
        cls.header = HEADER.read_text()

    def test_poll_sends_snapshot_after_draining_udp_batch(self):
        body = function_body(
            self.source,
            "SimulationController::PollLoop()",
        )
        poll_position = body.find("SumoAdapter::Poll();")
        send_position = body.find("SendSpatemSnapshot();")

        self.assertGreaterEqual(poll_position, 0)
        self.assertGreaterEqual(
            send_position,
            0,
            "PollLoop must request one SPATEM snapshot per UDP batch",
        )
        self.assertLess(poll_position, send_position)
        self.assertEqual(body.count("SendSpatemSnapshot();"), 1)

    def test_tls_callback_only_stages_records(self):
        body = function_body(
            self.source,
            "SimulationController::HandleTrafficLightUpdateFromSumo(",
        )

        self.assertIn("m_spatemBatchAccumulator->AddState(", body)
        self.assertNotIn("m_spatemIntersectionBuilder->Update(", body)
        self.assertNotIn("m_spatemDirty = true;", body)
        self.assertNotIn("m_spatemRuntime->Send(", body)

    def test_complete_tls_batch_commits_candidate_atomically(self):
        body = function_body(
            self.source,
            "SimulationController::HandleTrafficLightStepCompleteFromSumo(",
        )

        complete_position = body.find(
            "m_spatemBatchAccumulator->Complete("
        )
        update_position = body.find("candidateBuilder->Update(")
        commit_position = body.find(
            "m_spatemBatchAccumulator->Commit("
        )
        replace_position = body.find(
            "m_spatemIntersectionBuilder = std::move(candidateBuilder);"
        )
        dirty_position = body.find("m_spatemDirty = true;")

        positions = (
            complete_position,
            update_position,
            commit_position,
            replace_position,
            dirty_position,
        )
        for position in positions:
            self.assertGreaterEqual(position, 0)

        self.assertEqual(
            positions,
            tuple(sorted(positions)),
            "Snapshot commit must follow complete, build and accumulator commit",
        )

    def test_new_tls_step_callback_is_registered_separately(self):
        body = function_body(
            self.source,
            "SimulationController::ConfigureSumoAdapterCallbacks()",
        )
        self.assertIn("SetTrafficLightStepCompleteCallback", body)
        self.assertIn("SetStepCompleteCallback", body)

    def test_batch_accumulator_is_reset_at_lifecycle_boundaries(self):
        start_body = function_body(
            self.source,
            "SimulationController::Start(Time stepLength)",
        )
        shutdown_body = function_body(
            self.source,
            "SimulationController::ShutdownSpatemEmitter()",
        )

        self.assertIn("m_spatemBatchAccumulator->Reset()", start_body)
        self.assertIn("m_spatemBatchAccumulator->Reset()", shutdown_body)

    def test_snapshot_sender_transmits_accumulated_intersection(self):
        self.assertIn(
            "SendSpatemSnapshot()",
            self.header,
            "SimulationController must declare the batch sender",
        )
        body = function_body(
            self.source,
            "SimulationController::SendSpatemSnapshot()",
        )

        self.assertIn("m_spatemDirty", body)
        self.assertIn("m_spatemIntersectionBuilder->GetIntersection()", body)
        self.assertIn("m_spatemRuntime->Send(context, input)", body)


if __name__ == "__main__":
    unittest.main(verbosity=2)
