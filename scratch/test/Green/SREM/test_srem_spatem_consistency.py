#!/usr/bin/env python3

import re
import shutil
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

    raise RuntimeError("Não foi possível localizar a raiz do ns-3.")


class TestSremSpatemConsistency(unittest.TestCase):
    def test_srem_spatem_consistency_behavior(self):
        root = find_repository_root(Path(__file__))
        cache = root / "cmake-cache/CMakeCache.txt"

        self.assertTrue(cache.is_file(), "CMakeCache não encontrado.")

        cache_text = cache.read_text()
        match = re.search(
            r"^V2X_VANETZA_ROOT:PATH=(.+)$",
            cache_text,
            re.MULTILINE,
        )
        self.assertIsNotNone(match, "V2X_VANETZA_ROOT não encontrado.")

        vanetza = Path(match.group(1))
        source = (
            root / "scratch/test/Green/SREM/"
            "test_srem_spatem_consistency.cc"
        )

        objects = [
            root / "cmake-cache/scratch/CMakeFiles/vanetza_srem_obj.dir/"
            "vanetza_integration/srem/consistency/"
            "srem_spatem_consistency.cc.o",

            root / "cmake-cache/scratch/CMakeFiles/vanetza_cam_encoder_obj.dir/"
            "vanetza_integration/context/its_time/"
            "its_time_converter.cc.o",

            root / "cmake-cache/scratch/CMakeFiles/vanetza_cam_encoder_obj.dir/"
            "vanetza_integration/context/its_time/"
            "its_start_time_parser.cc.o",
        ]

        missing = [str(path) for path in objects if not path.is_file()]
        self.assertFalse(
            missing,
            "Objetos de produção em falta:\n" + "\n".join(missing),
        )

        compiler = shutil.which("g++-11")
        self.assertIsNotNone(compiler, "Não foi encontrado g++-11.")

        with tempfile.TemporaryDirectory(
            prefix="srem-spatem-consistency-"
        ) as temp:
            binary = Path(temp) / "test_srem_spatem_consistency"

            command = [
                compiler,
                "-std=c++23",
                "-Wall",
                "-Wextra",
                "-Wpedantic",
                "-Werror",
                f"-I{root / 'scratch'}",
                f"-I{root / 'scratch/vanetza_integration'}",
                f"-I{vanetza / 'include'}",
                f"-I{vanetza / 'include/vanetza'}",
                f"-I{vanetza / 'include/vanetza/asn1'}",
                f"-I{vanetza / 'include/vanetza/asn1/support'}",
                str(source),
                *[str(path) for path in objects],
                f"-L{vanetza / 'lib'}",
                f"-Wl,-rpath,{vanetza / 'lib'}",
                "-Wl,--start-group",
                "-lvanetza_access",
                "-lvanetza_asn1",
                "-lvanetza_asn1_its",
                "-lvanetza_asn1_its_r2",
                "-lvanetza_asn1_security",
                "-lvanetza_asn1_support",
                "-lvanetza_btp",
                "-lvanetza_common",
                "-lvanetza_dcc",
                "-lvanetza_facilities",
                "-lvanetza_geonet",
                "-lvanetza_geodesy",
                "-lvanetza_gnss",
                "-lvanetza_net",
                "-lvanetza_security",
                "-lvanetza_asn1_security_r2",
                "-Wl,--end-group",
                "-o",
                str(binary),
            ]

            build = subprocess.run(
                command,
                cwd=root,
                capture_output=True,
                text=True,
                check=False,
            )

            self.assertEqual(
                build.returncode,
                0,
                msg=(
                    "Compilação/ligação do teste com objetos de produção falhou.\n"
                    f"STDOUT:\n{build.stdout}\n"
                    f"STDERR:\n{build.stderr}"
                ),
            )

            result = subprocess.run(
                [str(binary)],
                cwd=root,
                capture_output=True,
                text=True,
                check=False,
            )

            output = result.stdout + result.stderr
            print(output, end="")

            self.assertEqual(
                result.returncode,
                0,
                msg=f"Consistência SREM/SPATEM falhou:\n{output}",
            )
            self.assertIn("SREM_SPATEM_CONSISTENCY=PASS", output)


if __name__ == "__main__":
    unittest.main(verbosity=2)
