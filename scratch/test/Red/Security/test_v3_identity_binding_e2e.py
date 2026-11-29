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
from pki_fixture import temporary_pki
from production_build import require_up_to_date_target


class TestV3IdentityBindingEndToEnd(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        main_source = ROOT / "scratch/v2x/v2x_sumo.cc"
        main_executable = ROOT / "build/scratch/ns3.47-v2x_sumo-default"
        main_object = (
            "scratch/CMakeFiles/scratch_v2x_sumo.dir/v2x/v2x_sumo.cc.o"
        )
        test_source = ROOT / "scratch/test/Red/Security/test_v3_identity_binding_e2e.cc"
        require_up_to_date_target(
            ROOT, "ns3.47-v2x_sumo-default", main_executable
        )

        recipes = subprocess.run(
            ["ninja", "-C", "cmake-cache", "-t", "commands", "ns3.47-v2x_sumo-default"],
            cwd=ROOT,
            text=True,
            capture_output=True,
            timeout=30,
            check=False,
        )
        if recipes.returncode != 0:
            raise RuntimeError(f"E2E_NINJA_COMMANDS=FAIL\n{recipes.stderr}")
        commands = recipes.stdout.splitlines()
        compile_commands = [
            line for line in commands
            if str(main_source) in line and re.search(r"\s-c\s", line)
        ]
        link_commands = [
            line for line in commands
            if str(main_executable) in line and main_object in line and " -o " in line
        ]
        if len(compile_commands) != 1 or len(link_commands) != 1:
            raise RuntimeError(
                "E2E_BUILD_RECIPE_RESOLUTION_FAILED "
                f"compile={len(compile_commands)} link={len(link_commands)}"
            )

        cls.tempdir = tempfile.TemporaryDirectory(prefix="v3-identity-e2e-build-")
        build_dir = Path(cls.tempdir.name)
        cls.binary = build_dir / "test_v3_identity_binding_e2e"
        test_object = build_dir / "test_v3_identity_binding_e2e.cc.o"
        compile_command = compile_commands[0].replace(
            str(main_source), str(test_source)
        ).replace(
            main_object + ".d", str(test_object) + ".d"
        ).replace(
            main_object, str(test_object)
        )
        compiled = subprocess.run(
            compile_command,
            shell=True,
            executable="/bin/bash",
            cwd=ROOT / "cmake-cache",
            text=True,
            capture_output=True,
            timeout=180,
            check=False,
        )
        if compiled.returncode != 0:
            raise RuntimeError(
                "E2E_COMPILE=FAIL\n"
                + compiled.stdout[-5000:]
                + compiled.stderr[-12000:]
            )

        link_command = link_commands[0].replace(
            str(main_executable), str(cls.binary)
        ).replace(
            main_object, str(test_object)
        )
        linked = subprocess.run(
            link_command,
            shell=True,
            executable="/bin/bash",
            cwd=ROOT / "cmake-cache",
            text=True,
            capture_output=True,
            timeout=180,
            check=False,
        )
        if linked.returncode != 0:
            raise RuntimeError(
                "E2E_LINK=FAIL\n"
                + linked.stdout[-5000:]
                + linked.stderr[-12000:]
            )

        cls.env = os.environ.copy()
        runtime_paths = [
            str(ROOT / "build/lib"),
            str(Path.home() / "opt/vanetza-cpm-gcc11/lib"),
            str(Path.home() / "opt/geographiclib-gcc11/lib"),
            "/usr/local/lib",
        ]
        if cls.env.get("LD_LIBRARY_PATH"):
            runtime_paths.append(cls.env["LD_LIBRARY_PATH"])
        cls.env["LD_LIBRARY_PATH"] = ":".join(runtime_paths)

    @classmethod
    def tearDownClass(cls):
        if hasattr(cls, "tempdir"):
            cls.tempdir.cleanup()

    def test_four_aid_binding_matrix_with_real_pki_and_crl(self):
        profiles = {
            "vehicle-dual-aid": (36, 37),
            "spatem-rsu": (137,),
            "cpm-rsu": (639,),
        }
        for profile, aids in profiles.items():
            with self.subTest(profile=profile):
                with temporary_pki(profile) as normal:
                    with temporary_pki(profile, revoke_aa=True) as revoked:
                        with temporary_pki(
                            profile, crl_validity_seconds=60
                        ) as expiring:
                            result = subprocess.run(
                                [
                                    str(self.binary),
                                    profile,
                                    str(normal),
                                    str(revoked),
                                    str(expiring),
                                ],
                                cwd=ROOT,
                                env=self.env,
                                text=True,
                                capture_output=True,
                                timeout=120,
                                check=False,
                            )
                output = result.stdout + result.stderr
                for line in output.splitlines():
                    if line.startswith("E2E_"):
                        print(line, flush=True)
                self.assertEqual(result.returncode, 0, output)
                self.assertIn("V3_IDENTITY_BINDING_E2E=PASS", output)
                self.assertIn("E2E_FAILED=0", output)
                self.assertIn(f"E2E_CASES={len(aids) * 6}", output)
                for aid in aids:
                    for case in (
                        "VALID",
                        "MISSING_ID",
                        "UNREGISTERED_ID",
                        "TICKET_A_ENDPOINT_B",
                        "REVOKED_AA",
                        "EXPIRED_CRL",
                    ):
                        self.assertIn(f"E2E_AID_{aid}_{case}=PASS", output)


if __name__ == "__main__":
    unittest.main(verbosity=2)
