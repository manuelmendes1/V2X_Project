import json
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path


def repository_root(start: Path) -> Path:
    for candidate in (start.resolve(), *start.resolve().parents):
        if (
            (candidate / "ns3").is_file()
            and (candidate / "scratch" / "CMakeLists.txt").is_file()
        ):
            return candidate

    raise RuntimeError("Raiz ns-3 não encontrada")


class TestSsemSyntheticController(unittest.TestCase):
    def test_fixture_covers_synthetic_lifecycle(self):
        root = repository_root(Path(__file__))
        fixture_path = (
            root / "scratch/test/fixtures/SSEM/"
                   "ssem_synthetic_scenario.json"
        )
        self.assertTrue(fixture_path.is_file(), "fixture sintética ausente")
        fixture = json.loads(fixture_path.read_text(encoding="utf-8"))

        self.assertEqual(fixture["scenario_version"], 1)
        self.assertTrue(fixture["synthetic_fixture"])
        self.assertEqual(fixture["intersection"], {"region": 1, "id": 42})
        self.assertEqual(fixture["lanes"], {"inbound": 2, "outbound": 10})
        self.assertEqual(fixture["duration_ms"], 8000)
        self.assertEqual(
            fixture["roles"],
            {"publicTransport": 10, "ambulance": 5},
        )
        self.assertTrue(
            any(
                request["station_id"] == 4711
                and request["request_id"] == 7
                and request["sequence"] == 5
                for request in fixture["requests"]
            )
        )

        statuses = {
            event["status"]
            for event in fixture["events"]
            if event["kind"] in ("directive", "observe")
        }
        self.assertEqual(
            statuses,
            {
                "requested",
                "processing",
                "watchOtherTraffic",
                "granted",
                "rejected",
                "maxPresence",
                "reserviceLocked",
            },
        )
        rx_negative = [
            event
            for event in fixture["events"]
            if event["kind"] == "rx_negative"
        ]
        self.assertTrue(rx_negative)
        self.assertEqual(rx_negative[0]["status"], "unknown")
        self.assertEqual(
            rx_negative[0]["expect"],
            "rejected_by_semantic_validation",
        )

    def test_synthetic_controller_contract(self):
        root = repository_root(Path(__file__))
        compiler = shutil.which("g++-11") or shutil.which("g++")
        self.assertIsNotNone(compiler, "g++-11/g++ não encontrado")

        base = root / "scratch/vanetza_integration"

        sources = [
            root / "scratch/test/Green/SSEM/"
                   "test_ssem_synthetic_controller.cc",
            base / "ssem/controller/ssem_synthetic_controller.cc",
            base / "ssem/controller/ssem_controller.cc",
            base / "ssem/registry/ssem_request_registry.cc",
        ]

        missing = [str(path) for path in sources if not path.is_file()]
        self.assertFalse(missing, "Fontes em falta:\n" + "\n".join(missing))

        cmake = (root / "scratch/CMakeLists.txt").read_text()
        self.assertTrue(
            "ssem/controller/ssem_synthetic_controller.cc" in cmake,
            "CMakeLists.txt sem registo de ssem_synthetic_controller.cc",
        )

        with tempfile.TemporaryDirectory(prefix="ssem-synthetic-") as temp:
            binary = Path(temp) / "test_ssem_synthetic_controller"

            command = [
                compiler,
                "-std=c++23",
                "-Wall",
                "-Wextra",
                "-Wpedantic",
                "-Werror",
                f"-I{root / 'scratch'}",
            ]
            command.extend(str(source) for source in sources)
            command.extend(["-o", str(binary)])

            build = subprocess.run(
                command,
                cwd=root,
                capture_output=True,
                text=True,
                timeout=180,
            )

            if build.returncode != 0:
                self.fail(
                    "SSEM_SYNTHETIC_CONTROLLER_BUILD=FAIL\n"
                    f"STDOUT:\n{build.stdout}\n"
                    f"STDERR:\n{build.stderr}"
                )

            print("SSEM_SYNTHETIC_CONTROLLER_BUILD=PASS", flush=True)

            run = subprocess.run(
                [str(binary)],
                cwd=root,
                capture_output=True,
                text=True,
                timeout=60,
            )

            output = run.stdout + run.stderr
            print(output, end="")
            self.assertEqual(run.returncode, 0, output)
            self.assertIn("SSEM_SYNTHETIC_CONTROLLER=PASS", output)


if __name__ == "__main__":
    unittest.main(verbosity=2)
