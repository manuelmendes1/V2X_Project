import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path


def repository_root(start: Path) -> Path:
    for candidate in (start.resolve(), *start.resolve().parents):
        if (
            (candidate / "ns3").is_file()
            and (candidate / "scratch" / "CMakeLists.txt").is_file()
        ):
            return candidate

    raise RuntimeError("Raiz ns-3 não encontrada")


class TestSsemSequenceNumbers(unittest.TestCase):
    def test_sequence_numbers_and_retry_contract(self):
        root = repository_root(Path(__file__))
        compiler = shutil.which("g++-11") or shutil.which("g++")
        self.assertIsNotNone(compiler, "g++-11/g++ não encontrado")

        base = root / "scratch/vanetza_integration"

        sources = [
            root / "scratch/test/Green/SSEM/test_ssem_sequence_numbers.cc",
            base / "ssem/controller/ssem_controller.cc",
            base / "ssem/registry/ssem_request_registry.cc",
        ]

        missing = [str(path) for path in sources if not path.is_file()]
        self.assertFalse(missing, "Fontes em falta:\n" + "\n".join(missing))

        cmake = (root / "scratch/CMakeLists.txt").read_text()
        self.assertIn(
            "ssem/controller/ssem_controller.cc",
            cmake,
        )

        with tempfile.TemporaryDirectory(prefix="ssem-sequences-") as temp:
            binary = Path(temp) / "test_ssem_sequence_numbers"

            command = [
                compiler,
                "-std=c++23",
                "-Wall",
                "-Wextra",
                "-Wpedantic",
                "-Werror",
                f"-I{root / 'scratch'}",
            ]
            command.extend(str(source) for source in sources)
            command.extend(["-o", str(binary)])

            build = subprocess.run(
                command,
                cwd=root,
                capture_output=True,
                text=True,
                timeout=180,
            )

            if build.returncode != 0:
                self.fail(
                    "SSEM_SEQUENCE_NUMBERS_BUILD=FAIL\n"
                    f"STDOUT:\n{build.stdout}\n"
                    f"STDERR:\n{build.stderr}"
                )

            print("SSEM_SEQUENCE_NUMBERS_BUILD=PASS", flush=True)

            run = subprocess.run(
                [str(binary)],
                cwd=root,
                capture_output=True,
                text=True,
                timeout=60,
            )

            output = run.stdout + run.stderr
            print(output, end="")
            self.assertEqual(run.returncode, 0, output)
            self.assertIn("SSEM_SEQUENCE_NUMBERS=PASS", output)


if __name__ == "__main__":
    unittest.main(verbosity=2)
