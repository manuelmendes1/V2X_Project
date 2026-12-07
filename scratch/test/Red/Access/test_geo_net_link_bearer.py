#!/usr/bin/env python3

import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "support"))

from production_build import require_up_to_date_target


def repository_root(start: Path) -> Path:
    for candidate in (start.resolve(), *start.resolve().parents):
        if (
            (candidate / ".git").exists()
            and (candidate / "scratch" / "CMakeLists.txt").is_file()
        ):
            return candidate
    raise RuntimeError("NS3_REPOSITORY_ROOT_NOT_FOUND")


class TestGeoNetLinkBearer(unittest.TestCase):
    def test_native_geo_net_link_bearer_runtime(self):
        root = repository_root(Path(__file__))

        test_source = (
            root
            / "scratch/test/Red/Access/"
            "test_geo_net_link_bearer.cc"
        )
        main_source = root / "scratch/v2x/v2x_sumo.cc"
        main_executable = (
            root / "build/scratch/ns3.47-v2x_sumo-default"
        )
        main_object = (
            "scratch/CMakeFiles/scratch_v2x_sumo.dir/"
            "v2x/v2x_sumo.cc.o"
        )
        target = "ns3.47-v2x_sumo-default"

        self.assertTrue(
            test_source.is_file(),
            "GEO_NET_LINK_BEARER_CPP_MISSING",
        )
        require_up_to_date_target(root, target, main_executable)

        commands_result = subprocess.run(
            ["ninja", "-C", "cmake-cache", "-t", "commands", target],
            cwd=root,
            text=True,
            capture_output=True,
            timeout=30,
        )
        self.assertEqual(
            commands_result.returncode,
            0,
            "GEO_NET_LINK_BEARER_NINJA_COMMAND_QUERY_FAILED\n"
            f"STDOUT:\n{commands_result.stdout}\n"
            f"STDERR:\n{commands_result.stderr}",
        )

        commands = commands_result.stdout.splitlines()
        compile_commands = [
            line
            for line in commands
            if str(main_source) in line and re.search(r"\s-c\s", line)
        ]
        link_commands = [
            line
            for line in commands
            if str(main_executable) in line
            and main_object in line
            and " -o " in line
        ]

        self.assertEqual(
            len(compile_commands),
            1,
            "GEO_NET_LINK_BEARER_COMPILE_RECIPE_NOT_UNIQUE",
        )
        self.assertEqual(
            len(link_commands),
            1,
            "GEO_NET_LINK_BEARER_LINK_RECIPE_NOT_UNIQUE",
        )

        with tempfile.TemporaryDirectory(
            prefix="geo-net-link-bearer-"
        ) as temporary:
            temp = Path(temporary)
            test_object = temp / "test_geo_net_link_bearer.cc.o"
            test_binary = temp / "test_geo_net_link_bearer"

            compile_command = compile_commands[0].replace(
                str(main_source), str(test_source)
            )
            compile_command = compile_command.replace(
                main_object + ".d",
                str(test_object) + ".d",
            )
            compile_command = compile_command.replace(
                main_object,
                str(test_object),
            )

            compile_result = subprocess.run(
                compile_command,
                shell=True,
                executable="/bin/bash",
                cwd=root / "cmake-cache",
                text=True,
                capture_output=True,
                timeout=240,
            )
            if compile_result.returncode != 0:
                self.fail(
                    "GEO_NET_LINK_BEARER_COMPILE=FAIL\n"
                    f"STDOUT:\n{compile_result.stdout[-8000:]}\n"
                    f"STDERR:\n{compile_result.stderr[-16000:]}"
                )

            link_command = link_commands[0].replace(
                str(main_executable), str(test_binary)
            )
            link_command = link_command.replace(
                main_object, str(test_object)
            )

            link_result = subprocess.run(
                link_command,
                shell=True,
                executable="/bin/bash",
                cwd=root / "cmake-cache",
                text=True,
                capture_output=True,
                timeout=240,
            )
            if link_result.returncode != 0:
                self.fail(
                    "GEO_NET_LINK_BEARER_LINK=FAIL\n"
                    f"STDOUT:\n{link_result.stdout[-8000:]}\n"
                    f"STDERR:\n{link_result.stderr[-16000:]}"
                )

            env = os.environ.copy()
            runtime_paths = [
                str(root / "build/lib"),
                str(Path.home() / "opt/vanetza-cpm-gcc11/lib"),
                str(Path.home() / "opt/geographiclib-gcc11/lib"),
                "/usr/local/lib",
            ]
            existing = env.get("LD_LIBRARY_PATH", "")
            if existing:
                runtime_paths.append(existing)
            env["LD_LIBRARY_PATH"] = ":".join(runtime_paths)
            env["NS_LOG"] = ""

            run = subprocess.run(
                [str(test_binary)],
                cwd=temp,
                env=env,
                text=True,
                capture_output=True,
                timeout=60,
            )

            output = run.stdout + run.stderr
            print(f"GEO_NET_LINK_BEARER_RUNTIME_RC={run.returncode}")
            print(output, end="")

            self.assertEqual(
                run.returncode,
                0,
                "GeoNet link bearer runtime failed:\n"
                + "\n".join(output.splitlines()[-120:]),
            )

            for marker in (
                "PASS SOCKET_A_CREATED",
                "PASS SOCKET_B_CREATED",
                "PASS DISTINCT_LINK_MACS",
                "PASS SEQUENCE_1_FRAME_RECEIVED",
                "PASS SEQUENCE_1_PACKET_SOCKET_SOURCE",
                "PASS SEQUENCE_1_NO_UDP_SOURCE",
                "PASS SEQUENCE_1_SOURCE_IS_MAC48",
                "PASS SEQUENCE_1_ETHERTYPE_GEONET",
                "PASS SEQUENCE_1_SOURCE_MAC_MATCH",
                "PASS SEQUENCE_1_PAYLOAD_INTACT",
                "PASS SEQUENCE_2_FRAME_RECEIVED",
                "PASS SEQUENCE_2_PAYLOAD_INTACT",
                "PASS SEQUENCE_2_LINK_MTU_RESPECTED",
                "PASS SEQUENCE_3_PAYLOAD_INTACT",
                "GEO_NET_LINK_BEARER_TESTS=PASS",
            ):
                self.assertIn(marker, output)


if __name__ == "__main__":
    unittest.main(verbosity=2)
