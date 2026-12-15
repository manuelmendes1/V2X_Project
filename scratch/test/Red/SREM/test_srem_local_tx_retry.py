#!/usr/bin/env python3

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

    raise RuntimeError("Raiz do repositório ns-3 não encontrada")


class TestSremLocalTxRetry(unittest.TestCase):

    def test_local_tx_retry_contract(self):
        root = repository_root(Path(__file__))

        compiler = shutil.which("g++-11") or shutil.which("g++")
        self.assertIsNotNone(compiler, "g++-11/g++ não encontrado")

        sources = [
            root / "scratch/test/Red/SREM/test_srem_local_tx_retry.cc",
            root / "scratch/vanetza_integration/srem/runtime/srem_runtime.cc",
            root / "scratch/vanetza_integration/srem/lifecycle/srem_request_manager.cc",
            root / "scratch/vanetza_integration/context/packet/packet_id_manager.cc",
            root / "scratch/vanetza_integration/context/packet/packet_context.cc",
            root / "scratch/vanetza_integration/context/packet/packet_payload.cc",
            root / "scratch/vanetza_integration/context/packet/packet_types.cc",
            root / "scratch/vanetza_integration/context/tx_bridge/tx_completion.cc",
        ]

        missing = [str(path) for path in sources if not path.is_file()]
        self.assertFalse(missing, "Fontes ausentes:\n" + "\n".join(missing))

        with tempfile.TemporaryDirectory(
            prefix="srem-local-tx-retry-"
        ) as temp:
            binary = Path(temp) / "test_srem_local_tx_retry"

            include_dirs = [
                root / "scratch",
                root / "build" / "include",
                root / "cmake-cache" / "include",
            ]

            library_dirs = [
                root / "build" / "lib",
                root / "cmake-cache" / "lib",
            ]

            command = [
                compiler,
                "-std=c++23",
                "-Wall",
                "-Wextra",
                "-Wpedantic",
                "-Werror",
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
                "-o",
                str(binary),
            ])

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
                    "SREM_LOCAL_TX_RETRY_BUILD=FAIL\n"
                    f"STDOUT:\n{build.stdout}\n"
                    f"STDERR:\n{build.stderr}"
                ),
            )

            print("SREM_LOCAL_TX_RETRY_BUILD=PASS")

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
                msg=f"Contrato de retry local não satisfeito:\n{output}",
            )
            self.assertIn("SREM_LOCAL_TX_RETRY=PASS", output)


if __name__ == "__main__":
    unittest.main(verbosity=2)
