import subprocess
import tempfile
import unittest
from pathlib import Path


def find_repository_root(start):
    for candidate in (start.resolve(), *start.resolve().parents):
        if (
            (candidate / "ns3").is_file()
            and (candidate / "scratch" / "CMakeLists.txt").is_file()
        ):
            return candidate
    raise RuntimeError("Raiz do ns-3 nao encontrada.")


def read_cache_value(path, key):
    prefix = key + ":"
    for line in path.read_text().splitlines():
        if line.startswith(prefix) and "=" in line:
            return line.split("=", 1)[1].strip()
    raise RuntimeError(f"Variavel {key} nao encontrada")


class TestSumoTrafficLightBatchAccumulator(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.root = find_repository_root(Path(__file__))
        cls.tempdir = tempfile.TemporaryDirectory(
            prefix="spatem-tls-batch-"
        )
        cls.binary = Path(cls.tempdir.name) / "test_tls_batch"

        cache = cls.root / "cmake-cache" / "CMakeCache.txt"
        compiler = Path(read_cache_value(cache, "CMAKE_CXX_COMPILER"))

        integration = cls.root / "scratch/vanetza_integration"
        test_source = (
            cls.root / "scratch/test/Red/SPATEM/"
            "test_sumo_traffic_light_batch_accumulator.cc"
        )
        parser_source = (
            integration / "sumo_adapter/sumo_traffic_light_parser.cc"
        )
        accumulator_source = (
            integration / "sumo_adapter/"
            "sumo_traffic_light_batch_accumulator.cc"
        )

        required = [
            compiler,
            test_source,
            parser_source,
            accumulator_source,
        ]
        missing = [str(path) for path in required if not path.is_file()]
        if missing:
            raise RuntimeError(
                "TLS_BATCH_RED_MISSING_INPUTS:\n" + "\n".join(missing)
            )

        command = [
            str(compiler),
            "-std=c++23",
            "-O0",
            "-g",
            f"-I{cls.root / 'scratch'}",
            f"-I{integration}",
            str(test_source),
            str(parser_source),
            str(accumulator_source),
            "-o",
            str(cls.binary),
        ]

        result = subprocess.run(
            command,
            cwd=cls.root,
            capture_output=True,
            text=True,
            check=False,
            timeout=120,
        )
        if result.returncode != 0:
            raise RuntimeError(
                "TLS_BATCH_RED_COMPILE_FAILURE\n"
                f"STDOUT:\n{result.stdout}\n"
                f"STDERR:\n{result.stderr}"
            )

    @classmethod
    def tearDownClass(cls):
        cls.tempdir.cleanup()

    def test_batch_accumulator_contract(self):
        result = subprocess.run(
            [str(self.binary)],
            cwd=self.root,
            capture_output=True,
            text=True,
            check=False,
            timeout=20,
        )
        self.assertEqual(
            result.returncode,
            0,
            msg=f"STDOUT:\n{result.stdout}\nSTDERR:\n{result.stderr}",
        )
        self.assertIn("SPATEM_TLS_BATCH_TESTS=PASS", result.stdout)
        self.assertIn("SPATEM_TLS_BATCH_FAILED=0", result.stdout)
        print(result.stdout, end="")


if __name__ == "__main__":
    unittest.main(verbosity=2)
