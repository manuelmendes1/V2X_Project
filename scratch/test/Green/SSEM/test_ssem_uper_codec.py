import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path


ROOT = Path(__file__).resolve().parents[4]


class TestSsemUperCodec(unittest.TestCase):
    def test_uper_roundtrip_preserves_semantics(self):
        compiler = shutil.which("g++-11") or shutil.which("g++")
        self.assertIsNotNone(compiler, "g++ não encontrado")

        with tempfile.TemporaryDirectory(prefix="ssem-uper-") as temp:
            binary = Path(temp) / "test_ssem_uper_codec"
            command = [
                compiler,
                "-std=c++17",
                "-Wall",
                "-Wextra",
                "-I" + str(ROOT / "scratch"),
                "-I/usr/local/include",
                "-I/usr/local/include/vanetza/asn1/support",
                str(ROOT / "scratch/test/Green/SSEM/test_ssem_uper_codec.cc"),
                str(ROOT / "scratch/vanetza_integration/wrappers/vanetza/ssem/vanetza_ssem_codec.cc"),
                "-L/usr/local/lib",
                "-Wl,-rpath,/usr/local/lib",
                "-lvanetza_asn1_its",
                "-lvanetza_asn1",
                "-lvanetza_asn1_support",
                "-o",
                str(binary),
            ]
            build = subprocess.run(
                command, cwd=ROOT, capture_output=True, text=True, timeout=90
            )
            if build.returncode != 0:
                self.fail(
                    "SSEM_UPER_BUILD=FAIL\n"
                    + build.stdout
                    + "\n"
                    + build.stderr
                )

            run = subprocess.run(
                [str(binary)], cwd=ROOT, capture_output=True,
                text=True, timeout=20,
            )
            output = run.stdout + run.stderr
            print(output, end="")
            self.assertEqual(run.returncode, 0, output)
            self.assertIn("SSEM_UPER_CODEC=PASS", output)


if __name__ == "__main__":
    unittest.main(verbosity=2)
