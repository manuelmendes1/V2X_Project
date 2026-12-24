import json
import os
import re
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


def vanetza_root(root: Path) -> Path:
    configured = os.environ.get("V2X_VANETZA_ROOT")
    if configured:
        return Path(configured).expanduser().resolve()

    for cache in (
        root / "cmake-cache" / "CMakeCache.txt",
        root / "build" / "CMakeCache.txt",
    ):
        if cache.is_file():
            match = re.search(
                r"^V2X_VANETZA_ROOT:[^=]+=(.*)$",
                cache.read_text(errors="replace"),
                re.MULTILINE,
            )
            if match:
                return Path(match.group(1).strip()).expanduser().resolve()

    return (Path.home() / "opt" / "vanetza-cpm-gcc11").resolve()


class TestSsemSumoController(unittest.TestCase):
    def test_fixtures_declare_explicit_mapping(self):
        root = repository_root(Path(__file__))
        scenario_path = (
            root / "scratch/test/fixtures/SSEM/ssem_sumo_scenario.json"
        )
        map_path = (
            root / "scratch/test/fixtures/SSEM/ssem_spatem_map_fixture.json"
        )
        self.assertTrue(scenario_path.is_file(), "fixture SUMO SSEM ausente")
        self.assertTrue(map_path.is_file(), "fixture mapa SPATEM ausente")

        scenario = json.loads(scenario_path.read_text(encoding="utf-8"))
        self.assertEqual(scenario["scenario_version"], 1)
        self.assertEqual(scenario["profile_version"], 1)
        self.assertEqual(scenario["profile_kind"], "sumo_read_only")
        self.assertEqual(scenario["roles"], [5, 10])
        self.assertEqual(
            scenario["service_window_ms"],
            {"start": 0, "end": 8000},
        )

        tls = scenario["traffic_lights"]["tls_1"]
        self.assertEqual(tls["region"], 1)
        self.assertEqual(tls["intersection_id"], 42)
        self.assertEqual(tls["revision"], 7)
        self.assertEqual(
            tls["links"]["2"],
            {"inbound_lane": 2, "outbound_lane": 10},
        )
        self.assertEqual(tls["lanes"]["2"]["signal_group"], 17)
        self.assertEqual(tls["lanes"]["10"]["signal_group"], 23)
        self.assertNotEqual(2, tls["lanes"]["2"]["signal_group"])
        self.assertNotEqual(10, tls["lanes"]["10"]["signal_group"])

        request = scenario["requests"][0]
        self.assertEqual(request["station_id"], 4711)
        self.assertEqual(request["request_id"], 7)
        self.assertEqual(request["sequence"], 5)
        self.assertEqual(request["role"], 10)
        self.assertEqual(request["tls_id"], "tls_1")
        self.assertEqual(request["link_index"], 2)

        snapshot_kinds = {
            event["kind"]
            for event in scenario["events"]
            if event["kind"].startswith("snapshot")
        }
        self.assertIn("snapshot_fresh_permitted", snapshot_kinds)
        self.assertIn("snapshot_stale", snapshot_kinds)
        self.assertIn("snapshot_revision_mismatch", snapshot_kinds)
        self.assertIn("snapshot_signal_stopped", snapshot_kinds)

        map_fixture = json.loads(map_path.read_text(encoding="utf-8"))
        self.assertEqual(map_fixture["fixture_version"], 1)
        self.assertEqual(map_fixture["map"]["region"], 1)
        self.assertEqual(map_fixture["map"]["intersection_id"], 42)
        self.assertEqual(map_fixture["map"]["revision"], 7)
        self.assertEqual(
            map_fixture["map"]["lane_to_signal_group"],
            {"2": 17, "10": 23},
        )
        intersection = map_fixture["spatem"]["intersections"][0]
        self.assertEqual(intersection["region"], 1)
        self.assertEqual(intersection["intersection_id"], 42)
        self.assertEqual(intersection["revision"], 7)
        self.assertEqual(
            {
                movement["signal_group"]
                for movement in intersection["movements"]
            },
            {17, 23},
        )

    def test_sumo_controller_contract(self):
        root = repository_root(Path(__file__))
        vanetza = vanetza_root(root)
        compiler = shutil.which("g++-11") or shutil.which("g++")
        self.assertIsNotNone(compiler, "g++-11/g++ não encontrado")

        base = root / "scratch/vanetza_integration"

        sources = [
            root / "scratch/test/Green/SSEM/test_ssem_sumo_controller.cc",
            base / "ssem/source/ssem_sumo_profile.cc",
            base / "ssem/controller/ssem_sumo_controller.cc",
            base / "ssem/controller/ssem_controller.cc",
            base / "ssem/registry/ssem_request_registry.cc",
            base / "ssem/consistency/ssem_spatem_consistency.cc",
            base / "context/its_time/its_time_converter.cc",
            base / "context/its_time/its_start_time_parser.cc",
        ]

        missing = [str(path) for path in sources if not path.is_file()]
        self.assertFalse(missing, "Fontes em falta:\n" + "\n".join(missing))

        cmake = (root / "scratch/CMakeLists.txt").read_text()
        self.assertIn(
            "ssem/source/ssem_sumo_profile.cc",
            cmake,
            "CMakeLists.txt sem registo de ssem_sumo_profile.cc",
        )
        self.assertIn(
            "ssem/controller/ssem_sumo_controller.cc",
            cmake,
            "CMakeLists.txt sem registo de ssem_sumo_controller.cc",
        )

        controller_text = (
            base / "ssem/controller/ssem_sumo_controller.cc"
        ).read_text().lower()
        header_text = (
            base / "ssem/controller/ssem_sumo_controller.h"
        ).read_text().lower()
        forbidden = (
            "traci",
            "setphase",
            "setprogram",
            "setyellow",
            "setredyellowgreenstate",
        )
        for token in forbidden:
            self.assertNotIn(
                token,
                controller_text,
                f"API/identificador proibido no controlador: {token}",
            )
            self.assertNotIn(
                token,
                header_text,
                f"API/identificador proibido no header: {token}",
            )

        with tempfile.TemporaryDirectory(prefix="ssem-sumo-controller-") as temp:
            binary = Path(temp) / "test_ssem_sumo_controller"

            command = [
                compiler,
                "-std=c++23",
                "-Wall",
                "-Wextra",
                "-Wpedantic",
                "-Werror",
                f"-I{root / 'scratch'}",
                f"-I{vanetza / 'include'}",
                f"-I{vanetza / 'include' / 'vanetza'}",
            ]
            command.extend(str(source) for source in sources)
            command.extend([
                f"-L{vanetza / 'lib'}",
                f"-Wl,-rpath,{vanetza / 'lib'}",
                "-lvanetza_common",
                "-o",
                str(binary),
            ])

            build = subprocess.run(
                command,
                cwd=root,
                capture_output=True,
                text=True,
                timeout=180,
            )

            if build.returncode != 0:
                self.fail(
                    "SSEM_SUMO_CONTROLLER_BUILD=FAIL\n"
                    f"STDOUT:\n{build.stdout}\n"
                    f"STDERR:\n{build.stderr}"
                )

            print("SSEM_SUMO_CONTROLLER_BUILD=PASS", flush=True)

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
            self.assertIn("SSEM_SUMO_CONTROLLER=PASS", output)


if __name__ == "__main__":
    unittest.main(verbosity=2)
