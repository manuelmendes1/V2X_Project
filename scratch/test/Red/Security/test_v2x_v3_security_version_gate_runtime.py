import os
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path


def repository_root(start):
    for candidate in (start.resolve(), *start.resolve().parents):
        if (
            (candidate / "ns3").is_file()
            and (candidate / "scratch" / "CMakeLists.txt").is_file()
        ):
            return candidate
    raise RuntimeError("Não foi possível localizar a raiz do ns-3.")


def cmake_cache_value(cache_path, key):
    prefix = key + ":"
    for line in cache_path.read_text().splitlines():
        if line.startswith(prefix) and "=" in line:
            return line.split("=", 1)[1].strip()
    raise RuntimeError(f"Chave ausente no CMakeCache: {key}")


class TestV2xV3SecurityVersionGateRuntime(unittest.TestCase):

    @classmethod
    def setUpClass(cls):
        cls.root = repository_root(Path(__file__))
        cache = cls.root / "cmake-cache/CMakeCache.txt"

        if not cache.is_file():
            raise RuntimeError(f"CMakeCache inexistente: {cache}")

        compiler = cmake_cache_value(cache, "CMAKE_CXX_COMPILER")
        vanetza_root = Path(
            cmake_cache_value(cache, "V2X_VANETZA_ROOT")
        ).resolve()
        geographiclib = Path(
            cmake_cache_value(cache, "V2X_GEOGRAPHICLIB_LIBRARY")
        ).resolve()
        cryptopp = Path(
            cmake_cache_value(cache, "V2X_CRYPTOPP_LIBRARY")
        ).resolve()

        compiler_path = shutil.which(compiler) or compiler
        if not Path(compiler_path).is_file():
            raise RuntimeError(f"Compilador não encontrado: {compiler}")

        libraries = sorted((vanetza_root / "lib").glob("libvanetza_*.a"))
        if not libraries:
            raise RuntimeError(
                f"Não foram encontradas bibliotecas em {vanetza_root / 'lib'}"
            )

        for dependency in (geographiclib, cryptopp):
            if not dependency.is_file():
                raise RuntimeError(
                    f"Dependência indicada no CMakeCache não existe: {dependency}"
                )

        test_source = (
            cls.root / "scratch/test/Red/Security/"
            "test_v2x_v3_security_version_gate.cc"
        )
        if not test_source.is_file():
            raise RuntimeError(f"Fonte C++ inexistente: {test_source}")

        cls.tempdir = tempfile.TemporaryDirectory(
            prefix="v2x-v3-security-version-gate-"
        )
        cls.binary = Path(cls.tempdir.name) / "test_v2x_v3_security_version_gate"

        command = [
            compiler_path,
            "-std=c++23",
            "-O0",
            "-g",
            f"-I{cls.root / 'scratch'}",
            f"-I{cls.root / 'scratch/vanetza_integration'}",
            f"-I{vanetza_root / 'include'}",
            f"-I{vanetza_root / 'include/vanetza'}",
            f"-I{vanetza_root / 'include/vanetza/asn1'}",
            f"-I{vanetza_root / 'include/vanetza/asn1/support'}",
            str(test_source),
            f"-L{vanetza_root / 'lib'}",
            f"-Wl,-rpath,{vanetza_root / 'lib'}",
            "-Wl,--start-group",
            *(str(library) for library in libraries),
            "-Wl,--end-group",
            str(geographiclib),
            str(cryptopp),
            "-lssl",
            "-lcrypto",
            "-pthread",
            "-o",
            str(cls.binary),
        ]

        cls.env = os.environ.copy()
        runtime_paths = [
            str(vanetza_root / "lib"),
            str(geographiclib.parent),
            str(cryptopp.parent),
            "/usr/local/lib",
        ]
        previous = cls.env.get("LD_LIBRARY_PATH", "")
        if previous:
            runtime_paths.append(previous)
        cls.env["LD_LIBRARY_PATH"] = ":".join(runtime_paths)

        compiled = subprocess.run(
            command,
            cwd=cls.root,
            env=cls.env,
            capture_output=True,
            text=True,
            check=False,
        )

        if compiled.returncode != 0:
            raise RuntimeError(
                "V2X_V3_VERSION_GATE_COMPILE=FAIL\n"
                f"Comando: {' '.join(command)}\n"
                f"STDOUT:\n{compiled.stdout}\n"
                f"STDERR:\n{compiled.stderr}"
            )

        print("V2X_V3_VERSION_GATE_COMPILE=PASS", flush=True)

    @classmethod
    def tearDownClass(cls):
        if hasattr(cls, "tempdir"):
            cls.tempdir.cleanup()

    def test_real_v2_and_v3_envelopes_with_same_aids(self):
        result = subprocess.run(
            [str(self.binary)],
            cwd=self.root,
            env=self.env,
            capture_output=True,
            text=True,
            check=False,
        )

        output = result.stdout + result.stderr
        print(output, end="", flush=True)

        self.assertEqual(result.returncode, 0, msg=output)

        for aid in (36, 37, 137, 639):
            self.assertIn(
                f"AID={aid} ",
                output,
                msg=f"Não foi testado o AID {aid}.\n{output}",
            )

        self.assertIn("V2_GATE=REJECT", output)
        self.assertIn("V3_GATE=PASS", output)
        self.assertIn("V2X_V3_SECURITY_VERSION_GATE=PASS", output)


if __name__ == "__main__":
    unittest.main(verbosity=2)
