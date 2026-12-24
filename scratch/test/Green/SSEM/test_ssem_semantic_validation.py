import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile
import unittest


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


class TestSsemSemanticValidation(unittest.TestCase):
    def test_semantics_ssp_freshness_and_rx_pipeline_contract(self):
        root = repository_root(Path(__file__))
        vanetza = vanetza_root(root)
        compiler = shutil.which("g++-11") or shutil.which("g++")
        self.assertIsNotNone(compiler, "g++-11/g++ não encontrado")

        base = root / "scratch/vanetza_integration"

        sources = [
            root / "scratch/test/Green/SSEM/"
                   "test_ssem_semantic_validation.cc",
            base / "ssem/rx/ssem_rx_pipeline.cc",
            base / "context/its_time/its_time_converter.cc",
            base / "context/its_time/its_start_time_parser.cc",
            base / "ssem/security/ssem_ssp_validator.cc",
            base / "ssem/replay/ssem_replay_protection.cc",
            base / "wrappers/vanetza/ssem/vanetza_ssem_codec.cc",
            base / "context/packet/packet_context.cc",
            base / "context/packet/packet_payload.cc",
            base / "context/packet/packet_types.cc",
            base / "core/v2x_log.cc",
        ]

        missing = [str(path) for path in sources if not path.is_file()]
        self.assertFalse(missing, "Fontes em falta:\n" + "\n".join(missing))

        include_dirs = [
            root / "scratch",
            root / "build" / "include",
            root / "cmake-cache" / "include",
            vanetza / "include",
            vanetza / "include" / "vanetza",
            vanetza / "include" / "vanetza" / "asn1",
            vanetza / "include" / "vanetza" / "asn1" / "support",
        ]

        library_dirs = [
            root / "build" / "lib",
            root / "cmake-cache" / "lib",
            vanetza / "lib",
        ]

        with tempfile.TemporaryDirectory(prefix="ssem-semantic-") as temp:
            binary = Path(temp) / "test_ssem_semantic_validation"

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

            command.extend([
                "-lns3.47-network-default",
                "-lns3.47-core-default",
                "-Wl,--start-group",
            ])

            for directory in library_dirs:
                if directory.is_dir():
                    command.extend([
                        f"-L{directory}",
                        f"-Wl,-rpath,{directory}",
                    ])

            command.extend([
                "-lvanetza_asn1_its",
                "-lvanetza_asn1_its_r2",
                "-lvanetza_asn1",
                "-lvanetza_asn1_support",
                "-lvanetza_common",
                "-Wl,--end-group",
                "-o",
                str(binary),
            ])

            build = subprocess.run(
                command,
                cwd=root,
                capture_output=True,
                text=True,
                timeout=240,
            )

            if build.returncode != 0:
                self.fail(
                    "SSEM_SEMANTIC_VALIDATION_BUILD=FAIL\n"
                    f"COMMAND={' '.join(command)}\n"
                    f"STDOUT:\n{build.stdout}\n"
                    f"STDERR:\n{build.stderr}"
                )

            print("SSEM_SEMANTIC_VALIDATION_BUILD=PASS", flush=True)

            env = os.environ.copy()
            env["LD_LIBRARY_PATH"] = (
                ":".join(str(path) for path in library_dirs if path.is_dir())
                + ":"
                + env.get("LD_LIBRARY_PATH", "")
            )

            run = subprocess.run(
                [str(binary)],
                cwd=root,
                capture_output=True,
                text=True,
                env=env,
                timeout=30,
            )

            output = run.stdout + run.stderr
            print(output, end="")
            self.assertEqual(run.returncode, 0, output)
            self.assertIn("SSEM_SEMANTIC_VALIDATION=PASS", output)


if __name__ == "__main__":
    unittest.main(verbosity=2)
