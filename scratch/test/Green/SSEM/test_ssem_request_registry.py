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


class TestSsemRequestRegistry(unittest.TestCase):
    def test_request_registry_correlation_and_lifecycle_contract(self):
        root = repository_root(Path(__file__))
        compiler = shutil.which("g++-11") or shutil.which("g++")
        self.assertIsNotNone(compiler, "g++-11/g++ não encontrado")

        base = root / "scratch/vanetza_integration"

        sources = [
            root / "scratch/test/Green/SSEM/test_ssem_request_registry.cc",
            base / "ssem/registry/ssem_request_registry.cc",
            base / "ssem/adapter/ssem_srem_adapter.cc",
            base / "srem/security/srem_ssp_validator.cc",
        ]

        missing = [str(path) for path in sources if not path.is_file()]
        self.assertFalse(missing, "Fontes em falta:\n" + "\n".join(missing))

        cmake = (root / "scratch/CMakeLists.txt").read_text()
        self.assertIn(
            "ssem/registry/ssem_request_registry.cc",
            cmake,
        )
        self.assertIn(
            "ssem/adapter/ssem_srem_adapter.cc",
            cmake,
        )

        with tempfile.TemporaryDirectory(prefix="ssem-registry-") as temp:
            binary = Path(temp) / "test_ssem_request_registry"

            command = [
                compiler,
                "-std=c++23",
                "-Wall",
                "-Wextra",
                "-Wpedantic",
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
                    "SSEM_REQUEST_REGISTRY_BUILD=FAIL\n"
                    f"COMMAND={' '.join(command)}\n"
                    f"STDOUT:\n{build.stdout}\n"
                    f"STDERR:\n{build.stderr}"
                )

            print("SSEM_REQUEST_REGISTRY_BUILD=PASS", flush=True)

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
            self.assertIn("SSEM_REQUEST_REGISTRY=PASS", output)


if __name__ == "__main__":
    unittest.main(verbosity=2)
