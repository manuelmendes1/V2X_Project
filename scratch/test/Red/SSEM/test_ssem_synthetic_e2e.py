#!/usr/bin/env python3

"""Synthetic SREM -> SSEM end-to-end harness over the ns-3 channel.

Station 4711 (vehicle) signs an SREM request with AID 140 and sends it
over a real ns-3 802.11p link to station 1 (RSU). The RSU verifies and
decodes the SREM through SremRxPipeline, feeds the request registry via
SsemSremAdapter, emits a first explicit `processing` SSEM through
SsemSyntheticController + SsemController + SsemService, then receives an
explicit `granted` directive and emits the correlated granted SSEM.

Every SSEM is signed with AID 637 / SSP 01 / BTP 2008 / SHB using the
vehicle-ssem credential, verified and decoded by SsemRxPipeline, and the
TX/RX packetId, UPER fingerprint and semantic content are compared.
"""

import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile
import unittest


ROOT = Path(__file__).resolve().parents[4]

sys.path.insert(0, str(ROOT / "scratch/test/support"))

from pki_fixture import temporary_pki


TARGET = "ns3.47-v2x_sumo-default"
MAIN_SOURCE = ROOT / "scratch/v2x/v2x_sumo.cc"
MAIN_EXECUTABLE = ROOT / "build/scratch/ns3.47-v2x_sumo-default"
MAIN_OBJECT = (
    "scratch/CMakeFiles/scratch_v2x_sumo.dir/v2x/v2x_sumo.cc.o"
)
TEST_SOURCE = (
    ROOT / "scratch/test/Red/SSEM/test_ssem_synthetic_e2e.cc"
)

TX_LINE = re.compile(
    r"\[SSEM_SYNTHETIC_E2E_TX\]\s+"
    r"packet_id=(?P<packet_id>\d+)\s+"
    r"payload_fnv1a64=(?P<fingerprint>[0-9a-f]{16})\s+"
    r"aid=(?P<aid>\d+)\s+"
    r"ssp=(?P<ssp>[0-9a-f]+)\s+"
    r"port=(?P<port>\d+)\s+"
    r"transport=(?P<transport>\w+)\s+"
    r"status=(?P<status>\w+)\s+"
    r"station=(?P<station>\d+)\s+"
    r"intersection=(?P<intersection>\d+)\s+"
    r"request_id=(?P<request_id>\d+)\s+"
    r"requester=(?P<requester>\d+)\s+"
    r"sequence=(?P<sequence>\d+)\s+"
    r"inbound=(?P<inbound>\d+)\s+"
    r"outbound=(?P<outbound>\d+)\s+"
    r"duration=(?P<duration>\w+)"
)

RX_LINE = re.compile(
    r"\[SSEM_SYNTHETIC_E2E_RX\]\s+"
    r"packet_id=(?P<packet_id>\d+)\s+"
    r"payload_fnv1a64=(?P<fingerprint>[0-9a-f]{16})\s+"
    r"aid=(?P<aid>\d+)\s+"
    r"ssp=(?P<ssp>[0-9a-f]+)\s+"
    r"port=(?P<port>\d+)\s+"
    r"transport=(?P<transport>\w+)\s+"
    r"status=(?P<status>\w+)\s+"
    r"station=(?P<station>\d+)\s+"
    r"intersection=(?P<intersection>\d+)\s+"
    r"request_id=(?P<request_id>\d+)\s+"
    r"requester=(?P<requester>\d+)\s+"
    r"sequence=(?P<sequence>\d+)\s+"
    r"inbound=(?P<inbound>\d+)\s+"
    r"outbound=(?P<outbound>\d+)\s+"
    r"duration=(?P<duration>\w+)"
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
            f"STDOUT:\n{result.stdout[-12000:]}\n"
            f"STDERR:\n{result.stderr[-24000:]}"
        )
    return result


class TestSsemSyntheticE2e(unittest.TestCase):
    def test_signed_srem_drives_processing_then_granted_ssem_over_ns3(self):
        self.assertTrue(MAIN_SOURCE.is_file(), MAIN_SOURCE)
        self.assertTrue(MAIN_EXECUTABLE.is_file(), MAIN_EXECUTABLE)
        self.assertTrue(TEST_SOURCE.is_file(), TEST_SOURCE)

        run_checked(
            ["ninja", "-C", "cmake-cache", TARGET],
            cwd=ROOT,
            timeout=600,
            description="SSEM_SYNTHETIC_E2E_PRODUCTION_BUILD",
        )
        print("SSEM_SYNTHETIC_E2E_PRODUCTION_BUILD=PASS", flush=True)

        recipes = run_checked(
            ["ninja", "-C", "cmake-cache", "-t", "commands", TARGET],
            cwd=ROOT,
            timeout=60,
            description="SSEM_SYNTHETIC_E2E_BUILD_RECIPES",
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
        self.assertEqual(len(compile_commands), 1, "compile recipe not unique")
        self.assertEqual(len(link_commands), 1, "link recipe not unique")

        with tempfile.TemporaryDirectory(
            prefix="ssem-synthetic-e2e-"
        ) as temporary:
            temp = Path(temporary)
            test_object = temp / "test_ssem_synthetic_e2e.cc.o"
            test_binary = temp / "test_ssem_synthetic_e2e"

            compile_command = compile_commands[0].replace(
                str(MAIN_SOURCE), str(TEST_SOURCE)
            ).replace(
                MAIN_OBJECT + ".d", str(test_object) + ".d"
            ).replace(MAIN_OBJECT, str(test_object))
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
                    "SSEM_SYNTHETIC_E2E_COMPILE=FAIL\n"
                    f"STDOUT:\n{compiled.stdout[-8000:]}\n"
                    f"STDERR:\n{compiled.stderr[-24000:]}"
                )
            print("SSEM_SYNTHETIC_E2E_COMPILE=PASS", flush=True)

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
                timeout=240,
                check=False,
            )
            if linked.returncode != 0:
                self.fail(
                    "SSEM_SYNTHETIC_E2E_LINK=FAIL\n"
                    f"STDOUT:\n{linked.stdout[-8000:]}\n"
                    f"STDERR:\n{linked.stderr[-24000:]}"
                )
            print("SSEM_SYNTHETIC_E2E_LINK=PASS", flush=True)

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

            with temporary_pki("vehicle-srem") as srem_run:
                with temporary_pki("vehicle-ssem") as ssem_run:
                    executed = subprocess.run(
                        [str(test_binary), str(srem_run), str(ssem_run)],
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
            f"SSEM synthetic E2E failed rc={executed.returncode}\n"
            f"{output[-24000:]}",
        )
        self.assertIn("SSEM_SYNTHETIC_E2E=PASS", output)
        self.assertIn("SSEM_SYNTHETIC_E2E_SEMANTICS=PASS", output)
        self.assertIn("SSEM_SYNTHETIC_E2E_SECURITY=PASS", output)

        tx_records = {}
        for match in TX_LINE.finditer(output):
            record = match.groupdict()
            status = record["status"]
            self.assertNotIn(status, tx_records, f"duplicate TX {status}")
            tx_records[status] = record

        rx_records = {}
        for match in RX_LINE.finditer(output):
            record = match.groupdict()
            status = record["status"]
            self.assertNotIn(status, rx_records, f"duplicate RX {status}")
            rx_records[status] = record

        self.assertEqual(set(tx_records), {"processing", "granted"})
        self.assertEqual(set(rx_records), {"processing", "granted"})

        expected_common = {
            "aid": "637",
            "ssp": "01",
            "port": "2008",
            "transport": "SHB",
            "station": "1",
            "intersection": "42",
            "request_id": "7",
            "requester": "4711",
            "sequence": "5",
            "inbound": "2",
            "outbound": "10",
        }

        packet_ids = set()
        fingerprints = set()
        for status in ("processing", "granted"):
            tx = tx_records[status]
            rx = rx_records[status]

            for key, expected in expected_common.items():
                self.assertEqual(tx[key], expected, f"TX {status} {key}")
                self.assertEqual(rx[key], expected, f"RX {status} {key}")

            self.assertEqual(tx["packet_id"], rx["packet_id"])
            self.assertEqual(tx["fingerprint"], rx["fingerprint"])
            self.assertNotEqual(tx["packet_id"], "0")
            packet_ids.add(tx["packet_id"])
            fingerprints.add(tx["fingerprint"])

            for key in (
                "aid",
                "ssp",
                "port",
                "transport",
                "status",
                "station",
                "intersection",
                "request_id",
                "requester",
                "sequence",
                "inbound",
                "outbound",
                "duration",
            ):
                self.assertEqual(
                    tx[key],
                    rx[key],
                    f"TX/RX content mismatch for {status}.{key}",
                )

        self.assertEqual(len(packet_ids), 2, "TX packetId must differ per state")
        self.assertEqual(
            len(fingerprints), 2, "TX UPER fingerprint must differ per state"
        )
        self.assertEqual(tx_records["processing"]["duration"], "none")
        self.assertEqual(tx_records["granted"]["duration"], "8000")
        self.assertEqual(rx_records["processing"]["duration"], "none")
        self.assertEqual(rx_records["granted"]["duration"], "8000")

        for direction in ("SREM", "SSEM"):
            self.assertIn(
                f"[SSEM_SYNTHETIC_E2E_SECURITY] direction={direction}",
                output,
                f"missing security evidence for {direction}",
            )

        for status in ("processing", "granted"):
            packet_id = tx_records[status]["packet_id"]
            self.assertRegex(
                output,
                rf"\[SSEM_SYNTHETIC_E2E_SECURITY\] direction=SSEM .*"
                rf"packet_id={re.escape(packet_id)} .*"
                rf"aid=637 .*ssp=01 .*port=2008 .*transport=SHB .*"
                rf"cryptographic=PASS",
            )


if __name__ == "__main__":
    unittest.main(verbosity=2)
