import json
import os
import shlex
import shutil
import stat
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path


ROOT = Path("/home/mmendes/final/ns-3.47").resolve()
SPATEM_RUN = (
    ROOT.parent
    / "v2x-pki-lab/pki/domains/rsu-spatem-v3/issuance/runs/"
    "spatem-rsu-20261124T165937Z-71117-e22d5253/ns3-runtime"
).resolve()


def cache_value(cache_path, key):
    prefix = key + ":"

    for line in cache_path.read_text().splitlines():
        if line.startswith(prefix) and "=" in line:
            return line.split("=", 1)[1].strip()

    raise RuntimeError(f"Chave ausente no CMakeCache: {key}")


def compile_flags(entry, production_source):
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


class TestSpatemV3SignVerifyRuntime(unittest.TestCase):

    @classmethod
    def setUpClass(cls):
        if not ROOT.is_dir():
            raise RuntimeError(f"Checkout ns-3 não encontrado: {ROOT}")

        cache_path = ROOT / "cmake-cache/CMakeCache.txt"
        compile_db_path = ROOT / "cmake-cache/compile_commands.json"

        cls.vanetza_root = Path(
            cache_value(cache_path, "V2X_VANETZA_ROOT")
        ).resolve()

        geographiclib = Path(
            cache_value(cache_path, "V2X_GEOGRAPHICLIB_LIBRARY")
        ).resolve()

        cryptopp = Path(
            cache_value(cache_path, "V2X_CRYPTOPP_LIBRARY")
        ).resolve()

        source_root = ROOT / "scratch/vanetza_integration"
        security_root = (
            source_root / "wrappers/vanetza/security"
        )

        production_sources = [
            security_root / "spatem_v3_sign_service.cc",
            security_root / "spatem_v3_verify_service.cc",
            security_root / "v2x_v3_certificate_id.cc",
            source_root / "context/its_station_identity/v2x_v3_identity_registry.cc",
            security_root / "v2x_v3_verify_service.cc",
            security_root / "denm_v3_verify_service.cc",
            security_root / "cpm_v3_verify_service.cc",
            security_root / "v2x_v3_crl_loader.cc",
            security_root / "v2x_v3_crl_manager.cc",
            security_root / "v2x_v3_crl_verifier.cc",
            security_root / "v2x_pki_path_validator.cc",
            source_root / "context/rx_bridge/rx_bridge_context.cc",
            source_root / "context/its_time/its_start_time_parser.cc",
        ]

        test_source = (
            ROOT
            / "scratch/test/Red/Security/"
            "test_spatem_v3_sign_verify_runtime.cc"
        )

        required_files = [
            *production_sources,
            test_source,
            geographiclib,
            cryptopp,
            SPATEM_RUN / "spatem-root.cert",
            SPATEM_RUN / "spatem-aa.cert",
            SPATEM_RUN / "spatem-rsu-ticket-000.cert",
            SPATEM_RUN / "spatem-rsu-ticket-000.pem",
        ]

        for path in required_files:
            if not path.is_file():
                raise RuntimeError(f"Ficheiro/dependência inexistente: {path}")

        key_mode = stat.S_IMODE(
            (SPATEM_RUN / "spatem-rsu-ticket-000.pem").stat().st_mode
        )

        if key_mode & 0o077:
            raise RuntimeError(
                "A chave privada SPATEM tem permissões excessivas: "
                f"{oct(key_mode)}"
            )

        compile_db = json.loads(compile_db_path.read_text())

        dispatcher_source = (
            security_root / "v2x_v3_verify_service.cc"
        ).resolve()

        matching_entries = [
            entry for entry in compile_db
            if Path(entry["file"]).resolve() == dispatcher_source
        ]

        if len(matching_entries) != 1:
            raise RuntimeError(
                "Esperava exatamente uma entrada compile_commands para "
                f"{dispatcher_source}; encontrei {len(matching_entries)}"
            )

        compiler, flags = compile_flags(
            matching_entries[0],
            dispatcher_source,
        )

        compiler_path = shutil.which(compiler) or compiler

        if not Path(compiler_path).is_file():
            raise RuntimeError(f"Compilador não encontrado: {compiler}")

        libraries = sorted(
            (cls.vanetza_root / "lib").glob("libvanetza_*.a")
        )

        if not libraries:
            raise RuntimeError(
                "Bibliotecas Vanetza não encontradas em "
                f"{cls.vanetza_root / 'lib'}"
            )

        core_candidates = sorted(
            (ROOT / "build/lib").glob("libns3*-core-default.so")
        )

        if len(core_candidates) != 1:
            raise RuntimeError(
                "Esperava exatamente uma biblioteca ns-3 core; encontrei "
                f"{len(core_candidates)}: {core_candidates}"
            )

        ns3_core = core_candidates[0]

        cls.tempdir = tempfile.TemporaryDirectory(
            prefix="c02-spatem-v3-runtime-"
        )

        build_dir = Path(cls.tempdir.name)

        crl_output_dir = build_dir / "crl-fixtures"
        fixture_env = os.environ.copy()
        fixture_env["V2X_TEST_CRL_OUTPUT_DIR"] = str(crl_output_dir)
        fixture_runner = (
            ROOT
            / "scratch/test/Red/Security/"
              "test_v3_crl_oer_roundtrip_runtime.py"
        )
        fixture_result = subprocess.run(
            [sys.executable, str(fixture_runner)],
            cwd=ROOT,
            env=fixture_env,
            capture_output=True,
            text=True,
            timeout=180,
            check=False,
        )
        fixture_output = fixture_result.stdout + fixture_result.stderr
        if fixture_result.returncode != 0:
            raise RuntimeError(
                "SPATEM_CRL_FIXTURE_GENERATION=FAIL\\n"
                + fixture_output[-12000:]
            )
        if "CRL_SIGNED_PAYLOAD_TEST=PASS" not in fixture_output:
            raise RuntimeError(
                "SPATEM_CRL_FIXTURE_MARKER_MISSING\\n"
                + fixture_output[-12000:]
            )

        cls.empty_crl_directory = (
            crl_output_dir
            / "rsu-spatem-v3"
            / "loader-negative-cases"
            / "empty-crl"
        )
        if not (cls.empty_crl_directory / "crl.oer").is_file():
            raise RuntimeError(
                "SPATEM_EMPTY_CRL_NOT_FOUND: "
                + str(cls.empty_crl_directory)
            )

        cls.revoked_crl_directory = (
            crl_output_dir / "rsu-spatem-v3"
        )

        if not (cls.revoked_crl_directory / "crl.oer").is_file():
            raise RuntimeError(
                "SPATEM_REVOKING_CRL_NOT_FOUND: "
                + str(cls.revoked_crl_directory)
            )

        objects = []
        all_sources = [test_source, *production_sources]

        for index, source in enumerate(all_sources):
            obj = build_dir / f"spatem_runtime_{index}.o"

            command = [
                compiler_path,
                *flags,
                "-c",
                str(source),
                "-o",
                str(obj),
            ]

            compiled = subprocess.run(
                command,
                cwd=ROOT,
                capture_output=True,
                text=True,
                check=False,
            )

            if compiled.returncode != 0:
                raise RuntimeError(
                    f"SPATEM_RUNTIME_COMPILE=FAIL source={source}\n"
                    f"Command: {' '.join(command)}\n"
                    f"STDOUT:\n{compiled.stdout}\n"
                    f"STDERR:\n{compiled.stderr}"
                )

            objects.append(obj)

        cls.binary = build_dir / "test_spatem_v3_sign_verify_runtime"

        link_command = [
            compiler_path,
            *(str(obj) for obj in objects),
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

        linked = subprocess.run(
            link_command,
            cwd=ROOT,
            capture_output=True,
            text=True,
            check=False,
        )

        if linked.returncode != 0:
            raise RuntimeError(
                "SPATEM_RUNTIME_LINK=FAIL\n"
                f"Command: {' '.join(link_command)}\n"
                f"STDOUT:\n{linked.stdout}\n"
                f"STDERR:\n{linked.stderr}"
            )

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

        print("SPATEM_RUNTIME_COMPILE=PASS", flush=True)
        print("SPATEM_RUNTIME_LINK=PASS", flush=True)
        print(f"SPATEM_RUNTIME_PKI_RUN={SPATEM_RUN}", flush=True)
        print(f"SPATEM_RUNTIME_PRIVATE_KEY_MODE={oct(key_mode)}", flush=True)

    @classmethod
    def tearDownClass(cls):
        if hasattr(cls, "tempdir"):
            cls.tempdir.cleanup()

    def test_real_spatem_v3_sign_verify_dispatch_and_tamper(self):
        result = subprocess.run(
            [
                str(self.binary),
                str(SPATEM_RUN),
                str(self.empty_crl_directory),
                str(self.revoked_crl_directory),
            ],
            cwd=ROOT,
            env=self.env,
            capture_output=True,
            text=True,
            check=False,
            timeout=90,
        )

        output = result.stdout + result.stderr
        print(output, end="", flush=True)

        self.assertEqual(result.returncode, 0, msg=output)

        expected_markers = [
            "SPATEM_TEST_CLOCK=READY",
            "SPATEM_SIGN_WRONG_AID",
            "SPATEM_SIGN_VALID AID=137",
            "PROTOCOL_VERSION=3",
            "IS_SIGNED=1",
            "SPATEM_VERIFY_VALID AID=137",
            "SPATEM_VERIFY_REVOKED_AA AID=137",
            "SPATEM_VERIFY_TAMPERED AID=137",
            "SPATEM_VERIFY_WRONG_AID AID=36",
            "SPATEM_RUNTIME_CRYPTOGRAPHIC=PASS",
        ]

        for marker in expected_markers:
            self.assertIn(
                marker,
                output,
                msg=f"Marker ausente: {marker}\n{output}",
            )

        self.assertEqual(
            output.count("RESULT=FAIL"),
            0,
            msg=output,
        )


if __name__ == "__main__":
    unittest.main(verbosity=2)
