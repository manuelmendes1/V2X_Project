import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "support"))

from cpp_harness import build_cpp_test


def find_repository_root(start):
    resolved = start.resolve()

    for candidate in (resolved, *resolved.parents):
        if (
            (candidate / "ns3").is_file()
            and (candidate / "scratch" / "CMakeLists.txt").is_file()
        ):
            return candidate

    raise RuntimeError("Não foi possível localizar a raiz do ns-3.")


class TestCpmTemporalTransform(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.root = find_repository_root(Path(__file__))
        cls.tempdir = tempfile.TemporaryDirectory(
            prefix="cpm-temporal-transform-"
        )
        cls.binary = Path(cls.tempdir.name) / "test_cpm_temporal_transform"
        integration = cls.root / "scratch/vanetza_integration"

        build_cpp_test(
            cls.root / "scratch/test/Green/CPM/test_cpm_temporal_transform.cc",
            [
                integration / "cpm/perception/cpm_temporal_transform.cc",
                integration / "context/its_time/its_time_converter.cc",
                integration / "context/its_time/its_start_time_parser.cc",
            ],
            ["-lvanetza_common"],
            cls.binary,
            cls.root,
        )
        print("CPM_TEMPORAL_TRANSFORM_BUILD=PASS")

    @classmethod
    def tearDownClass(cls):
        cls.tempdir.cleanup()

    def test_temporal_contract(self):
        result = subprocess.run(
            [str(self.binary)],
            cwd=self.root,
            capture_output=True,
            text=True,
            check=False,
        )

        output = result.stdout + result.stderr
        if output:
            print(output, end="")

        self.assertEqual(
            result.returncode,
            0,
            msg=(
                "O contrato temporal CPM falhou.\n"
                f"Exit code: {result.returncode}\n"
                f"Saída:\n{output}"
            ),
        )
        self.assertIn("CPM_TEMPORAL_TRANSFORM=PASS", output)


if __name__ == "__main__":
    unittest.main(verbosity=2)
