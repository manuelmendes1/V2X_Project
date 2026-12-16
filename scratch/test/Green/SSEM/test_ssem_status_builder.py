import subprocess
import tempfile
import unittest
from pathlib import Path


ROOT = Path(__file__).resolve().parents[4]


class TestSsemStatusBuilder(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.tempdir = tempfile.TemporaryDirectory(prefix="ssem-status-builder-")
        cls.binary = Path(cls.tempdir.name) / "test_ssem_status_builder"

        source = (
            ROOT / "scratch/test/Green/SSEM/test_ssem_status_builder.cc"
        )
        implementation = (
            ROOT / "scratch/vanetza_integration/ssem/correlation/"
            "srem_ssem_status_builder.cc"
        )
        required = [source, implementation]
        missing = [str(path) for path in required if not path.is_file()]
        if missing:
            raise RuntimeError(
                "SSEM_STATUS_BUILDER_MISSING_INPUTS:\n"
                + "\n".join(missing)
            )

        compile_result = subprocess.run(
            [
                "g++",
                "-std=c++20",
                "-Wall",
                "-Wextra",
                "-Wpedantic",
                f"-I{ROOT / 'scratch'}",
                str(source),
                str(implementation),
                "-o",
                str(cls.binary),
            ],
            cwd=ROOT,
            capture_output=True,
            text=True,
            check=False,
            timeout=120,
        )
        if compile_result.returncode != 0:
            raise RuntimeError(
                "SSEM_STATUS_BUILDER_COMPILE_FAILURE\n"
                f"STDOUT:\n{compile_result.stdout}\n"
                f"STDERR:\n{compile_result.stderr}"
            )

    @classmethod
    def tearDownClass(cls):
        cls.tempdir.cleanup()

    def test_status_builder_contract(self):
        result = subprocess.run(
            [str(self.binary)],
            cwd=ROOT,
            capture_output=True,
            text=True,
            check=False,
            timeout=20,
        )
        self.assertEqual(
            result.returncode,
            0,
            msg=f"STDOUT:\n{result.stdout}\nSTDERR:\n{result.stderr}",
        )
        self.assertIn("SSEM_STATUS_BUILDER_TESTS=PASS", result.stdout)
        self.assertIn("SSEM_STATUS_BUILDER_FAILED=0", result.stdout)
        print(result.stdout, end="")


if __name__ == "__main__":
    unittest.main(verbosity=2)
