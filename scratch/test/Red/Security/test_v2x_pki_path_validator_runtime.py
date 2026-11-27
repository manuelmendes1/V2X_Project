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
    raise RuntimeError("Raiz do repositório ns-3 não encontrada")


def cache_value(cache_path, key):
    prefix = key + ":"
    for line in cache_path.read_text().splitlines():
        if line.startswith(prefix) and "=" in line:
            return line.split("=", 1)[1].strip()
    raise RuntimeError(f"Chave ausente no CMakeCache: {key}")


class TestV2xPkiPathValidatorRuntime(unittest.TestCase):

    @classmethod
    def setUpClass(cls):
        cls.root = repository_root(Path(__file__))

        cache = cls.root / "cmake-cache/CMakeCache.txt"
        if not cache.is_file():
            raise RuntimeError(f"CMakeCache inexistente: {cache}")

        compiler = cache_value(cache, "CMAKE_CXX_COMPILER")
        compiler_path = shutil.which(compiler) or compiler

        if not Path(compiler_path).is_file():
            raise RuntimeError(f"Compilador não encontrado: {compiler}")

        security = (
            cls.root
            / "scratch/vanetza_integration/wrappers/vanetza/security"
        )

        test_source = (
            cls.root
            / "scratch/test/Red/Security/"
              "test_v2x_pki_path_validator.cc"
        )
        implementation = security / "v2x_pki_path_validator.cc"

        for path in (test_source, implementation):
            if not path.is_file():
                raise RuntimeError(f"Fonte C++ inexistente: {path}")

        cls.tempdir = tempfile.TemporaryDirectory(
            prefix="v2x-pki-path-validator-"
        )
        cls.binary = Path(cls.tempdir.name) / "test_v2x_pki_path_validator"

        command = [
            compiler_path,
            "-std=c++23",
            "-O0",
            "-g",
            "-Wall",
            "-Wextra",
            "-pedantic",
            f"-I{security}",
            str(test_source),
            str(implementation),
            "-o",
            str(cls.binary),
        ]

        cls.env = os.environ.copy()

        compiled = subprocess.run(
            command,
            cwd=cls.root,
            env=cls.env,
            capture_output=True,
            text=True,
            check=False,
        )

        if compiled.returncode != 0:
            raise RuntimeError(
                "V2X_PKI_PATH_VALIDATOR_COMPILE=FAIL\n"
                f"Comando: {' '.join(command)}\n"
                f"STDOUT:\n{compiled.stdout}\n"
                f"STDERR:\n{compiled.stderr}"
            )

        print("V2X_PKI_PATH_VALIDATOR_COMPILE=PASS", flush=True)

    @classmethod
    def tearDownClass(cls):
        if hasattr(cls, "tempdir"):
            cls.tempdir.cleanup()

    def test_real_filesystem_path_policy(self):
        result = subprocess.run(
            [str(self.binary)],
            cwd=self.root,
            env=self.env,
            capture_output=True,
            text=True,
            check=False,
        )

        output = result.stdout + result.stderr
        print(output, end="", flush=True)

        self.assertEqual(result.returncode, 0, msg=output)

        expected = (
            "VALID_DIRECTORY=PASS",
            "VALID_FILE=PASS",
            "VALID_NESTED_FILE=PASS",
            "ROOT_SYMLINK_REJECTED=PASS",
            "ANCESTOR_SYMLINK_REJECTED=PASS",
            "FILE_SYMLINK_REJECTED=PASS",
            "PARENT_SYMLINK_REJECTED=PASS",
            "EMPTY_FILE_REJECTED=PASS",
            "UNREADABLE_FILE_REJECTED=PASS",
            "MISSING_FILE_REJECTED=PASS",
            "NON_REGULAR_FILE_REJECTED=PASS",
            "NON_DIRECTORY_COMPONENT_REJECTED=PASS",
            "TRAVERSAL_REJECTED=PASS",
            "ABSOLUTE_FILE_PATH_REJECTED=PASS",
            "V2X_PKI_PATH_VALIDATOR=PASS",
        )

        for marker in expected:
            self.assertIn(marker, output, msg=output)


if __name__ == "__main__":
    unittest.main(verbosity=2)
