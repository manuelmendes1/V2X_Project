import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path


def repository_root(path: Path) -> Path:
    for candidate in path.resolve().parents:
        if (candidate / "scratch" / "CMakeLists.txt").is_file():
            return candidate
    raise RuntimeError("Não foi possível localizar a raiz do ns-3.")


class TestVamLogicalClock(unittest.TestCase):
    def test_logical_clock_and_tx_time_mapping(self):
        root = repository_root(Path(__file__))
        compiler = shutil.which("g++-11") or shutil.which("g++")
        self.assertIsNotNone(compiler, "g++-11/g++ não encontrado")

        source = (
            root
            / "scratch/vanetza_integration/vam/time/vam_logical_clock.cc"
        )
        test_source = Path(__file__).with_suffix(".cc")

        with tempfile.TemporaryDirectory(
            prefix="vam-logical-clock-"
        ) as directory:
            binary = Path(directory) / "test_vam_logical_clock"

            command = [
                compiler,
                "-std=c++17",
                "-Wall",
                "-Wextra",
                "-Werror",
                "-pedantic",
                "-I",
                str(root / "scratch"),
                str(source),
                str(test_source),
                "-o",
                str(binary),
            ]

            build = subprocess.run(
                command,
                text=True,
                capture_output=True,
                check=False,
            )

            self.assertEqual(
                build.returncode,
                0,
                msg=build.stdout + build.stderr,
            )

            result = subprocess.run(
                [str(binary)],
                text=True,
                capture_output=True,
                check=False,
            )

            self.assertEqual(
                result.returncode,
                0,
                msg=result.stdout + result.stderr,
            )
            self.assertIn("VAM_LOGICAL_CLOCK=PASS", result.stdout)


if __name__ == "__main__":
    unittest.main()
