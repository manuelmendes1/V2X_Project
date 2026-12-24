import os
import re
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


def vanetza_root(root: Path) -> Path:
    configured = os.environ.get("V2X_VANETZA_ROOT")
    if configured:
        return Path(configured).expanduser().resolve()

    for cache in (
        root / "cmake-cache" / "CMakeCache.txt",
        root / "build" / "CMakeCache.txt",
    ):
        if cache.is_file():
            match = re.search(
                r"^V2X_VANETZA_ROOT:[^=]+=(.*)$",
                cache.read_text(errors="replace"),
                re.MULTILINE,
            )
            if match:
                return Path(match.group(1).strip()).expanduser().resolve()

    return (Path.home() / "opt" / "vanetza-cpm-gcc11").resolve()


class TestSsemSpatemConsistency(unittest.TestCase):
    def test_ssem_spatem_map_consistency_contract(self):
        root = repository_root(Path(__file__))
        vanetza = vanetza_root(root)
        compiler = shutil.which("g++-11") or shutil.which("g++")
        self.assertIsNotNone(compiler, "g++-11/g++ não encontrado")

        base = root / "scratch/vanetza_integration"

        sources = [
            root / "scratch/test/Green/SSEM/"
                   "test_ssem_spatem_consistency.cc",
            base / "ssem/consistency/ssem_spatem_consistency.cc",
            base / "context/its_time/its_time_converter.cc",
            base / "context/its_time/its_start_time_parser.cc",
        ]

        missing = [str(path) for path in sources if not path.is_file()]
        self.assertFalse(missing, "Fontes em falta:\n" + "\n".join(missing))

        with tempfile.TemporaryDirectory(prefix="ssem-spatem-consistency-") as temp:
            binary = Path(temp) / "test_ssem_spatem_consistency"

            command = [
                compiler,
                "-std=c++23",
                "-Wall",
                "-Wextra",
                "-Wpedantic",
                "-Werror",
                f"-I{root / 'scratch'}",
                f"-I{vanetza / 'include'}",
                f"-I{vanetza / 'include' / 'vanetza'}",
            ]
            command.extend(str(source) for source in sources)
            command.extend([
                f"-L{vanetza / 'lib'}",
                f"-Wl,-rpath,{vanetza / 'lib'}",
                "-lvanetza_common",
                "-o",
                str(binary),
            ])

            build = subprocess.run(
                command,
                cwd=root,
                capture_output=True,
                text=True,
                timeout=180,
            )

            if build.returncode != 0:
                self.fail(
                    "SSEM_SPATEM_CONSISTENCY_BUILD=FAIL\n"
                    f"STDOUT:\n{build.stdout}\n"
                    f"STDERR:\n{build.stderr}"
                )

            print("SSEM_SPATEM_CONSISTENCY_BUILD=PASS", flush=True)

            run = subprocess.run(
                [str(binary)],
                cwd=root,
                capture_output=True,
                text=True,
                timeout=30,
            )

            output = run.stdout + run.stderr
            print(output, end="")
            self.assertEqual(run.returncode, 0, output)
            self.assertIn("SSEM_SPATEM_CONSISTENCY=PASS", output)


if __name__ == "__main__":
    unittest.main(verbosity=2)
