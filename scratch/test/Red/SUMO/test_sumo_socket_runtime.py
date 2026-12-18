#!/usr/bin/env python3

"""Runtime tests for the production SumoSocket UDP implementation."""

import shlex
import subprocess
import tempfile
import unittest

from pathlib import Path


def repository_root(start: Path) -> Path:
    for candidate in (start.resolve(), *start.resolve().parents):
        if (
            (candidate / "scratch" / "test" / "run_tests.py").is_file()
            and (candidate / "scratch" / "vanetza_integration").is_dir()
            and (candidate / "cmake-cache").is_dir()
        ):
            return candidate

    raise RuntimeError("ns-3 repository root not found")


def production_compile_arguments(root: Path):
    result = subprocess.run(
        [
            "ninja",
            "-C",
            str(root / "cmake-cache"),
            "-t",
            "commands",
        ],
        cwd=root,
        capture_output=True,
        text=True,
        timeout=30,
        check=False,
    )

    if result.returncode != 0:
        raise RuntimeError(
            "NINJA_COMMAND_DISCOVERY_FAILED\n"
            f"STDOUT:\n{result.stdout}\n"
            f"STDERR:\n{result.stderr}"
        )

    compile_line = None

    for line in result.stdout.splitlines():
        if (
            "sumo_socket.cc" in line
            and " -c " in f" {line} "
            and "sumo_socket.cc.o" in line
        ):
            compile_line = line
            break

    if compile_line is None:
        raise RuntimeError(
            "SUMO_SOCKET_COMPILE_COMMAND_NOT_FOUND_IN_NINJA"
        )

    tokens = shlex.split(compile_line)

    compiler_index = None

    for index, token in enumerate(tokens):
        if token.endswith("g++-11") or token.endswith("/g++"):
            compiler_index = index
            break

    if compiler_index is None:
        raise RuntimeError(
            "CXX_COMPILER_NOT_FOUND_IN_PRODUCTION_COMMAND"
        )

    compiler = tokens[compiler_index]

    # Reuse production include paths and preprocessor definitions.
    # Object/dependency output flags are deliberately excluded.
    arguments = []
    index = compiler_index + 1

    while index < len(tokens):
        token = tokens[index]

        if token == "-o":
            break

        if token in ("-I", "-isystem"):
            if index + 1 >= len(tokens):
                raise RuntimeError(
                    f"Missing argument after {token}"
                )

            arguments.extend((token, tokens[index + 1]))
            index += 2
            continue

        if token.startswith("-I") or token.startswith("-D"):
            arguments.append(token)

        index += 1

    return compiler, arguments


class TestSumoSocketRuntime(unittest.TestCase):
    def test_production_udp_socket_runtime_contract(self):
        root = repository_root(Path(__file__))

        production_source = (
            root
            / "scratch/vanetza_integration/sumo_adapter/sumo_socket.cc"
        )

        harness_source = (
            root
            / "scratch/test/Red/SUMO/test_sumo_socket_runtime.cc"
        )

        header = (
            root
            / "scratch/vanetza_integration/sumo_adapter/sumo_socket.h"
        )

        for path in (production_source, harness_source, header):
            self.assertTrue(
                path.is_file(),
                f"Required source file not found: {path}",
            )

        compiler, production_arguments = (
            production_compile_arguments(root)
        )

        with tempfile.TemporaryDirectory(
            prefix="sumo-socket-runtime-"
        ) as temporary:
            binary = Path(temporary) / "test_sumo_socket_runtime"

            command = [
                compiler,
                "-std=c++23",
                "-Wall",
                "-Wextra",
                "-Wpedantic",
                "-Werror",
                *production_arguments,
                str(harness_source),
                str(production_source),
                "-o",
                str(binary),
            ]

            build = subprocess.run(
                command,
                cwd=root,
                capture_output=True,
                text=True,
                timeout=60,
                check=False,
            )

            if build.returncode != 0:
                self.fail(
                    "SUMO_SOCKET_RUNTIME_BUILD=FAIL\n"
                    f"Command: {shlex.join(command)}\n"
                    f"STDOUT:\n{build.stdout}\n"
                    f"STDERR:\n{build.stderr}"
                )

            print("SUMO_SOCKET_RUNTIME_BUILD=PASS")

            run = subprocess.run(
                [str(binary)],
                cwd=root,
                capture_output=True,
                text=True,
                timeout=20,
                check=False,
            )

            output = run.stdout + run.stderr
            print(output, end="")

            self.assertEqual(
                run.returncode,
                0,
                "SUMO_SOCKET_RUNTIME_EXECUTION=FAIL\n" + output,
            )

            self.assertIn(
                "SUMO_SOCKET_RUNTIME=PASS",
                output,
            )


if __name__ == "__main__":
    unittest.main(verbosity=2)
