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


class TestSremReplayProtection(unittest.TestCase):
    def test_multi_request_atomic_replay_contract(self):
        root = repository_root(Path(__file__))
        compiler = shutil.which("g++-11") or shutil.which("g++")
        self.assertIsNotNone(compiler, "g++-11/g++ não encontrado")

        sources = [
            root / "scratch/test/Red/SREM/test_srem_replay_protection.cc",
            root / "scratch/vanetza_integration/srem/replay/"
                 "srem_replay_protection.cc",
        ]

        missing = [str(path) for path in sources if not path.is_file()]
        self.assertFalse(missing, "Fontes em falta:\n" + "\n".join(missing))

        include_dirs = [
            root / "scratch",
            root / "build/include",
            root / "cmake-cache/include",
        ]

        with tempfile.TemporaryDirectory(prefix="srem-replay-") as temp:
            binary = Path(temp) / "test_srem_replay_protection"

            command = [
                compiler,
                "-std=c++23",
                "-Wall",
                "-Wextra",
                "-Wpedantic",
                "-pthread",
            ]

            for directory in include_dirs:
                if directory.is_dir():
                    command.append(f"-I{directory}")

            command.extend(str(source) for source in sources)
            command.extend(["-o", str(binary)])

            build = subprocess.run(
                command,
                cwd=root,
                capture_output=True,
                text=True,
                timeout=120,
            )

            if build.returncode != 0:
                self.fail(
                    "SREM_REPLAY_BUILD=FAIL\n"
                    f"COMMAND={' '.join(command)}\n"
                    f"STDOUT:\n{build.stdout}\n"
                    f"STDERR:\n{build.stderr}"
                )

            print("SREM_REPLAY_BUILD=PASS", flush=True)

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
            self.assertIn("SREM_REPLAY=PASS", output)


if __name__ == "__main__":
    unittest.main(verbosity=2)
