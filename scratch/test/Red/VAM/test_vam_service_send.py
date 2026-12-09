#!/usr/bin/env python3

from pathlib import Path
import os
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


class TestVamServiceSend(unittest.TestCase):
    def test_service_send_completion_contract(self):
        root = repository_root(Path(__file__))

        test_source = (
            root
            / "scratch/test/Red/VAM/test_vam_service_send.cc"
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
            "VAM_SERVICE_SEND_CPP_HARNESS_MISSING",
        )
        self.assertTrue(
            main_source.is_file(),
            "VAM_SERVICE_SEND_PRODUCTION_MAIN_SOURCE_MISSING",
        )

        require_up_to_date_target(root, target, main_executable)

        command_result = subprocess.run(
            ["ninja", "-C", "cmake-cache", "-t", "commands", target],
            cwd=root,
            text=True,
            capture_output=True,
            timeout=30,
        )
        self.assertEqual(
            command_result.returncode,
            0,
            "VAM_SERVICE_SEND_NINJA_COMMAND_QUERY_FAILED\n"
            f"STDOUT:\n{command_result.stdout}\n"
            f"STDERR:\n{command_result.stderr}",
        )

        commands = command_result.stdout.splitlines()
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
            "VAM_SERVICE_SEND_PRODUCTION_COMPILE_RECIPE_NOT_UNIQUE",
        )
        self.assertEqual(
            len(link_commands),
            1,
            "VAM_SERVICE_SEND_PRODUCTION_LINK_RECIPE_NOT_UNIQUE",
        )

        with tempfile.TemporaryDirectory(
            prefix="vam-service-send-"
        ) as temporary:
            temp = Path(temporary)
            test_object = temp / "test_vam_service_send.cc.o"
            test_binary = temp / "test_vam_service_send"

            compile_command = compile_commands[0]
            compile_command = compile_command.replace(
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
                    "VAM_SERVICE_SEND_HARNESS_COMPILE=FAIL\n"
                    f"STDOUT:\n{compile_result.stdout[-8000:]}\n"
                    f"STDERR:\n{compile_result.stderr[-16000:]}"
                )

            link_command = link_commands[0]
            link_command = link_command.replace(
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
                    "VAM_SERVICE_SEND_HARNESS_LINK=FAIL\n"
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

            run = subprocess.run(
                [str(test_binary)],
                cwd=temp,
                env=env,
                text=True,
                capture_output=True,
                timeout=45,
            )

            output = run.stdout + run.stderr
            print("VAM_SERVICE_SEND_BUILD=PASS")
            print(f"VAM_SERVICE_SEND_RUNTIME_RC={run.returncode}")
            print(output, end="")

            self.assertEqual(
                run.returncode,
                0,
                f"VAM service send harness failed, RC={run.returncode}",
            )
            self.assertIn(
                "VAM_SERVICE_SEND_TESTS=PASS",
                output,
            )
            self.assertNotIn(
                "\nFAIL ",
                "\n" + output,
                "Pelo menos um check C++ do harness falhou",
            )
            for event in (
                "[EV=VAM_GENERATE_OK]",
                "[EV=VAM_GENERATE_FAIL]",
                "[EV=VAM_ENCODE_OK]",
                "[EV=VAM_ENCODE_FAIL]",
                "[EV=VAM_BTP_TX_OK]",
                "[EV=VAM_BTP_TX_FAIL]",
            ):
                self.assertIn(
                    event,
                    output,
                    f"Evento de log ausente: {event}",
                )


if __name__ == "__main__":
    unittest.main(verbosity=2)
