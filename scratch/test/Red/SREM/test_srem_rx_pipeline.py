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


class TestSremRxPipeline(unittest.TestCase):
    def test_rx_security_payload_and_metadata_contract(self):
        root = repository_root(Path(__file__))
        vanetza = vanetza_root(root)
        compiler = shutil.which("g++-11") or shutil.which("g++")
        self.assertIsNotNone(compiler, "g++-11/g++ não encontrado")

        base = root / "scratch/vanetza_integration"

        sources = [
            root / "scratch/test/Red/SREM/test_srem_rx_pipeline.cc",
            base / "srem/rx/srem_rx_pipeline.cc",
            base / "context/its_time/its_time_converter.cc",
            base / "context/its_time/its_start_time_parser.cc",
            base / "srem/security/srem_ssp_validator.cc",
            base / "srem/replay/srem_replay_protection.cc",
            base / "srem/lifecycle/srem_request_manager.cc",
            base / "wrappers/vanetza/srem/vanetza_srem_codec.cc",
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

        with tempfile.TemporaryDirectory(prefix="srem-rx-") as temp:
            binary = Path(temp) / "test_srem_rx_pipeline"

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
                timeout=180,
            )

            if build.returncode != 0:
                self.fail(
                    "SREM_RX_PIPELINE_BUILD=FAIL\n"
                    f"COMMAND={' '.join(command)}\n"
                    f"STDOUT:\n{build.stdout}\n"
                    f"STDERR:\n{build.stderr}"
                )

            print("SREM_RX_PIPELINE_BUILD=PASS")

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
            self.assertIn("SREM_RX_PIPELINE=PASS", output)


if __name__ == "__main__":
    unittest.main(verbosity=2)
