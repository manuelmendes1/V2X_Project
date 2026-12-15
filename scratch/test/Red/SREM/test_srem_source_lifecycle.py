#!/usr/bin/env python3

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


class TestSremSourceLifecycle(unittest.TestCase):

    def test_source_and_manager_contracts(self):
        root = repository_root(Path(__file__))

        compiler = shutil.which("g++-11") or shutil.which("g++")
        self.assertIsNotNone(compiler, "g++-11/g++ não encontrado")

        sources = [
            root / "scratch/test/Red/SREM/test_srem_source_lifecycle.cc",
            root / "scratch/vanetza_integration/srem/source/srem_synthetic_source.cc",
            root / "scratch/vanetza_integration/srem/lifecycle/srem_request_manager.cc",
        ]

        missing = [str(path) for path in sources if not path.is_file()]
        self.assertFalse(missing, "Fontes ausentes:\n" + "\n".join(missing))

        with tempfile.TemporaryDirectory(
            prefix="srem-source-lifecycle-"
        ) as temp:
            binary = Path(temp) / "test_srem_source_lifecycle"

            command = [
                compiler,
                "-std=c++17",
                "-Wall",
                "-Wextra",
                "-Wpedantic",
                "-Werror",
                f"-I{root / 'scratch'}",
                *(str(path) for path in sources),
                "-o",
                str(binary),
            ]

            build = subprocess.run(
                command,
                cwd=root,
                capture_output=True,
                text=True,
                timeout=90,
                check=False,
            )

            self.assertEqual(
                build.returncode,
                0,
                msg=(
                    "SREM_SOURCE_LIFECYCLE_BUILD=FAIL\n"
                    f"STDOUT:\n{build.stdout}\n"
                    f"STDERR:\n{build.stderr}"
                ),
            )

            print("SREM_SOURCE_LIFECYCLE_BUILD=PASS")

            result = subprocess.run(
                [str(binary)],
                cwd=root,
                capture_output=True,
                text=True,
                timeout=30,
                check=False,
            )

            output = result.stdout + result.stderr
            print(output, end="")

            self.assertEqual(
                result.returncode,
                0,
                msg=f"Contratos source/lifecycle não satisfeitos:\n{output}",
            )
            self.assertIn("SREM_SOURCE_LIFECYCLE=PASS", output)


if __name__ == "__main__":
    unittest.main(verbosity=2)
