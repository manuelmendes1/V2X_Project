#!/usr/bin/env python3

import os
from pathlib import Path
import re
import stat
import subprocess
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "support"))

from production_build import require_up_to_date_target


def repository_root(start: Path) -> Path:
    for candidate in (start.resolve(), *start.resolve().parents):
        if (candidate / "scratch/CMakeLists.txt").is_file():
            return candidate
    raise RuntimeError("V2X repository root not found")


class TestV3PkiIssuer(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.root = repository_root(Path(__file__))
        cls.executable = cls.root / "build/scratch/v2x_test_pki_issuer"
        require_up_to_date_target(
            cls.root,
            "v2x_test_pki_issuer",
            cls.executable,
        )

    def run_issuer(self, *arguments: str) -> subprocess.CompletedProcess:
        env = os.environ.copy()
        env["LC_ALL"] = "C"
        return subprocess.run(
            [str(self.executable), *arguments],
            cwd=self.root,
            env=env,
            text=True,
            capture_output=True,
            timeout=30,
            check=False,
        )

    def assert_profile(self, profile, domain, root_aids, aa_aids, at_aids):
        with tempfile.TemporaryDirectory(prefix="v2x-issuer-dry-run-") as tmp:
            result = self.run_issuer(
                "--output", str(Path(tmp) / "run"),
                "--profile", profile,
                "--dry-run",
            )
        output = result.stdout + result.stderr
        self.assertEqual(result.returncode, 0, output)
        expected = (
            "ISSUER_PROFILE=standard",
            f"CREDENTIAL_PROFILE={profile}",
            f"DOMAIN={domain}",
            f"ROOT_ISSUE_AIDS={root_aids}",
            f"AA_ISSUE_AIDS={aa_aids}",
            f"AT_APPLICATION_AIDS={at_aids}",
            "FILES_WRITTEN=0",
            "DRY_RUN=PASS",
        )
        for marker in expected:
            self.assertIn(marker, output)

    def test_vehicle_cam_only_profile(self):
        self.assert_profile(
            "vehicle-cam-only", "vehicle-v3", "36", "36", "36"
        )

    def test_vehicle_denm_only_profile(self):
        self.assert_profile(
            "vehicle-denm-only", "vehicle-v3", "37", "37", "37"
        )

    def test_vehicle_dual_aid_profile(self):
        self.assert_profile(
            "vehicle-dual-aid", "vehicle-v3", "36,37", "36,37", "36,37"
        )

    def test_vehicle_vam_profile(self):
        self.assert_profile(
            "vehicle-vam", "vehicle-v3", "638", "638", "638"
        )

    def test_vehicle_vam_execute_issues_aid_638_with_normative_ssp(self):
        with tempfile.TemporaryDirectory(prefix="v2x-issuer-vam-") as tmp:
            output = Path(tmp) / "run"
            result = self.run_issuer(
                "--output", str(output),
                "--profile", "vehicle-vam",
                "--execute",
            )
            text = result.stdout + result.stderr
            self.assertEqual(result.returncode, 0, text)
            self.assertIn("VAM_ROOT_AID_638_SSP_RANGE=01/FF", text)
            self.assertIn("VAM_AA_AID_638_SSP_RANGE=01/FF", text)
            self.assertIn("VAM_AT_AID_638_BITMAP_SSP=01", text)
            self.assertIn("ISSUANCE=PASS", text)
            self.assertTrue(
                (output / "issued-tickets/vam-only/veh0-ticket-000.cert").is_file()
            )

    def test_vehicle_srem_profile(self):
        self.assert_profile(
            "vehicle-srem", "vehicle-v3", "140", "140", "140"
        )

    def test_vehicle_ssem_profile(self):
        self.assert_profile(
            "vehicle-ssem", "vehicle-v3", "637", "637", "637"
        )

    def test_vehicle_ssem_execute_issues_aid_637_with_ssp_01(self):
        with tempfile.TemporaryDirectory(prefix="v2x-issuer-ssem-") as tmp:
            output = Path(tmp) / "run"
            result = self.run_issuer(
                "--output", str(output),
                "--profile", "vehicle-ssem",
                "--execute",
            )
            output_text = result.stdout + result.stderr
            self.assertEqual(result.returncode, 0, output_text)
            self.assertIn("SSEM_AT_AID_637_BITMAP_SSP=01", output_text)
            self.assertIn("ISSUANCE=PASS", output_text)

    def test_vehicle_srem_execute_issues_aid_140_with_normative_ssp(self):
        with tempfile.TemporaryDirectory(prefix="v2x-issuer-srem-") as tmp:
            output = Path(tmp) / "run"
            result = self.run_issuer(
                "--output", str(output),
                "--profile", "vehicle-srem",
                "--execute",
            )
            output_text = result.stdout + result.stderr

            self.assertEqual(result.returncode, 0, output_text)
            self.assertIn(
                "SREM_ROOT_AID_140_SSP_RANGE="
                "03C00000000000/FFFFFFFFFFFFFF",
                output_text,
            )
            self.assertIn(
                "SREM_AA_AID_140_SSP_RANGE="
                "03C00000000000/FFFFFFFFFFFFFF",
                output_text,
            )
            self.assertIn(
                "SREM_AT_AID_140_BITMAP_SSP=03C00000000000",
                output_text,
            )
            self.assertIn("ISSUANCE=PASS", output_text)

            self.assertTrue(
                (
                    output
                    / "issued-tickets/srem-only/veh0-ticket-000.cert"
                ).is_file()
            )
            self.assertTrue(
                (
                    output
                    / "issued-tickets/srem-only/veh0-ticket-000.pem"
                ).is_file()
            )

    def test_spatem_rsu_profile(self):
        self.assert_profile(
            "spatem-rsu", "rsu-spatem-v3", "137", "137", "137"
        )

    def test_cpm_rsu_profile(self):
        self.assert_profile(
            "cpm-rsu", "rsu-cpm-v3", "639", "639", "639"
        )

    def test_spatem_rejects_multiple_rsu_tickets(self):
        with tempfile.TemporaryDirectory(prefix="v2x-issuer-invalid-") as tmp:
            result = self.run_issuer(
                "--output", str(Path(tmp) / "run"),
                "--profile", "spatem-rsu",
                "--vehicles", "2",
                "--dry-run",
            )
        output = result.stdout + result.stderr
        self.assertNotEqual(result.returncode, 0, output)
        self.assertIn("exactly one fixed RSU ticket", output)

    def test_cpm_rejects_multiple_rsu_tickets(self):
        with tempfile.TemporaryDirectory(prefix="v2x-issuer-invalid-") as tmp:
            result = self.run_issuer(
                "--output", str(Path(tmp) / "run"),
                "--profile", "cpm-rsu",
                "--vehicles", "2",
                "--dry-run",
            )
        output = result.stdout + result.stderr
        self.assertNotEqual(result.returncode, 0, output)
        self.assertIn("exactly one fixed RSU ticket", output)

    def test_nested_validity_is_rejected(self):
        with tempfile.TemporaryDirectory(prefix="v2x-issuer-invalid-") as tmp:
            result = self.run_issuer(
                "--output", str(Path(tmp) / "run"),
                "--profile", "vehicle-dual-aid",
                "--root-days", "30",
                "--aa-days", "31",
                "--dry-run",
            )
        output = result.stdout + result.stderr
        self.assertNotEqual(result.returncode, 0, output)
        self.assertIn("AA validity must not exceed Root validity", output)

    def test_vehicle_execute_writes_private_immutable_bundle(self):
        with tempfile.TemporaryDirectory(prefix="v2x-issuer-run-") as tmp:
            output = Path(tmp) / "run"
            result = self.run_issuer(
                "--output", str(output),
                "--profile", "vehicle-dual-aid",
                "--execute",
            )
            text = result.stdout + result.stderr
            self.assertEqual(result.returncode, 0, text)
            self.assertIn("ISSUANCE=PASS", text)
            self.assertIn(f"GENERATION_PUBLISHED={output}", text)

            expected = (
                "authorities/root/root.cert",
                "authorities/root/root.pem",
                "authorities/aa/aa.cert",
                "authorities/aa/aa.pem",
                "trust-store/trusted-root.cert",
                "certificate-chain/root.cert",
                "certificate-chain/aa.cert",
                "issued-tickets/dual-aid/veh0-ticket-000.cert",
                "issued-tickets/dual-aid/veh0-ticket-000.pem",
                "credential-map.tsv",
                "manifest.txt",
            )
            for relative in expected:
                self.assertTrue((output / relative).is_file(), relative)

            self.assertEqual(
                (output / "credential-map.tsv").read_text(encoding="utf-8"),
                "veh0\tissued-tickets/dual-aid\tveh0-ticket\n",
            )
            self.assertEqual(stat.S_IMODE(output.stat().st_mode), 0o700)
            for relative in (
                "authorities/root",
                "authorities/aa",
                "issued-tickets/dual-aid",
            ):
                self.assertEqual(stat.S_IMODE((output / relative).stat().st_mode), 0o700)
            for relative in (
                "authorities/root/root.pem",
                "authorities/aa/aa.pem",
                "issued-tickets/dual-aid/veh0-ticket-000.pem",
            ):
                self.assertEqual(stat.S_IMODE((output / relative).stat().st_mode), 0o600)

    def test_rsu_execute_writes_runtime_bundles(self):
        for profile, runtime, prefix in (
            ("spatem-rsu", "ns3-runtime", "spatem"),
            ("cpm-rsu", "cpm-runtime", "cpm"),
        ):
            with self.subTest(profile=profile):
                with tempfile.TemporaryDirectory(prefix="v2x-issuer-rsu-") as tmp:
                    output = Path(tmp) / "run"
                    result = self.run_issuer(
                        "--output", str(output),
                        "--profile", profile,
                        "--execute",
                    )
                    text = result.stdout + result.stderr
                    self.assertEqual(result.returncode, 0, text)
                    for suffix in ("root.cert", "aa.cert", "rsu-ticket-000.cert", "rsu-ticket-000.pem"):
                        self.assertTrue((output / runtime / f"{prefix}-{suffix}").is_file())
                    self.assertEqual(
                        stat.S_IMODE((output / runtime / f"{prefix}-rsu-ticket-000.pem").stat().st_mode),
                        0o600,
                    )

    def test_existing_output_is_not_overwritten(self):
        with tempfile.TemporaryDirectory(prefix="v2x-issuer-existing-") as tmp:
            output = Path(tmp) / "run"
            output.mkdir()
            sentinel = output / "sentinel"
            sentinel.write_text("keep", encoding="utf-8")
            result = self.run_issuer(
                "--output", str(output),
                "--profile", "vehicle-dual-aid",
                "--execute",
            )
            text = result.stdout + result.stderr
            self.assertNotEqual(result.returncode, 0, text)
            self.assertIn("refusing to overwrite", text)
            self.assertEqual(sentinel.read_text(encoding="utf-8"), "keep")

    def test_execute_writes_root_signed_crl_with_next_update(self):
        with tempfile.TemporaryDirectory(prefix="v2x-issuer-crl-") as tmp:
            output = Path(tmp) / "run"
            result = self.run_issuer(
                "--output", str(output),
                "--profile", "vehicle-dual-aid",
                "--crl-validity-seconds", "3600",
                "--execute",
            )
            text = result.stdout + result.stderr
            self.assertEqual(result.returncode, 0, text)
            self.assertIn("CRL_ROOT_SIGNATURE=PASS", text)
            self.assertIn("CRL_AID=622", text)
            self.assertIn("CRL_ENTRY_COUNT=0", text)
            crl = output / "revocation/crl.oer"
            self.assertTrue(crl.is_file())
            self.assertGreater(crl.stat().st_size, 0)
            self.assertEqual(stat.S_IMODE((output / "revocation").stat().st_mode), 0o700)
            self.assertEqual(list(output.parent.glob(".staging-*")), [])
            manifest = (output / "manifest.txt").read_text(encoding="utf-8")
            self.assertIn("crl_aid=622", manifest)
            this_update = re.search(r"^crl_this_update=(\d+)$", manifest, re.MULTILINE)
            next_update = re.search(r"^crl_next_update=(\d+)$", manifest, re.MULTILINE)
            self.assertIsNotNone(this_update)
            self.assertIsNotNone(next_update)
            self.assertEqual(int(next_update.group(1)) - int(this_update.group(1)), 3600)
            self.assertIn("crl_entry_count=0", manifest)

    def test_revoke_aa_writes_crl_with_one_entry(self):
        with tempfile.TemporaryDirectory(prefix="v2x-issuer-crl-revoke-") as tmp:
            output = Path(tmp) / "run"
            result = self.run_issuer(
                "--output", str(output),
                "--profile", "spatem-rsu",
                "--revoke-aa",
                "--execute",
            )
            text = result.stdout + result.stderr
            self.assertEqual(result.returncode, 0, text)
            self.assertIn("CRL_ENTRY_COUNT=1", text)
            self.assertIn("crl_entry_count=1", (output / "manifest.txt").read_text(encoding="utf-8"))

    def test_invalid_crl_validity_is_rejected(self):
        with tempfile.TemporaryDirectory(prefix="v2x-issuer-invalid-crl-") as tmp:
            result = self.run_issuer(
                "--output", str(Path(tmp) / "run"),
                "--profile", "vehicle-dual-aid",
                "--crl-validity-seconds", "0",
                "--dry-run",
            )
        output = result.stdout + result.stderr
        self.assertNotEqual(result.returncode, 0, output)
        self.assertIn("--crl-validity-seconds must be between 1 and", output)


if __name__ == "__main__":
    unittest.main(verbosity=2)
