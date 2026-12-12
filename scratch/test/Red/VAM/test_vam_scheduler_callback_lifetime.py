#!/usr/bin/env python3

import unittest
from pathlib import Path


ROOT = Path(__file__).resolve().parents[4]
HEADER = (
    ROOT / "scratch/vanetza_integration/context/"
    "simulation_controller/simulation_controller.h"
)
CONTROLLER = (
    ROOT / "scratch/vanetza_integration/context/"
    "simulation_controller/simulation_controller.cc"
)


def callback_block(source: str) -> str:
    marker = "std::make_shared<TxCompletion>("
    start = source.find(marker)
    if start < 0:
        return ""

    opening = source.find("[", start)
    if opening < 0:
        return ""

    depth = 0
    for index in range(opening, len(source)):
        if source[index] == "[":
            depth += 1
        elif source[index] == "]":
            depth -= 1
            if depth == 0:
                return source[opening:index + 1]

    return ""


class TestVamSchedulerCallbackLifetime(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.header = HEADER.read_text()
        cls.controller = CONTROLLER.read_text()

    def test_scheduler_is_shared_and_replacement_uses_make_shared(self):
        self.assertIn(
            "std::shared_ptr<vanetza_integration::vam::"
            "VamGenerationScheduler> m_vamGenerationScheduler",
            self.header,
        )
        self.assertIn(
            "std::make_shared<\n"
            "            vanetza_integration::vam::VamGenerationScheduler>",
            self.controller,
        )

    def test_completion_callback_captures_a_weak_lifetime_reference(self):
        self.assertIn(
            "const std::weak_ptr<\n"
            "            vanetza_integration::vam::VamGenerationScheduler>\n"
            "            schedulerLifetime = m_vamGenerationScheduler;",
            self.controller,
        )

        capture = callback_block(self.controller)
        self.assertTrue(capture, "VAM_TX_COMPLETION_LAMBDA_MISSING")
        self.assertIn("schedulerLifetime", capture)
        self.assertNotIn("scheduler, handle", capture)
        self.assertNotIn(".get()", capture)

    def test_callback_checks_lifetime_before_resolving(self):
        marker = "schedulerLifetime.lock()"
        self.assertIn(marker, self.controller)

        position = self.controller.find(marker)
        complete_position = self.controller.find(
            "scheduler->CompleteGeneration(", position
        )
        skipped_position = self.controller.find(
            "CANDIDATE_COMPLETE_SKIPPED", position
        )

        self.assertGreaterEqual(skipped_position, 0)
        self.assertGreater(complete_position, skipped_position)
        self.assertIn(
            "reason=SCHEDULER_LIFETIME_EXPIRED",
            self.controller,
        )

    def test_raw_scheduler_pointer_capture_is_absent(self):
        self.assertNotIn(
            "auto* scheduler = m_vamGenerationScheduler.get();",
            self.controller,
        )


if __name__ == "__main__":
    unittest.main(verbosity=2)
