import os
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


class TestVamRxPipeline(unittest.TestCase):
    def test_verified_freshness_identity_replay_pipeline(self):
        root = repository_root(Path(__file__))
        compiler = shutil.which("g++-11") or shutil.which("g++")
        self.assertIsNotNone(compiler, "g++-11/g++ não encontrado")

        vanetza_root = Path(
            os.environ.get(
                "V2X_VANETZA_ROOT",
                str(Path.home() / "opt" / "vanetza-cpm-gcc11"),
            )
        )
        r2_include = vanetza_root / "include/vanetza/asn1/its/r2"
        support_include = vanetza_root / "include/vanetza/asn1/support"

        sources = [
            root / "scratch/test/Red/VAM/test_vam_rx_pipeline.cc",
            root / (
                "scratch/vanetza_integration/context/packet/"
                "packet_context.cc"
            ),
            root / (
                "scratch/vanetza_integration/context/packet/"
                "packet_payload.cc"
            ),
            root / (
                "scratch/vanetza_integration/context/packet/"
                "packet_types.cc"
            ),
            root / (
                "scratch/vanetza_integration/context/its_time/"
                "its_time_converter.cc"
            ),
            root / (
                "scratch/vanetza_integration/context/its_time/"
                "its_start_time_parser.cc"
            ),
            root / (
                "scratch/vanetza_integration/context/"
                "its_station_identity/v2x_v3_identity_registry.cc"
            ),
            root / (
                "scratch/vanetza_integration/core/v2x_log.cc"
            ),
            root / (
                "scratch/vanetza_integration/vam/codec/"
                "vam_uper_encoder.cc"
            ),
            root / (
                "scratch/vanetza_integration/vam/codec/"
                "vam_uper_decoder.cc"
            ),
            root / (
                "scratch/vanetza_integration/vam/codec/"
                "vam_header_validator.cc"
            ),
            root / (
                "scratch/vanetza_integration/vam/cluster/"
                "vam_cluster_operation_validation.cc"
            ),
            root / (
                "scratch/vanetza_integration/vam/rx/"
                "vam_rx_pipeline.cc"
            ),
            root / (
                "scratch/vanetza_integration/wrappers/vanetza/security/"
                "v2x_v3_certificate_id.cc"
            ),
        ]

        with tempfile.TemporaryDirectory(
            prefix="vam-rx-pipeline-"
        ) as temp:
            binary = Path(temp) / "test_vam_rx_pipeline"

            command = [
                compiler,
                "-std=c++23",
                "-Wall",
                "-Wextra",
                "-Wpedantic",
                "-Werror",
                f"-I{root / 'scratch'}",
                f"-I{root / 'build/include'}",
                f"-I{root / 'cmake-cache/include'}",
                f"-I{vanetza_root / 'include'}",
                f"-I{r2_include}",
                f"-I{support_include}",
                *map(str, sources),
                f"-L{root / 'build/lib'}",
                f"-Wl,-rpath,{root / 'build/lib'}",
                "-lns3.47-network-default",
                "-lns3.47-core-default",
                f"-L{vanetza_root / 'lib'}",
                f"-Wl,-rpath,{vanetza_root / 'lib'}",
                "-lvanetza_asn1_its_r2",
                "-lvanetza_asn1",
                "-lvanetza_asn1_support",
                "-lvanetza_common",
                "-o",
                str(binary),
            ]

            build = subprocess.run(
                command,
                cwd=root,
                capture_output=True,
                text=True,
                timeout=120,
            )
            if build.returncode != 0:
                self.fail(
                    "VAM_RX_PIPELINE_BUILD=FAIL\n"
                    f"Comando: {' '.join(command)}\n"
                    f"STDOUT:\n{build.stdout}\nSTDERR:\n{build.stderr}"
                )

            print("VAM_RX_PIPELINE_BUILD=PASS")
            result = subprocess.run(
                [str(binary)],
                cwd=root,
                capture_output=True,
                text=True,
                timeout=30,
            )
            output = result.stdout + result.stderr
            print(output, end="")
            self.assertEqual(result.returncode, 0, msg=output)
            self.assertIn("VAM_RX_PIPELINE_TESTS=PASS", output)


if __name__ == "__main__":
    unittest.main(verbosity=2)
