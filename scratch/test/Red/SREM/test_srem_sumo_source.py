#!/usr/bin/env python3

"""RED contract for the controlled SUMO SREM request source (12.1.15)."""

import importlib.util
import json
import subprocess
import sys
import tempfile
import types
import unittest
from pathlib import Path
from unittest.mock import patch


ROOT = Path(__file__).resolve().parents[4]
INTEGRATION = ROOT / "scratch/vanetza_integration"
ADAPTER = INTEGRATION / "sumo_adapter"
PUBLISHER = ADAPTER / "sumo_srem_request_publisher.py"
MAPPER = ADAPTER / "sumo_srem_request_mapper.py"
PROFILE = ADAPTER / "srem_sumo_profile.json"
SCENARIO = ROOT / "scratch/test/fixtures/SREM/sumo_srem_scenario.json"
TEST_CC = ROOT / "scratch/test/Red/SREM/test_srem_sumo_source.cc"


class TestSremSumoSource(unittest.TestCase):

    def test_profile_and_scenario_contract(self):
        profile = json.loads(PROFILE.read_text())
        scenario = json.loads(SCENARIO.read_text())

        self.assertEqual(profile["profile_version"], 1)
        self.assertIn("traffic_lights", profile)
        self.assertIn("roles", profile)
        self.assertEqual(scenario["scenario_version"], 1)
        self.assertTrue(scenario["intents"])

        for intent in scenario["intents"]:
            self.assertIn("tls_id", intent)
            self.assertIn("link_index", intent)
            self.assertIn("role", intent)
            self.assertIn("at_step", intent)

    def test_publisher_rejects_unmapped_inputs_without_send(self):
        spec = importlib.util.spec_from_file_location(
            "sumo_srem_publisher_contract", PUBLISHER
        )
        publisher = importlib.util.module_from_spec(spec)
        with patch.dict(sys.modules, {"traci": types.ModuleType("traci")}):
            sys.modules[spec.name] = publisher
            spec.loader.exec_module(publisher)

        profile = json.loads(PROFILE.read_text())
        scenario = json.loads(SCENARIO.read_text())

        class FakeSocket:
            def __init__(self):
                self.messages = []

            def sendto(self, data, destination):
                self.messages.append(data.decode("ascii"))

        sock = FakeSocket()
        valid = dict(scenario["intents"][0])
        self.assertTrue(publisher.publish_srem_request(
            sock, profile, valid, 1_500_000, 1.5
        ))
        self.assertEqual(len(sock.messages), 1)
        self.assertTrue(
            sock.messages[0].startswith("SUMO_SREM_REQUEST,")
        )

        invalid_cases = [
            dict(valid, tls_id="unknown-tls"),
            dict(valid, link_index=99),
            dict(valid, role=9999),
        ]
        for case in invalid_cases:
            with self.subTest(case=case):
                before = len(sock.messages)
                self.assertFalse(publisher.publish_srem_request(
                    sock, profile, case, 1_500_000, 1.5
                ))
                self.assertEqual(len(sock.messages), before)

        # A mismatched TraCI clock must never be used as the timestamp.
        self.assertFalse(publisher.publish_srem_request(
            sock, profile, valid, 1_500_000, 9.0
        ))

    def test_mapper_explicit_mapping_contract(self):
        self.assertTrue(
            MAPPER.is_file(), "SREM SUMO request mapper missing"
        )
        spec = importlib.util.spec_from_file_location(
            "sumo_srem_mapper_contract", MAPPER
        )
        mapper = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(mapper)

        profile = json.loads(PROFILE.read_text())
        scenario = json.loads(SCENARIO.read_text())
        intent = dict(scenario["intents"][0])

        validated = mapper.validate_intent(profile, intent)
        self.assertEqual(validated["tls_id"], "tls_1")
        self.assertEqual(validated["link_index"], 2)
        self.assertEqual(validated["role"], 10)
        self.assertEqual(validated["intersection_id"], 42)
        self.assertEqual(validated["inbound_lane"], 2)
        self.assertEqual(validated["outbound_lane"], "10")

        record = mapper.build_request_record(profile, intent, 1_500_000)
        self.assertTrue(record.startswith("SUMO_SREM_REQUEST,"))
        # A controlled scene change alters the request deterministically.
        changed = dict(intent, role=2, duration_ms=7000)
        changed_record = mapper.build_request_record(
            profile, changed, 1_500_000
        )
        self.assertNotEqual(record, changed_record)
        self.assertEqual(
            changed_record,
            mapper.build_request_record(
                profile, dict(changed), 1_500_000
            ),
        )
        # No TraCI vehicle identity may enter the PDU record.
        self.assertNotIn(str(intent["veh_id"]), record)
        # Unmapped inputs never produce a record.
        for invalid in (
            dict(intent, tls_id="unknown-tls"),
            dict(intent, link_index=99),
            dict(intent, role=9999),
        ):
            with self.assertRaises(ValueError):
                mapper.build_request_record(profile, invalid, 1_500_000)

        # TraCI controlled-link table must contain every mapped link.
        self.assertEqual(
            mapper.validate_controlled_links(
                profile, "tls_1", [["a"], ["b"], ["c"]]
            ),
            [2],
        )
        with self.assertRaises(ValueError):
            mapper.validate_controlled_links(profile, "tls_1", [["a"], ["b"]])
        with self.assertRaises(ValueError):
            mapper.validate_controlled_links(profile, "unknown-tls", [[], []])

    def test_parser_and_source_contract(self):
        required = [
            ADAPTER / "sumo_srem_request_parser.h",
            ADAPTER / "sumo_srem_request_parser.cc",
            ADAPTER / "sumo_srem_request_source.h",
            ADAPTER / "sumo_srem_request_source.cc",
            TEST_CC,
        ]
        missing = [str(path) for path in required if not path.is_file()]
        self.assertFalse(
            missing, "SREM SUMO source inputs missing:\n" + "\n".join(missing)
        )

        compiler = "g++"
        with tempfile.TemporaryDirectory(
            prefix="srem-sumo-source-"
        ) as temporary:
            binary = Path(temporary) / "test_srem_sumo_source"
            command = [
                compiler,
                "-std=c++20",
                "-Wall",
                "-Wextra",
                "-Wpedantic",
                f"-I{ROOT / 'scratch'}",
                str(TEST_CC),
                str(ADAPTER / "sumo_srem_request_parser.cc"),
                str(ADAPTER / "sumo_srem_request_source.cc"),
                "-o",
                str(binary),
            ]
            build = subprocess.run(
                command,
                cwd=ROOT,
                capture_output=True,
                text=True,
                check=False,
                timeout=120,
            )
            self.assertEqual(
                build.returncode,
                0,
                "SREM_SUMO_SOURCE_COMPILE=FAIL\n"
                f"STDOUT:\n{build.stdout}\nSTDERR:\n{build.stderr}",
            )

            run = subprocess.run(
                [str(binary)],
                cwd=ROOT,
                capture_output=True,
                text=True,
                check=False,
                timeout=20,
            )
            print(run.stdout, end="")
            self.assertEqual(run.returncode, 0, run.stdout + run.stderr)
            self.assertIn("SREM_SUMO_SOURCE_TESTS=PASS", run.stdout)
            print("SREM_SUMO_SOURCE=PASS")


if __name__ == "__main__":
    unittest.main(verbosity=2)
