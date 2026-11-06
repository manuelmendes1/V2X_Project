import os
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path


def repository_root(start):
    for candidate in (start.resolve(), *start.resolve().parents):
        if (
            (candidate / ".git").exists()
            and (candidate / "scratch" / "CMakeLists.txt").is_file()
        ):
            return candidate
    raise RuntimeError("Raiz do repositorio ns-3 não encontrada.")


class TestItsStartTimeParser(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.root = repository_root(Path(__file__))
        compiler = shutil.which("g++") or shutil.which("g++-11")

        if not compiler:
            raise RuntimeError("Compilador g++ não encontrado.")

        cls.tempdir = tempfile.TemporaryDirectory(
            prefix="its-start-time-parser-"
        )
        cls.binary = Path(cls.tempdir.name) / "test_its_start_time_parser"

        test_source = (
            cls.root / "scratch/test/Red/Context/"
            "test_its_start_time_parser.cc"
        )
        implementation = (
            cls.root / "scratch/vanetza_integration/context/its_time/"
            "its_start_time_parser.cc"
        )

        command = [
            compiler,
            "-std=c++17",
            "-Wall",
            "-Wextra",
            "-Wpedantic",
            "-Werror",
            f"-I{cls.root / 'scratch'}",
            "-I/usr/local/include",
            str(test_source),
            str(implementation),
            "-L/usr/local/lib",
            "-Wl,-rpath,/usr/local/lib",
            "-lvanetza_common",
            "-o",
            str(cls.binary),
        ]

        result = subprocess.run(
            command,
            cwd=cls.root,
            capture_output=True,
            text=True,
            check=False,
            timeout=60,
        )

        if result.returncode != 0:
            raise RuntimeError(
                "ITS_START_TIME_PARSER_BUILD=FAIL\n"
                f"Comando: {' '.join(command)}\n"
                f"STDOUT:\n{result.stdout}\n"
                f"STDERR:\n{result.stderr}"
            )

        print("ITS_START_TIME_PARSER_BUILD=PASS")

    @classmethod
    def tearDownClass(cls):
        cls.tempdir.cleanup()

    def test_parser_is_independent_of_process_timezone(self):
        for timezone in (
            "UTC",
            "Europe/Lisbon",
            "America/New_York",
        ):
            with self.subTest(timezone=timezone):
                env = os.environ.copy()
                env["TZ"] = timezone
                env["LD_LIBRARY_PATH"] = (
                    "/usr/local/lib:"
                    + env.get("LD_LIBRARY_PATH", "")
                )

                result = subprocess.run(
                    [str(self.binary)],
                    capture_output=True,
                    text=True,
                    env=env,
                    check=False,
                    timeout=20,
                )

                output = result.stdout + result.stderr
                print(f"TIMEZONE={timezone}")
                print(output, end="")

                self.assertEqual(result.returncode, 0, msg=output)
                self.assertIn(
                    "ITS_START_TIME_PARSER_CONTRACT=PASS",
                    output,
                )


if __name__ == "__main__":
    unittest.main(verbosity=2)
