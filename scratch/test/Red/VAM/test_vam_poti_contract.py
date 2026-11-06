import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path


def find_repository_root(start):
    resolved = start.resolve()

    for candidate in (resolved, *resolved.parents):
        if (
            (candidate / "scratch" / "CMakeLists.txt").is_file()
            and (candidate / ".git").exists()
        ):
            return candidate

    raise RuntimeError(
        "Não foi possível localizar a checkout: "
        "scratch/CMakeLists.txt e .git não encontrados."
    )


class TestVamPotiContract(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.root = find_repository_root(Path(__file__))
        cls.tempdir = tempfile.TemporaryDirectory(
            prefix="vam-poti-contract-"
        )
        cls.binary = Path(cls.tempdir.name) / "test_vam_poti_contract"

        compiler = shutil.which("g++")
        if not compiler:
            cls.tempdir.cleanup()
            raise RuntimeError("Não foi encontrado o compilador g++.")

        cls.test_source = (
            cls.root
            / "scratch/test/Red/VAM/test_vam_poti_contract.cc"
        )

        cls.implementation_sources = [
            cls.root
            / "scratch/vanetza_integration/vam/poti/"
              "vam_poti_validation.cc",
            cls.root
            / "scratch/vanetza_integration/vam/poti/"
              "vam_poti_temporal_transform.cc",
        ]

        command = [
            compiler,
            "-std=c++17",
            "-Wall",
            "-Wextra",
            "-Wpedantic",
            "-Werror",
            f"-I{cls.root / 'scratch'}",
            str(cls.test_source),
            *(str(source) for source in cls.implementation_sources),
            "-o",
            str(cls.binary),
        ]

        result = subprocess.run(
            command,
            cwd=cls.root,
            capture_output=True,
            text=True,
            check=False,
        )

        if result.returncode != 0:
            cls.tempdir.cleanup()
            raise RuntimeError(
                "Compilação do contrato PoTi VAM falhou.\n"
                f"Comando: {' '.join(command)}\n"
                f"STDOUT:\n{result.stdout}\n"
                f"STDERR:\n{result.stderr}"
            )

        print("VAM_POTI_CONTRACT_BUILD=PASS")

    @classmethod
    def tearDownClass(cls):
        cls.tempdir.cleanup()

    def test_poti_contract(self):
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
                "O contrato PoTi VAM falhou.\n"
                f"Exit code: {result.returncode}\n"
                f"Saída:\n{output}"
            ),
        )

        self.assertIn("VAM_POTI_CONTRACT=PASS", output)


if __name__ == "__main__":
    unittest.main(verbosity=2)
