import json
import os
import shlex
import shutil
import subprocess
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


class TestGeoNetStrictDecapRuntime(unittest.TestCase):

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
        security_root = source_root / "wrappers/vanetza/security"

        production_sources = [
            security_root / "spatem_v3_sign_service.cc",
            security_root / "spatem_v3_verify_service.cc",
            security_root / "v2x_v3_certificate_id.cc",
            source_root / "context/its_station_identity/v2x_v3_identity_registry.cc",
            security_root / "v2x_v3_verify_service.cc",
            security_root / "denm_v3_verify_service.cc",
            security_root / "cpm_v3_verify_service.cc",
            security_root / "v2x_pki_path_validator.cc",
            security_root / "v2x_v3_crl_loader.cc",
            security_root / "v2x_v3_crl_manager.cc",
            security_root / "v2x_v3_crl_verifier.cc",
            source_root / "context/rx_bridge/rx_bridge_context.cc",
            source_root / "context/its_time/its_start_time_parser.cc",
        ]

        production_source = (
            security_root / "v2x_v3_verify_service.cc"
        ).resolve()

        test_source = (
            ROOT
            / "scratch/test/Red/Security/"
            "test_geonet_strict_decap_runtime.cc"
        )

        for path in (
            cache_path,
            compile_db_path,
            production_source,
            test_source,
            *production_sources,
            geographiclib,
            cryptopp,
            SPATEM_RUN / "spatem-root.cert",
            SPATEM_RUN / "spatem-aa.cert",
            SPATEM_RUN / "spatem-rsu-ticket-000.cert",
            SPATEM_RUN / "spatem-rsu-ticket-000.pem",
        ):
            if not path.is_file():
                raise RuntimeError(f"Dependência inexistente: {path}")

        key_mode = (
            (SPATEM_RUN / "spatem-rsu-ticket-000.pem").stat().st_mode
            & 0o777
        )

        if key_mode & 0o077:
            raise RuntimeError(
                "Permissões excessivas na chave privada SPATEM: "
                f"{oct(key_mode)}"
            )

        compile_db = json.loads(compile_db_path.read_text())

        matching_entries = [
            entry for entry in compile_db
            if Path(entry["file"]).resolve() == production_source
        ]

        if len(matching_entries) != 1:
            raise RuntimeError(
                "Esperava exatamente uma entrada compile_commands para "
                f"{production_source}; encontrei {len(matching_entries)}"
            )

        compiler, flags = compile_flags(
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
            prefix="c02-geonet-strict-runtime-"
        )

        build_dir = Path(cls.tempdir.name)
        objects = []
        all_sources = [test_source, *production_sources]

        for index, source in enumerate(all_sources):
            obj = build_dir / f"geonet_strict_runtime_{index}.o"

            compile_command = [
                compiler_path,
                *flags,
                "-c",
                str(source),
                "-o",
                str(obj),
            ]

            compiled = subprocess.run(
                compile_command,
                cwd=ROOT,
                capture_output=True,
                text=True,
                check=False,
            )

            if compiled.returncode != 0:
                raise RuntimeError(
                    f"GEONET_RUNTIME_COMPILE=FAIL source={source}\n"
                    f"Command: {' '.join(compile_command)}\n"
                    f"STDOUT:\n{compiled.stdout}\n"
                    f"STDERR:\n{compiled.stderr}"
                )

            objects.append(obj)

        cls.binary = build_dir / "test_geonet_strict_decap_runtime"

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
                "GEONET_RUNTIME_LINK=FAIL\n"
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

        print("GEONET_RUNTIME_COMPILE=PASS", flush=True)
        print("GEONET_RUNTIME_LINK=PASS", flush=True)
        print("GEONET_RUNTIME_SIGNER=production-spatem-v3", flush=True)
        print(f"GEONET_RUNTIME_PKI_RUN={SPATEM_RUN}", flush=True)
        print(
            f"GEONET_RUNTIME_PRIVATE_KEY_MODE={oct(key_mode)}",
            flush=True,
        )

    @classmethod
    def tearDownClass(cls):
        if hasattr(cls, "tempdir"):
            cls.tempdir.cleanup()

    def test_router_strict_drops_failed_decapsulation_before_transport(self):
        result = subprocess.run(
            [str(self.binary), str(SPATEM_RUN)],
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
            "GEONET_TX_ACCEPTED=1",
            "GEONET_TX_ENCAP_CALLS=1",
            "GEONET_TX_AID=137",
            "GEONET_TX_REAL_SPATEM_SIGNING=1",
            "GEONET_PACKET_CAPTURED=1",
            "GEONET_STRICT_DECAP_CALLS=1",
            "GEONET_STRICT_AID=137",
            "GEONET_STRICT_V3_SIGNED=1",
            "GEONET_STRICT_DROP_STRICT=1",
            "GEONET_STRICT_TRANSPORT_INDICATIONS=0",
            "GEONET_STRICT_RESULT=PASS",
            "GEONET_NON_STRICT_CONTROL=OBSERVED",
            "GEONET_RUNTIME_RESULT=PASS",
        ]

        for marker in expected_markers:
            self.assertIn(
                marker,
                output,
                msg=f"Marker ausente: {marker}\n{output}",
            )


if __name__ == "__main__":
    unittest.main(verbosity=2)
