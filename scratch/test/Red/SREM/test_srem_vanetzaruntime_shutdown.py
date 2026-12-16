#!/usr/bin/env python3

import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile
import unittest


ROOT = Path(__file__).resolve().parents[4]

sys.path.insert(0, str(ROOT / "scratch/test/support"))
from pki_fixture import temporary_pki, certificate_map


TARGET = "ns3.47-v2x_sumo-default"
MAIN_SOURCE = ROOT / "scratch/v2x/v2x_sumo.cc"
MAIN_EXECUTABLE = ROOT / "build/scratch/ns3.47-v2x_sumo-default"
MAIN_OBJECT = "scratch/CMakeFiles/scratch_v2x_sumo.dir/v2x/v2x_sumo.cc.o"
TEST_SOURCE = (
    ROOT
    / "scratch/test/Red/SREM/test_srem_vanetzaruntime_shutdown.cc"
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


def compile_harness():
    if not MAIN_SOURCE.is_file():
        raise RuntimeError(f"main source is missing: {MAIN_SOURCE}")
    if not TEST_SOURCE.is_file():
        raise RuntimeError(f"test source is missing: {TEST_SOURCE}")

    run_checked(
        ["ninja", "-C", "cmake-cache", TARGET],
        cwd=ROOT,
        timeout=600,
        description="SREM_VANETZA_RUNTIME_PRODUCTION_BUILD",
    )

    if not MAIN_EXECUTABLE.is_file():
        raise RuntimeError(
            f"production executable was not produced: {MAIN_EXECUTABLE}"
        )

    print("SREM_VANETZA_RUNTIME_PRODUCTION_BUILD=PASS", flush=True)

    recipes = run_checked(
        ["ninja", "-C", "cmake-cache", "-t", "commands", TARGET],
        cwd=ROOT,
        timeout=60,
        description="SREM_VANETZA_RUNTIME_BUILD_RECIPES",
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

    if len(compile_commands) != 1:
        raise RuntimeError(
            f"expected one main compile recipe, found {len(compile_commands)}"
        )
    if len(link_commands) != 1:
        raise RuntimeError(
            f"expected one executable link recipe, found {len(link_commands)}"
        )

    temporary = tempfile.TemporaryDirectory(
        prefix="srem-vanetzaruntime-shutdown-"
    )
    temp = Path(temporary.name)
    test_object = temp / "test_srem_vanetzaruntime_shutdown.cc.o"
    test_binary = temp / "test_srem_vanetzaruntime_shutdown"

    compile_command = compile_commands[0].replace(
        str(MAIN_SOURCE), str(TEST_SOURCE)
    )
    compile_command = compile_command.replace(
        MAIN_OBJECT + ".d", str(test_object) + ".d"
    ).replace(MAIN_OBJECT, str(test_object))

    compiled = subprocess.run(
        compile_command,
        shell=True,
        executable="/bin/bash",
        cwd=ROOT / "cmake-cache",
        capture_output=True,
        text=True,
        timeout=300,
        check=False,
    )
    if compiled.returncode != 0:
        temporary.cleanup()
        raise RuntimeError(
            "SREM_VANETZA_RUNTIME_COMPILE=FAIL\n"
            f"STDOUT:\n{compiled.stdout[-10000:]}\n"
            f"STDERR:\n{compiled.stderr[-30000:]}"
        )
    print("SREM_VANETZA_RUNTIME_COMPILE=PASS", flush=True)

    link_command = link_commands[0].replace(
        str(MAIN_EXECUTABLE), str(test_binary)
    ).replace(MAIN_OBJECT, str(test_object))

    linked = subprocess.run(
        link_command,
        shell=True,
        executable="/bin/bash",
        cwd=ROOT / "cmake-cache",
        capture_output=True,
        text=True,
        timeout=300,
        check=False,
    )
    if linked.returncode != 0:
        temporary.cleanup()
        raise RuntimeError(
            "SREM_VANETZA_RUNTIME_LINK=FAIL\n"
            f"STDOUT:\n{linked.stdout[-10000:]}\n"
            f"STDERR:\n{linked.stderr[-30000:]}"
        )
    print("SREM_VANETZA_RUNTIME_LINK=PASS", flush=True)

    return temporary, test_binary


def run_scenario(test_binary, scenario):
    with temporary_pki("vehicle-srem") as pki_run:
        mapping = certificate_map(pki_run)
        certificate = (
            pki_run / "issued-tickets/srem-only/veh0-ticket-000.cert"
        )
        private_key = (
            pki_run / "issued-tickets/srem-only/veh0-ticket-000.pem"
        )
        if not certificate.is_file() or not private_key.is_file():
            raise RuntimeError("vehicle-srem ticket/key fixture is incomplete")

        env = os.environ.copy()
        env["V2X_PHY_AUDIT"] = "1"
        runtime_paths = [
            str(ROOT / "build/lib"),
            str(Path.home() / "opt/vanetza-cpm-gcc11/lib"),
            str(Path.home() / "opt/geographiclib-gcc11/lib"),
            "/usr/local/lib",
        ]
        if env.get("LD_LIBRARY_PATH"):
            runtime_paths.append(env["LD_LIBRARY_PATH"])
        env["LD_LIBRARY_PATH"] = ":".join(runtime_paths)

        result = subprocess.run(
            [str(test_binary), str(pki_run), str(mapping), scenario],
            cwd=ROOT,
            env=env,
            capture_output=True,
            text=True,
            timeout=120,
            check=False,
        )

    output = result.stdout + result.stderr
    print(output, end="", flush=True)
    if result.returncode != 0:
        raise AssertionError(
            f"scenario {scenario} failed rc={result.returncode}\n"
            f"{output[-30000:]}"
        )

    match = re.search(r"^SREM_TEST_PACKET_ID=(\d+)$", output, re.MULTILINE)
    if not match:
        raise AssertionError("SREM_TEST_PACKET_ID missing from scenario output")
    packet_id = match.group(1)

    target_phy_tx = [
        line for line in output.splitlines()
        if "[PHY_AUDIT] event=PHY_TX_BEGIN" in line
        and re.search(rf"\bpacket_id={re.escape(packet_id)}\b", line)
    ]
    if scenario == "control":
        if len(target_phy_tx) != 1:
            raise AssertionError(
                "control must produce exactly one PHY_TX_BEGIN for the SREM "
                f"packet_id={packet_id}; found {len(target_phy_tx)}"
            )
        if "SREM_VANETZA_RUNTIME_CONTROL=PASS" not in output:
            raise AssertionError("control pass marker missing")
        print("SREM_CONTROL_PHY_PACKET_ID_CORRELATION=PASS", flush=True)
    else:
        if target_phy_tx:
            raise AssertionError(
                "shutdown scenario produced a late PHY_TX_BEGIN for "
                f"packet_id={packet_id}: {target_phy_tx}"
            )
        if "SREM_VANETZA_RUNTIME_SHUTDOWN=PASS" not in output:
            raise AssertionError("shutdown pass marker missing")
        print("SREM_SHUTDOWN_NO_LATE_PHY_TX=PASS", flush=True)

    return output


class TestSremVanetzaRuntimeShutdown(unittest.TestCase):
    def test_real_vehicle_runtime_control_and_shutdown(self):
        temporary, test_binary = compile_harness()
        self.addCleanup(temporary.cleanup)

        control_output = run_scenario(test_binary, "control")
        self.assertIn("SREM_TERMINAL_REASON=TX_COMPLETE", control_output)

        shutdown_output = run_scenario(test_binary, "shutdown")
        self.assertIn("SREM_TERMINAL_CALLS=1", shutdown_output)
        self.assertIn("SREM_TERMINAL_SUCCESS=0", shutdown_output)
        self.assertRegex(
            shutdown_output,
            r"SREM_TERMINAL_REASON=(dcc_adapter_shutdown|access_adapter_shutdown)",
        )

        print("SREM_VANETZA_RUNTIME_SHUTDOWN_E2E=PASS", flush=True)


if __name__ == "__main__":
    unittest.main(verbosity=2)
