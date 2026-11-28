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
            (candidate / "scratch" / "CMakeLists.txt").is_file()
            and (candidate / ".git").exists()
        ):
            return candidate

    raise RuntimeError("Raiz do repositorio ns-3 nao encontrada.")


class TestVamPotiContract(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.root = find_repository_root(Path(__file__))
        cls.tempdir = tempfile.TemporaryDirectory(prefix="vam-poti-contract-")
        cls.binary = Path(cls.tempdir.name) / "test_vam_poti_contract"

        test_source = cls.root / "scratch/test/Red/VAM/test_vam_poti_contract.cc"
        implementation_sources = [
            cls.root / "scratch/vanetza_integration/vam/poti/vam_poti_validation.cc",
            cls.root / "scratch/vanetza_integration/vam/poti/vam_poti_temporal_transform.cc",
            cls.root / "scratch/vanetza_integration/context/its_time/its_time_converter.cc",
            cls.root / "scratch/vanetza_integration/context/its_time/its_start_time_parser.cc",
        ]

        build_cpp_test(
            test_source,
            implementation_sources,
            ["-lvanetza_common"],
            cls.binary,
            cls.root,
        )
        print("VAM_POTI_CONTRACT_BUILD=PASS")

    @classmethod
    def tearDownClass(cls):
        if hasattr(cls, "tempdir"):
            cls.tempdir.cleanup()

    def test_poti_contract(self):
        result = subprocess.run(
            [str(self.binary)],
            cwd=self.root,
            capture_output=True,
            text=True,
            check=False,
            timeout=20,
        )

        output = result.stdout + result.stderr
        if output:
            print(output, end="")

        self.assertEqual(
            result.returncode,
            0,
            msg=(
                "O contrato PoTi VAM falhou.\n"
                f"Exit code: {result.returncode}\n"
                f"Saida:\n{output}"
            ),
        )
        self.assertIn("VAM_POTI_CONTRACT=PASS", output)


if __name__ == "__main__":
    unittest.main(verbosity=2)
