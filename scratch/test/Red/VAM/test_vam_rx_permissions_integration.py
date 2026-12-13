import re
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path


def repository_root(start):
    for candidate in (start.resolve(), *start.resolve().parents):
        if (
            (candidate / "ns3").is_file()
            and (candidate / "scratch" / "CMakeLists.txt").is_file()
        ):
            return candidate
    raise RuntimeError("Não foi possível localizar a raiz do ns-3.")


class TestVamRxPermissionsIntegration(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.root = repository_root(Path(__file__))
        cls.btp_cc = (
            cls.root
            / "scratch/vanetza_integration/wrappers/vanetza/btp/vanetza_btp_adapter.cc"
        ).read_text(encoding="utf-8")
        cls.geonet_cc = (
            cls.root
            / "scratch/vanetza_integration/wrappers/vanetza/geonet/vanetza_geonet_adapter.cc"
        ).read_text(encoding="utf-8")
        cls.runtime_cc = (
            cls.root
            / "scratch/vanetza_integration/vanetza_runtime/vanetza_runtime.cc"
        ).read_text(encoding="utf-8")

    def test_cpp_metadata_path_preserves_three_permission_states(self):
        compiler = shutil.which("g++-11") or shutil.which("g++")
        self.assertIsNotNone(compiler, "g++-11/g++ não encontrado")

        source = self.root / "scratch/test/Red/VAM/test_vam_rx_permissions_integration.cc"
        with tempfile.TemporaryDirectory(prefix="vam-rx-permissions-") as temp:
            binary = Path(temp) / "test_vam_rx_permissions_integration"
            command = [
                compiler,
                "-std=c++23",
                "-Wall",
                "-Wextra",
                "-Wpedantic",
                "-Werror",
                f"-I{self.root / 'scratch'}",
                f"-I{self.root / 'build/include'}",
                f"-I{self.root / 'cmake-cache/include'}",
                str(source),
                "-o",
                str(binary),
            ]
            build = subprocess.run(
                command,
                cwd=self.root,
                capture_output=True,
                text=True,
                check=False,
                timeout=60,
            )
            if build.returncode != 0:
                self.fail(
                    "VAM_RX_PERMISSIONS_BUILD=FAIL\n"
                    f"Comando: {' '.join(command)}\n"
                    f"STDOUT:\n{build.stdout}\nSTDERR:\n{build.stderr}"
                )

            print("VAM_RX_PERMISSIONS_BUILD=PASS")
            result = subprocess.run(
                [str(binary)],
                cwd=self.root,
                capture_output=True,
                text=True,
                check=False,
                timeout=20,
            )
            output = result.stdout + result.stderr
            print(output, end="")
            self.assertEqual(result.returncode, 0, msg=output)
            self.assertIn("VAM_RX_PERMISSIONS_INTEGRATION=PASS", output)

    def test_production_adapters_use_the_exercised_conversion_helpers(self):
        self.assertRegex(
            self.btp_cc,
            r"CaptureRawGeoNetPermissions\s*\(\s*ind\.permissions\s*,\s*data\s*\)",
            "BTP_INDICATION_DOES_NOT_USE_TESTED_CAPTURE_HELPER",
        )
        self.assertRegex(
            self.geonet_cc,
            r"CopyRawGeoNetPermissions\s*\(\s*rx\s*,\s*data\s*\)",
            "GEONET_ADAPTER_DOES_NOT_USE_TESTED_COPY_HELPER",
        )

        self.assertRegex(
            self.runtime_cc,
            r"detail::CopyRawGeoNetPermissions\s*\(\s*source\s*,\s*target\.geonet\s*\)",
            "PACKET_CONTEXT_DOES_NOT_USE_TESTED_COPY_HELPER",
        )
        runtime_handler_calls = re.findall(
            r"CopyReceivedGeoNetPermissions\s*\(\s*\*ctx\s*,\s*rx\s*\)",
            self.runtime_cc,
        )
        # Derive the expectation from the registered application handlers
        # instead of freezing a count that changes when a new protocol is
        # added (CAM, DENM, SPATEM, CPM, VAM, SREM, ...).
        handler_markers = re.findall(
            r"ctx->btpDestinationPort\s*=\s*rx\.destinationPort",
            self.runtime_cc,
        )
        self.assertGreaterEqual(
            len(handler_markers),
            5,
            "EXPECTED_AT_LEAST_FIVE_APPLICATION_HANDLERS",
        )
        self.assertEqual(
            len(runtime_handler_calls),
            len(handler_markers),
            "EVERY_APPLICATION_HANDLER_MUST_PRESERVE_PERMISSIONS",
        )


if __name__ == "__main__":
    unittest.main(verbosity=2)
