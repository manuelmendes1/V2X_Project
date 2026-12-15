#!/usr/bin/env python3

import hashlib
import json
import os
import shlex
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path


ROOT = Path(__file__).resolve().parents[4]
sys.path.insert(0, str(ROOT / "scratch/test/support"))

from pki_fixture import temporary_pki
from production_build import require_up_to_date_target


def cache_value(cache_path: Path, key: str) -> str:
    prefix = key + ":"
    for line in cache_path.read_text().splitlines():
        if line.startswith(prefix) and "=" in line:
            return line.split("=", 1)[1].strip()
    raise RuntimeError(f"Chave ausente no CMakeCache: {key}")


def compile_flags(entry, production_source: Path):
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


class TestSremV3SignVerifyRuntime(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.root = ROOT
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

        issuer = ROOT / "build/scratch/v2x_test_pki_issuer"
        require_up_to_date_target(
            ROOT, "v2x_test_pki_issuer", issuer
        )

        source_root = ROOT / "scratch/vanetza_integration"
        security_root = source_root / "wrappers/vanetza/security"

        production_sources = [
            security_root / "v2x_v3_verify_service.cc",
            security_root / "denm_v3_verify_service.cc",
            security_root / "spatem_v3_verify_service.cc",
            security_root / "cpm_v3_verify_service.cc",
            security_root / "denm_v3_sign_service.cc",
            security_root / "v2x_v3_crl_loader.cc",
            security_root / "v2x_v3_crl_manager.cc",
            security_root / "v2x_v3_crl_verifier.cc",
            security_root / "v2x_pki_path_validator.cc",
            security_root / "v2x_v3_certificate_id.cc",
            source_root / "context/rx_bridge/rx_bridge_context.cc",
            source_root / "context/tx_bridge/tx_bridge_context.cc",
            source_root / "context/packet/packet_context.cc",
            source_root / "context/packet/packet_payload.cc",
            source_root / "context/packet/packet_types.cc",
            source_root / "context/vehicle_security/file_credential_material_resolver.cc",
            source_root / "context/its_station_identity/v2x_v3_identity_registry.cc",
            source_root / "core/v2x_log.cc",
        ]

        test_source = (
            ROOT
            / "scratch/test/Red/Security/"
            "test_srem_v3_sign_verify_runtime.cc"
        )

        required_files = [
            *production_sources,
            test_source,
            geographiclib,
            cryptopp,
        ]
        for path in required_files:
            if not path.is_file():
                raise RuntimeError(
                    f"Ficheiro/dependência inexistente: {path}"
                )

        compile_db = json.loads(compile_db_path.read_text())
        dispatcher_source = (
            security_root / "v2x_v3_verify_service.cc"
        ).resolve()
        matching_entries = [
            entry
            for entry in compile_db
            if Path(entry["file"]).resolve() == dispatcher_source
        ]
        if len(matching_entries) != 1:
            raise RuntimeError(
                "Esperava exatamente uma entrada compile_commands para "
                f"{dispatcher_source}; encontrei {len(matching_entries)}"
            )

        compiler, flags = compile_flags(
            matching_entries[0], dispatcher_source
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

        network_candidates = sorted(
            (ROOT / "build/lib").glob("libns3*-network-default.so")
        )
        if len(network_candidates) != 1:
            raise RuntimeError(
                "Esperava exatamente uma biblioteca ns-3 network; encontrei "
                f"{len(network_candidates)}: {network_candidates}"
            )
        ns3_network = network_candidates[0]

        cls.tempdir = tempfile.TemporaryDirectory(
            prefix="srem-v3-runtime-"
        )
        build_dir = Path(cls.tempdir.name)

        objects = []
        for index, source in enumerate(
            [test_source, *production_sources]
        ):
            obj = build_dir / f"srem_runtime_{index}.o"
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
                    f"SREM_RUNTIME_COMPILE=FAIL source={source}\n"
                    f"Command: {' '.join(command)}\n"
                    f"STDOUT:\n{compiled.stdout}\n"
                    f"STDERR:\n{compiled.stderr}"
                )
            objects.append(obj)

        cls.binary = build_dir / "test_srem_v3_sign_verify_runtime"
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
            str(ns3_network),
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
                "SREM_RUNTIME_LINK=FAIL\n"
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

        print("SREM_RUNTIME_COMPILE=PASS", flush=True)
        print("SREM_RUNTIME_LINK=PASS", flush=True)

    @classmethod
    def tearDownClass(cls):
        if hasattr(cls, "tempdir"):
            cls.tempdir.cleanup()

    def test_srem_v3_sign_verify_with_independent_trust_anchors(self):
        with temporary_pki("vehicle-srem") as signing_run:
            with temporary_pki("vehicle-srem") as wrong_trust_run:
                signing_root = (
                    signing_run / "trust-store/trusted-root.cert"
                ).read_bytes()
                wrong_trust_root = (
                    wrong_trust_run / "trust-store/trusted-root.cert"
                ).read_bytes()

                signing_root_sha = hashlib.sha256(
                    signing_root
                ).hexdigest()
                wrong_trust_root_sha = hashlib.sha256(
                    wrong_trust_root
                ).hexdigest()

                self.assertNotEqual(
                    signing_root_sha,
                    wrong_trust_root_sha,
                    "SREM test PKIs unexpectedly share the same trust anchor",
                )

                print(
                    "SREM_SIGNING_ROOT_SHA256=" + signing_root_sha,
                    flush=True,
                )
                print(
                    "SREM_WRONG_TRUST_ROOT_SHA256=" + wrong_trust_root_sha,
                    flush=True,
                )
                print(
                    "SREM_INDEPENDENT_TRUST_ANCHORS=PASS",
                    flush=True,
                )

                result = subprocess.run(
                    [
                        str(self.binary),
                        str(signing_run),
                        str(wrong_trust_run),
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
        self.assertIn("SREM_V3_SIGN_VERIFY=PASS", output)
        self.assertIn("SREM_V3_CONTEXT_AID=140", output)
        self.assertIn("SREM_ONLY_CAM_REJECTED=PASS", output)
        self.assertIn("VEHICLE_PROFILE_REJECTS_SREM_AID=PASS", output)
        self.assertIn("SREM_CORRECT_TRUST_ANCHOR_ACCEPTED=PASS", output)
        self.assertIn("SREM_WRONG_TRUST_ANCHOR_REJECTED=PASS", output)
        self.assertIn("SREM_VERIFY_CONFIRM_AID=PASS", output)
        self.assertIn("SREM_VERIFY_CONFIRM_PERMISSIONS=PASS", output)
        self.assertIn("SREM_PACKET_CONTEXT_SSP_TRANSFER=PASS", output)
        self.assertIn("SREM_TAMPER_REJECTED=PASS", output)
        self.assertIn("SREM_SUCCESS_CERTIFICATE_ID_PUBLISHED=PASS", output)
        self.assertIn("SREM_WRONG_TRUST_FAILURE_EVIDENCE_CLEARED=PASS", output)
        self.assertIn("SREM_TAMPER_FAILURE_EVIDENCE_CLEARED=PASS", output)


if __name__ == "__main__":
    unittest.main(verbosity=2)
