#!/usr/bin/env python3

import os
from pathlib import Path
import re
import subprocess
import tempfile
import unittest


ROOT = Path(__file__).resolve().parents[4]

import sys
sys.path.insert(0, str(ROOT / "scratch/test/support"))

from pki_fixture import temporary_pki


TARGET = "ns3.47-v2x_sumo-default"
MAIN_SOURCE = ROOT / "scratch/v2x/v2x_sumo.cc"
MAIN_EXECUTABLE = ROOT / "build/scratch/ns3.47-v2x_sumo-default"
MAIN_OBJECT = (
    "scratch/CMakeFiles/scratch_v2x_sumo.dir/v2x/v2x_sumo.cc.o"
)
TEST_SOURCE = (
    ROOT
    / "scratch/test/Red/Security/test_srem_v3_tx_runtime.cc"
)


def run_checked(command, *, cwd, timeout, description):
    result = subprocess.run(
        command,
        cwd=cwd,
        capture_output=True,
        text=True,
        timeout=timeout,
        check=False,
    )

    if result.returncode != 0:
        raise RuntimeError(
            f"{description}=FAIL rc={result.returncode}\n"
            f"COMMAND={' '.join(map(str, command))}\n"
            f"STDOUT:\n{result.stdout[-12000:]}\n"
            f"STDERR:\n{result.stderr[-24000:]}"
        )

    return result


class TestSremV3RealTxRuntime(unittest.TestCase):

    def test_srem_v3_sign_dcc_access_completion(self):
        self.assertTrue(MAIN_SOURCE.is_file(), MAIN_SOURCE)
        self.assertTrue(MAIN_EXECUTABLE.is_file(), MAIN_EXECUTABLE)
        self.assertTrue(TEST_SOURCE.is_file(), TEST_SOURCE)

        # Ensure changed production sources (including SREM service and
        # shared security wrappers) have fresh object files.
        build = run_checked(
            ["ninja", "-C", "cmake-cache", TARGET],
            cwd=ROOT,
            timeout=600,
            description="SREM_V3_TX_PRODUCTION_BUILD",
        )
        print("SREM_V3_TX_PRODUCTION_BUILD=PASS", flush=True)

        recipes = run_checked(
            ["ninja", "-C", "cmake-cache", "-t", "commands", TARGET],
            cwd=ROOT,
            timeout=60,
            description="SREM_V3_TX_BUILD_RECIPES",
        )

        commands = recipes.stdout.splitlines()

        compile_commands = [
            line for line in commands
            if str(MAIN_SOURCE) in line and re.search(r"\s-c\s", line)
        ]

        link_commands = [
            line for line in commands
            if str(MAIN_EXECUTABLE) in line
            and MAIN_OBJECT in line
            and " -o " in line
        ]

        self.assertEqual(
            len(compile_commands),
            1,
            f"Esperava uma receita de compilação; encontrei {len(compile_commands)}",
        )
        self.assertEqual(
            len(link_commands),
            1,
            f"Esperava uma receita de link; encontrei {len(link_commands)}",
        )

        with tempfile.TemporaryDirectory(
            prefix="srem-v3-real-tx-"
        ) as temporary:
            temp = Path(temporary)
            test_object = temp / "test_srem_v3_tx_runtime.cc.o"
            test_binary = temp / "test_srem_v3_tx_runtime"

            compile_command = compile_commands[0].replace(
                str(MAIN_SOURCE),
                str(TEST_SOURCE),
            )
            compile_command = compile_command.replace(
                MAIN_OBJECT + ".d",
                str(test_object) + ".d",
            ).replace(
                MAIN_OBJECT,
                str(test_object),
            )

            compiled = subprocess.run(
                compile_command,
                shell=True,
                executable="/bin/bash",
                cwd=ROOT / "cmake-cache",
                capture_output=True,
                text=True,
                timeout=240,
                check=False,
            )

            if compiled.returncode != 0:
                self.fail(
                    "SREM_V3_TX_COMPILE=FAIL\n"
                    f"STDOUT:\n{compiled.stdout[-8000:]}\n"
                    f"STDERR:\n{compiled.stderr[-24000:]}"
                )

            print("SREM_V3_TX_COMPILE=PASS", flush=True)

            link_command = link_commands[0].replace(
                str(MAIN_EXECUTABLE),
                str(test_binary),
            ).replace(
                MAIN_OBJECT,
                str(test_object),
            )

            linked = subprocess.run(
                link_command,
                shell=True,
                executable="/bin/bash",
                cwd=ROOT / "cmake-cache",
                capture_output=True,
                text=True,
                timeout=240,
                check=False,
            )

            if linked.returncode != 0:
                self.fail(
                    "SREM_V3_TX_LINK=FAIL\n"
                    f"STDOUT:\n{linked.stdout[-8000:]}\n"
                    f"STDERR:\n{linked.stderr[-24000:]}"
                )

            print("SREM_V3_TX_LINK=PASS", flush=True)

            runtime_paths = [
                str(ROOT / "build/lib"),
                str(Path.home() / "opt/vanetza-cpm-gcc11/lib"),
                str(Path.home() / "opt/geographiclib-gcc11/lib"),
                "/usr/local/lib",
            ]

            env = os.environ.copy()
            if env.get("LD_LIBRARY_PATH"):
                runtime_paths.append(env["LD_LIBRARY_PATH"])
            env["LD_LIBRARY_PATH"] = ":".join(runtime_paths)

            # Separate PKI runs avoid reusing one certificate identity for
            # two different station IDs in the static identity registry.
            with temporary_pki("vehicle-srem") as success_run:
                with temporary_pki("vehicle-srem") as failure_run:
                    success_ticket = (
                        success_run
                        / "issued-tickets/srem-only/veh0-ticket-000.cert"
                    )
                    failure_ticket = (
                        failure_run
                        / "issued-tickets/srem-only/veh0-ticket-000.cert"
                    )

                    self.assertTrue(success_ticket.is_file(), success_ticket)
                    self.assertTrue(failure_ticket.is_file(), failure_ticket)

                    executed = subprocess.run(
                        [
                            str(test_binary),
                            str(success_run),
                            str(failure_run),
                        ],
                        cwd=temp,
                        env=env,
                        capture_output=True,
                        text=True,
                        timeout=120,
                        check=False,
                    )

            output = executed.stdout + executed.stderr
            print(output, end="", flush=True)

            self.assertEqual(
                executed.returncode,
                0,
                f"SREM V3 real TX failed rc={executed.returncode}\n{output[-24000:]}",
            )

            self.assertIn("SREM_V3_SIGN", output)
            self.assertIn("aid=140", output)
            self.assertIn("SREM_V3_TX_SUCCESS=PASS", output)
            self.assertIn("SREM_V3_TX_SOCKET_FAILURE=PASS", output)
            self.assertIn("SREM_V3_TX_E2E=PASS", output)


if __name__ == "__main__":
    unittest.main(verbosity=2)
