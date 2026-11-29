import json
import os
import shlex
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
    raise RuntimeError("Raiz do repositório ns-3 não encontrada")


def cache_value(cache_path, key):
    prefix = key + ":"
    for line in cache_path.read_text().splitlines():
        if line.startswith(prefix) and "=" in line:
            return line.split("=", 1)[1].strip()
    raise RuntimeError(f"Chave ausente no CMakeCache: {key}")


def production_compile_flags(entry, production_source):
    raw = entry.get("arguments")
    if raw is None:
        raw = shlex.split(entry["command"])

    compiler = raw[0]
    flags = []
    skip_next = False

    paired_options = {"-o", "-MF", "-MT", "-MQ"}
    standalone_options = {"-c", "-MD", "-MMD", "-MP"}

    production_source = production_source.resolve()

    for argument in raw[1:]:
        if skip_next:
            skip_next = False
            continue

        if argument in paired_options:
            skip_next = True
            continue

        if argument in standalone_options:
            continue

        try:
            if Path(argument).resolve() == production_source:
                continue
        except (OSError, ValueError):
            pass

        flags.append(argument)

    if skip_next:
        raise RuntimeError("Opção de compilação sem argumento")

    return compiler, flags


class TestDenmV3VerifyFailsClosedWithoutPki(unittest.TestCase):

    @classmethod
    def setUpClass(cls):
        cls.root = repository_root(Path(__file__))
        cache_path = cls.root / "cmake-cache/CMakeCache.txt"
        compile_db_path = cls.root / "cmake-cache/compile_commands.json"

        cls.vanetza_root = Path(
            cache_value(cache_path, "V2X_VANETZA_ROOT")
        ).resolve()

        geographiclib = Path(
            cache_value(cache_path, "V2X_GEOGRAPHICLIB_LIBRARY")
        ).resolve()

        cryptopp = Path(
            cache_value(cache_path, "V2X_CRYPTOPP_LIBRARY")
        ).resolve()

        production_source = (
            cls.root
            / "scratch/vanetza_integration/wrappers/vanetza/security/"
              "denm_v3_verify_service.cc"
        )

        rx_bridge_source = (
            cls.root
            / "scratch/vanetza_integration/context/rx_bridge/"
              "rx_bridge_context.cc"
        )

        path_validator_source = (
            cls.root
            / "scratch/vanetza_integration/wrappers/vanetza/security/"
              "v2x_pki_path_validator.cc"
        )
        crl_loader_source = (
            cls.root
            / "scratch/vanetza_integration/wrappers/vanetza/security/"
              "v2x_v3_crl_loader.cc"
        )
        crl_manager_source = (
            cls.root
            / "scratch/vanetza_integration/wrappers/vanetza/security/"
              "v2x_v3_crl_manager.cc"
        )
        crl_verifier_source = (
            cls.root
            / "scratch/vanetza_integration/wrappers/vanetza/security/"
              "v2x_v3_crl_verifier.cc"
        )

        certificate_id_source = (
            cls.root
            / "scratch/vanetza_integration/wrappers/vanetza/security/"
              "v2x_v3_certificate_id.cc"
        )

        test_source = (
            cls.root
            / "scratch/test/Red/Security/"
              "test_denm_v3_verify_fail_closed.cc"
        )

        for path in (
            production_source,
            rx_bridge_source,
            path_validator_source,
            crl_loader_source,
            crl_manager_source,
            crl_verifier_source,
            certificate_id_source,
            test_source,
            geographiclib,
            cryptopp,
        ):
            if not path.is_file():
                raise RuntimeError(f"Ficheiro/dependência inexistente: {path}")

        compile_db = json.loads(compile_db_path.read_text())

        matching_entries = [
            entry for entry in compile_db
            if Path(entry["file"]).resolve() == production_source.resolve()
        ]

        if len(matching_entries) != 1:
            raise RuntimeError(
                "Esperava exatamente uma entrada compile_commands para "
                f"{production_source}; encontrei {len(matching_entries)}"
            )

        compiler, flags = production_compile_flags(
            matching_entries[0],
            production_source,
        )

        compiler_path = shutil.which(compiler) or compiler
        if not Path(compiler_path).is_file():
            raise RuntimeError(f"Compilador não encontrado: {compiler}")

        libraries = sorted(
            (cls.vanetza_root / "lib").glob("libvanetza_*.a")
        )

        if not libraries:
            raise RuntimeError(
                f"Bibliotecas Vanetza não encontradas em "
                f"{cls.vanetza_root / 'lib'}"
            )

        core_candidates = sorted(
            (cls.root / "build/lib").glob("libns3*-core-default.so")
        )

        if len(core_candidates) != 1:
            raise RuntimeError(
                "Esperava exatamente uma biblioteca ns-3 core; encontrei "
                f"{len(core_candidates)}: {core_candidates}"
            )

        ns3_core = core_candidates[0]

        cls.tempdir = tempfile.TemporaryDirectory(
            prefix="denm-v3-fail-closed-"
        )
        cls.binary = Path(cls.tempdir.name) / "test_denm_v3_fail_closed"

        command = [
            compiler_path,
            *flags,
            str(test_source),
            str(production_source),
            str(rx_bridge_source),
            str(path_validator_source),
            str(crl_loader_source),
            str(crl_manager_source),
            str(crl_verifier_source),
            str(certificate_id_source),
            f"-L{cls.vanetza_root / 'lib'}",
            f"-Wl,-rpath,{cls.vanetza_root / 'lib'}",
            "-Wl,--start-group",
            *(str(library) for library in libraries),
            "-Wl,--end-group",
            str(geographiclib),
            str(cryptopp),
            "-lssl",
            "-lcrypto",
            str(ns3_core),
            f"-Wl,-rpath,{ns3_core.parent}",
            "-pthread",
            "-o",
            str(cls.binary),
        ]

        cls.env = os.environ.copy()

        runtime_paths = [
            str(cls.vanetza_root / "lib"),
            str(geographiclib.parent),
            str(cryptopp.parent),
            str(ns3_core.parent),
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
                "DENM_V3_FAIL_CLOSED_COMPILE=FAIL\n"
                f"Comando: {' '.join(command)}\n"
                f"STDOUT:\n{compiled.stdout}\n"
                f"STDERR:\n{compiled.stderr}"
            )

        print("DENM_V3_FAIL_CLOSED_COMPILE=PASS", flush=True)

    @classmethod
    def tearDownClass(cls):
        if hasattr(cls, "tempdir"):
            cls.tempdir.cleanup()

    def test_cam_and_denm_direct_calls_fail_closed_without_pki(self):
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
        self.assertIn("AID=36 ", output)
        self.assertIn("AID=37 ", output)
        self.assertIn("DENM_V3_VERIFY_NO_PKI=PASS", output)


if __name__ == "__main__":
    unittest.main(verbosity=2)
