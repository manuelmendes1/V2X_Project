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

    raise RuntimeError("Raiz do repositório ns-3 não encontrada")


def vanetza_root(root: Path) -> Path:
    configured = os.environ.get("V2X_VANETZA_ROOT")
    if configured:
        return Path(configured).expanduser().resolve()

    cache_files = [
        root / "cmake-cache" / "CMakeCache.txt",
        root / "build" / "CMakeCache.txt",
        root / "CMakeCache.txt",
    ]

    for cache in cache_files:
        if not cache.is_file():
            continue

        content = cache.read_text(errors="replace")
        match = re.search(
            r"^V2X_VANETZA_ROOT:[^=]+=(.*)$",
            content,
            re.MULTILINE,
        )
        if match:
            return Path(match.group(1).strip()).expanduser().resolve()

    return (
        Path.home() / "opt" / "vanetza-cpm-gcc11"
    ).resolve()


class TestSremService(unittest.TestCase):
    def test_service_tx_contract(self):
        root = repository_root(Path(__file__))
        compiler = shutil.which("g++-11") or shutil.which("g++")
        self.assertIsNotNone(compiler, "g++-11/g++ não encontrado")

        vanetza = vanetza_root(root)
        self.assertTrue(
            (vanetza / "include" / "vanetza" / "asn1" / "srem.hpp").is_file(),
            f"Header SREM não encontrado em {vanetza}",
        )
        self.assertTrue(
            (vanetza / "lib" / "libvanetza_asn1_its_r2.a").is_file()
            or (vanetza / "lib" / "libvanetza_asn1_its_r2.so").is_file(),
            f"Biblioteca ITS R2 não encontrada em {vanetza / 'lib'}",
        )

        sources = [
            root / "scratch/test/Red/SREM/test_srem_tx_service.cc",
            root / "scratch/vanetza_integration/srem/service/srem_service.cc",
            root / "scratch/vanetza_integration/wrappers/vanetza/srem/vanetza_srem_codec.cc",
            root / "scratch/vanetza_integration/context/packet/packet_context.cc",
            root / "scratch/vanetza_integration/context/packet/packet_payload.cc",
            root / "scratch/vanetza_integration/context/packet/packet_types.cc",
            root / "scratch/vanetza_integration/context/tx_bridge/tx_bridge_context.cc",
            root / "scratch/vanetza_integration/context/tx_bridge/tx_completion.cc",
            root / "scratch/vanetza_integration/core/v2x_log.cc",
        ]

        missing = [str(source) for source in sources if not source.is_file()]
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

        with tempfile.TemporaryDirectory(
            prefix="srem-service-"
        ) as temp:
            binary = Path(temp) / "test_srem_tx_service"

            command = [
                compiler,
                "-std=c++23",
                "-Wall",
                "-Wextra",
                "-Wpedantic",
                "-pthread",
            ]

            for include_dir in include_dirs:
                if include_dir.is_dir():
                    command.append(f"-I{include_dir}")

            command.extend(str(source) for source in sources)

            for library_dir in library_dirs:
                if library_dir.is_dir():
                    command.extend([
                        f"-L{library_dir}",
                        f"-Wl,-rpath,{library_dir}",
                    ])

            command.extend([
                "-lns3.47-network-default",
                "-lns3.47-core-default",
                "-Wl,--start-group",
                "-lvanetza_asn1_its",
                "-lvanetza_asn1_its_r2",
                "-lvanetza_asn1",
                "-lvanetza_asn1_support",
                "-Wl,--end-group",
                "-o",
                str(binary),
            ])

            build = subprocess.run(
                command,
                cwd=root,
                capture_output=True,
                text=True,
                timeout=90,
            )

            if build.returncode != 0:
                self.fail(
                    "SREM_SERVICE_BUILD=FAIL\n"
                    f"Comando: {' '.join(command)}\n"
                    f"STDOUT:\n{build.stdout}\n"
                    f"STDERR:\n{build.stderr}"
                )

            print("SREM_SERVICE_BUILD=PASS")

            run = subprocess.run(
                [str(binary)],
                cwd=root,
                capture_output=True,
                text=True,
                timeout=30,
            )

            output = run.stdout + run.stderr
            print(output, end="")

            self.assertEqual(
                run.returncode,
                0,
                f"SREM service falhou, RC={run.returncode}",
            )
            self.assertIn("SREM_SERVICE=PASS", output)


if __name__ == "__main__":
    unittest.main(verbosity=2)
