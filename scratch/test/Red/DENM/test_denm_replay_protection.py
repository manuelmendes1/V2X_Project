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


class TestDenmReplayProtection(unittest.TestCase):
    def test_denm_replay_cache_is_bounded_and_time_limited(self):
        root = repository_root(Path(__file__))
        test_source = (
            root / "scratch/test/Red/DENM/test_denm_replay_protection.cc"
        )
        main_source = root / "scratch/v2x/v2x_sumo.cc"
        main_executable = root / "build/scratch/ns3.47-v2x_sumo-default"
        main_object = "scratch/CMakeFiles/scratch_v2x_sumo.dir/v2x/v2x_sumo.cc.o"
        target = "ns3.47-v2x_sumo-default"

        self.assertTrue(
            test_source.is_file(),
            "DENM_REPLAY_PROTECTION_SOURCE_MISSING",
        )
        require_up_to_date_target(root, target, main_executable)

        recipes = subprocess.run(
            ["ninja", "-C", "cmake-cache", "-t", "commands", target],
            cwd=root,
            text=True,
            capture_output=True,
            timeout=30,
        )
        self.assertEqual(recipes.returncode, 0, recipes.stderr)
        commands = recipes.stdout.splitlines()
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
            "DENM_REPLAY_COMPILE_RECIPE_NOT_UNIQUE",
        )
        self.assertEqual(
            len(link_commands),
            1,
            "DENM_REPLAY_LINK_RECIPE_NOT_UNIQUE",
        )

        with tempfile.TemporaryDirectory(
            prefix="denm-replay-protection-"
        ) as temporary:
            temp = Path(temporary)
            test_object = temp / "test_denm_replay_protection.cc.o"
            test_binary = temp / "test_denm_replay_protection"

            compile_command = compile_commands[0].replace(
                str(main_source), str(test_source)
            ).replace(
                main_object + ".d", str(test_object) + ".d"
            ).replace(main_object, str(test_object))
            compiled = subprocess.run(
                compile_command,
                shell=True,
                executable="/bin/bash",
                cwd=root / "cmake-cache",
                text=True,
                capture_output=True,
                timeout=180,
            )
            if compiled.returncode != 0:
                self.fail(
                    "DENM_REPLAY_COMPILE=FAIL\n"
                    f"STDOUT:\n{compiled.stdout[-5000:]}\n"
                    f"STDERR:\n{compiled.stderr[-16000:]}"
                )

            link_command = link_commands[0].replace(
                str(main_executable), str(test_binary)
            ).replace(main_object, str(test_object))
            linked = subprocess.run(
                link_command,
                shell=True,
                executable="/bin/bash",
                cwd=root / "cmake-cache",
                text=True,
                capture_output=True,
                timeout=180,
            )
            if linked.returncode != 0:
                self.fail(
                    "DENM_REPLAY_LINK=FAIL\n"
                    f"STDOUT:\n{linked.stdout[-5000:]}\n"
                    f"STDERR:\n{linked.stderr[-16000:]}"
                )

            env = os.environ.copy()
            runtime_paths = [
                str(root / "build/lib"),
                str(Path.home() / "opt/vanetza-cpm-gcc11/lib"),
                str(Path.home() / "opt/geographiclib-gcc11/lib"),
                "/usr/local/lib",
            ]
            if env.get("LD_LIBRARY_PATH"):
                runtime_paths.append(env["LD_LIBRARY_PATH"])
            env["LD_LIBRARY_PATH"] = ":".join(runtime_paths)

            run = subprocess.run(
                [str(test_binary)],
                cwd=temp,
                env=env,
                text=True,
                capture_output=True,
                timeout=35,
            )
            output = run.stdout + run.stderr
            print(f"DENM_REPLAY_PROTECTION_RC={run.returncode}")
            if run.returncode != 0:
                print(output, end="")
            self.assertEqual(run.returncode, 0, output)
            self.assertIn("DENM_REPLAY_PROTECTION=PASS", output)
            self.assertIn("DENM_REPLAY_FAILED=0", output)


if __name__ == "__main__":
    unittest.main(verbosity=2)
