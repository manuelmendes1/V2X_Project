import subprocess
import sys
import tempfile
import unittest
from datetime import datetime, timezone
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "support"))

from cpp_harness import build_cpp_test


def repository_root(start):
    for candidate in (start.resolve(), *start.resolve().parents):
        if (
            (candidate / "ns3").is_file()
            and (candidate / "scratch" / "CMakeLists.txt").is_file()
        ):
            return candidate
    raise RuntimeError("Não foi possível localizar a raiz do ns-3.")


class TestCpmTemporalEpochReference(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.root = repository_root(Path(__file__))
        cls.tempdir = tempfile.TemporaryDirectory(
            prefix="cpm-temporal-epoch-reference-"
        )
        cls.binary = Path(cls.tempdir.name) / "test_temporal_epoch"
        integration = cls.root / "scratch/vanetza_integration"

        build_cpp_test(
            cls.root / "scratch/test/Green/CPM/test_cpm_temporal_epoch_reference.cc",
            [
                integration / "cpm/perception/cpm_temporal_transform.cc",
                integration / "context/its_time/its_time_converter.cc",
                integration / "context/its_time/its_start_time_parser.cc",
            ],
            ["-lvanetza_common"],
            cls.binary,
            cls.root,
        )
        print("CPM_TEMPORAL_EPOCH_BUILD=PASS")

    @classmethod
    def tearDownClass(cls):
        cls.tempdir.cleanup()

    def test_known_utc_epoch_anchor(self):
        its_epoch = datetime(2004, 1, 1, tzinfo=timezone.utc)
        known_utc = datetime(2026, 10, 22, 10, 0, 0,
                             tzinfo=timezone.utc)
        delta = known_utc - its_epoch
        independently_calculated_us = (
            (delta.days * 86400 + delta.seconds) * 1_000_000
            + delta.microseconds
        )

        self.assertEqual(independently_calculated_us, 719748000000000)

    def test_transform_matches_known_elapsed_times(self):
        result = subprocess.run(
            [str(self.binary)],
            capture_output=True,
            text=True,
            check=False,
        )
        output = result.stdout + result.stderr
        print(output, end="")

        self.assertEqual(result.returncode, 0, msg=output)
        self.assertIn("CPM_TEMPORAL_EPOCH_REFERENCE=PASS", output)


if __name__ == "__main__":
    unittest.main(verbosity=2)
