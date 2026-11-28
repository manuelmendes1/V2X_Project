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


class TestCpmSyntheticPerceptionSource(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.root = find_repository_root(Path(__file__))
        cls.tempdir = tempfile.TemporaryDirectory(
            prefix="cpm-synthetic-perception-"
        )
        cls.binary = (
            Path(cls.tempdir.name)
            / "test_cpm_synthetic_perception_source"
        )

        test_source = (
            cls.root
            / "scratch/test/Green/CPM/"
            "test_cpm_synthetic_perception_source.cc"
        )
        implementation_dir = (
            cls.root / "scratch/vanetza_integration/cpm/perception"
        )
        its_time_dir = (
            cls.root / "scratch/vanetza_integration/context/its_time"
        )

        build_cpp_test(
            test_source,
            [
                implementation_dir / "cpm_coordinate_transform.cc",
                implementation_dir / "cpm_temporal_transform.cc",
                implementation_dir / "cpm_track_history.cc",
                implementation_dir / "cpm_synthetic_perception_source.cc",
                its_time_dir / "its_time_converter.cc",
                its_time_dir / "its_start_time_parser.cc",
            ],
            ["-lvanetza_common"],
            cls.binary,
            cls.root,
        )

        print("CPM_SYNTHETIC_PERCEPTION_BUILD=PASS")

    @classmethod
    def tearDownClass(cls):
        cls.tempdir.cleanup()

    def test_synthetic_source_contract(self):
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
                "O contrato da fonte sintética CPM falhou.\n"
                f"Exit code: {result.returncode}\n"
                f"Saída:\n{output}"
            ),
        )
        self.assertIn("CPM_SYNTHETIC_PERCEPTION_SOURCE=PASS", output)


if __name__ == "__main__":
    unittest.main(verbosity=2)
