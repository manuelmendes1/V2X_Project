#!/usr/bin/env python3

import json
import shutil
import subprocess
import tempfile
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


class TestSremSsemCorrelation(unittest.TestCase):
    def test_srem_ssem_correlation_contract(self):
        root = find_repository_root(Path(__file__))
        source = (
            root / "scratch/test/Green/SREM/"
            "test_srem_ssem_correlation.cc"
        )
        implementation = (
            root / "scratch/vanetza_integration/srem/lifecycle/"
            "srem_request_manager.cc"
        )
        fixture_dir = root / "scratch/test/fixtures/SREM"

        fixture_specs = {
            "ssem_processing_fixture.json": {
                "name": "processing",
                "value": 2,
                "duration_ms": None,
                "status_sequence": 1,
            },
            "ssem_granted_fixture.json": {
                "name": "granted",
                "value": 4,
                "duration_ms": 5000,
                "status_sequence": 2,
            },
            "ssem_rejected_fixture.json": {
                "name": "rejected",
                "value": 5,
                "duration_ms": None,
                "status_sequence": 3,
            },
        }

        expected_intersection = {"region": 1, "id": 42}
        expected_requester = {
            "station_id": 4711,
            "request_id": 7,
            "request_sequence": 5,
            "role": 10,
        }
        expected_timestamp = {
            "minute_of_year": 10000,
            "d_second": 30000,
        }

        fixtures = {}

        for filename, spec in fixture_specs.items():
            path = fixture_dir / filename
            self.assertTrue(path.is_file(), f"Fixture ausente: {path}")

            payload = json.loads(path.read_text())
            self.assertEqual(payload["fixture_version"], 1)
            self.assertEqual(payload["message_type"], "SSEM")
            self.assertEqual(payload["intersection"], expected_intersection)
            self.assertEqual(payload["requester"], expected_requester)
            self.assertEqual(payload["inbound"], {"lane": 2})
            self.assertEqual(payload["outbound"], {"lane": 10})
            self.assertEqual(payload["timestamp"], expected_timestamp)
            self.assertEqual(payload["status"]["name"], spec["name"])
            self.assertEqual(payload["status"]["value"], spec["value"])
            self.assertEqual(
                payload["duration_ms"], spec["duration_ms"]
            )
            self.assertEqual(
                payload["status_sequence"], spec["status_sequence"]
            )

            fixtures[spec["name"]] = payload

        granted_duration = fixtures["granted"]["duration_ms"]
        self.assertIsInstance(granted_duration, int)
        self.assertGreater(granted_duration, 0)
        self.assertLess(granted_duration, 8000)

        compiler = shutil.which("g++")
        self.assertIsNotNone(compiler, "Não foi encontrado g++.")

        with tempfile.TemporaryDirectory(
            prefix="srem-ssem-correlation-"
        ) as temp:
            binary = Path(temp) / "test_srem_ssem_correlation"

            command = [
                compiler,
                "-std=c++17",
                "-Wall",
                "-Wextra",
                "-Wpedantic",
                "-Werror",
                f"-I{root / 'scratch'}",
                str(source),
                str(implementation),
                "-o",
                str(binary),
            ]

            build = subprocess.run(
                command,
                cwd=root,
                capture_output=True,
                text=True,
                check=False,
            )

            self.assertEqual(
                build.returncode,
                0,
                msg=(
                    "Compilação do teste de correlação falhou.\n"
                    f"STDOUT:\n{build.stdout}\n"
                    f"STDERR:\n{build.stderr}"
                ),
            )

            result = subprocess.run(
                [
                    str(binary),
                    str(fixtures["processing"]["status"]["value"]),
                    str(fixtures["granted"]["status"]["value"]),
                    str(fixtures["rejected"]["status"]["value"]),
                    str(granted_duration),
                ],
                cwd=root,
                capture_output=True,
                text=True,
                check=False,
            )

            output = result.stdout + result.stderr
            print(output, end="")

            self.assertEqual(
                result.returncode,
                0,
                msg=f"Contrato SREM/SSEM não satisfeito:\n{output}",
            )
            self.assertIn("SREM_SSEM_CORRELATION=PASS", output)


if __name__ == "__main__":
    unittest.main(verbosity=2)
