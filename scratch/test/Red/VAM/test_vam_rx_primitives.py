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


class TestVamRxPrimitives(unittest.TestCase):
    def test_decoder_replay_and_reception_contracts(self):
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

        test_source = (
            root / "scratch/test/Red/VAM/test_vam_rx_primitives.cc"
        )
        sources = [
            test_source,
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
        ]

        with tempfile.TemporaryDirectory(
            prefix="vam-rx-primitives-"
        ) as temp:
            binary = Path(temp) / "test_vam_rx_primitives"

            command = [
                compiler,
                "-std=c++23",
                "-Wall",
                "-Wextra",
                "-Wpedantic",
                "-Werror",
                f"-I{root / 'scratch'}",
                f"-I{vanetza_root / 'include'}",
                f"-I{r2_include}",
                f"-I{support_include}",
                *map(str, sources),
                f"-L{vanetza_root / 'lib'}",
                f"-Wl,-rpath,{vanetza_root / 'lib'}",
                "-lvanetza_asn1_its_r2",
                "-lvanetza_asn1",
                "-lvanetza_asn1_support",
                "-o",
                str(binary),
            ]

            build = subprocess.run(
                command,
                cwd=root,
                capture_output=True,
                text=True,
                timeout=90,
            )
            if build.returncode != 0:
                self.fail(
                    "VAM_RX_PRIMITIVES_BUILD=FAIL\n"
                    f"Comando: {' '.join(command)}\n"
                    f"STDOUT:\n{build.stdout}\nSTDERR:\n{build.stderr}"
                )

            print("VAM_RX_PRIMITIVES_BUILD=PASS")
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
            self.assertIn("VAM_RX_PRIMITIVES_TESTS=PASS", output)


if __name__ == "__main__":
    unittest.main(verbosity=2)
