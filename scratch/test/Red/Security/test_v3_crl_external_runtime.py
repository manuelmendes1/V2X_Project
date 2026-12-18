#!/usr/bin/env python3

import hashlib
import json
import os
from pathlib import Path
import shlex
import shutil
import subprocess
import tempfile
import unittest


ROOT = Path(__file__).resolve().parents[4]

VEHICLE_RUN_VALUE = os.environ.get(
    "V2X_TEST_VEHICLE_PKI_RUN_DIR", ""
).strip()

SPATEM_RUN_VALUE = os.environ.get(
    "V2X_TEST_SPATEM_PKI_RUN_DIR", ""
).strip()

VEHICLE_RUN = (
    Path(VEHICLE_RUN_VALUE).expanduser().resolve()
    if VEHICLE_RUN_VALUE else None
)

SPATEM_RUN = (
    Path(SPATEM_RUN_VALUE).expanduser().resolve()
    if SPATEM_RUN_VALUE else None
)

CRL_ROOT_VALUE = os.environ.get("V2X_TEST_CRL_ROOT", "").strip()
CRL_ROOT = Path(CRL_ROOT_VALUE).expanduser() if CRL_ROOT_VALUE else Path()

VEHICLE_ROOT = (
    VEHICLE_RUN / "certificate-chain/root.cert"
    if VEHICLE_RUN is not None else None
)
VEHICLE_AA = (
    VEHICLE_RUN / "certificate-chain/aa.cert"
    if VEHICLE_RUN is not None else None
)
VEHICLE_CRL = CRL_ROOT / "vehicle/revocation"

SPATEM_ROOT = (
    SPATEM_RUN / "ns3-runtime/spatem-root.cert"
    if SPATEM_RUN is not None else None
)
SPATEM_AA = (
    SPATEM_RUN / "ns3-runtime/spatem-aa.cert"
    if SPATEM_RUN is not None else None
)
SPATEM_CRL = CRL_ROOT / "spatem/revocation"

TEST_SOURCE = (
    ROOT / "scratch/test/Red/Security/"
    "test_v3_crl_external_runtime.cc"
)

LOADER_SOURCE = (
    ROOT / "scratch/vanetza_integration/wrappers/vanetza/security/"
    "v2x_v3_crl_loader.cc"
)

VERIFIER_SOURCE = (
    ROOT / "scratch/vanetza_integration/wrappers/vanetza/security/"
    "v2x_v3_crl_verifier.cc"
)

PATH_VALIDATOR_SOURCE = (
    ROOT / "scratch/vanetza_integration/wrappers/vanetza/security/"
    "v2x_pki_path_validator.cc"
)


def cache_value(cache_path, key):
    prefix = key + ":"
    for line in cache_path.read_text(encoding="utf-8").splitlines():
        if line.startswith(prefix) and "=" in line:
            return line.split("=", 1)[1].strip()
    raise RuntimeError(f"CMAKE_CACHE_KEY_MISSING={key}")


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
        raise RuntimeError("COMPILE_OPTION_WITHOUT_ARGUMENT")

    return compiler, flags


def sha256(path):
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


class TestV3CrlExternalRuntime(unittest.TestCase):

    @classmethod
    def setUpClass(cls):
        if not VEHICLE_RUN_VALUE:
            raise RuntimeError(
                "V2X_TEST_VEHICLE_PKI_RUN_DIR_REQUIRED: configure "
                "the vehicle V3 PKI issuance run directory"
            )

        if VEHICLE_RUN is None or not VEHICLE_RUN.is_dir():
            raise RuntimeError(
                f"V2X_TEST_VEHICLE_PKI_RUN_DIR_INVALID={VEHICLE_RUN}"
            )

        if not SPATEM_RUN_VALUE:
            raise RuntimeError(
                "V2X_TEST_SPATEM_PKI_RUN_DIR_REQUIRED: configure "
                "the SPATEM RSU V3 PKI issuance run directory"
            )

        if SPATEM_RUN is None or not SPATEM_RUN.is_dir():
            raise RuntimeError(
                f"V2X_TEST_SPATEM_PKI_RUN_DIR_INVALID={SPATEM_RUN}"
            )

        if not CRL_ROOT_VALUE:
            raise RuntimeError(
                "V2X_TEST_CRL_ROOT_REQUIRED: configure a directory "
                "containing vehicle/revocation/crl.oer and "
                "spatem/revocation/crl.oer"
            )

        required = (
            TEST_SOURCE,
            LOADER_SOURCE,
            VERIFIER_SOURCE,
            PATH_VALIDATOR_SOURCE,
            VEHICLE_ROOT,
            VEHICLE_AA,
            SPATEM_ROOT,
            SPATEM_AA,
            VEHICLE_CRL / "crl.oer",
            SPATEM_CRL / "crl.oer",
        )

        for path in required:
            if not path.is_file():
                raise RuntimeError(f"REQUIRED_FILE_MISSING={path}")

        cache = ROOT / "cmake-cache/CMakeCache.txt"
        compile_db_path = ROOT / "cmake-cache/compile_commands.json"

        cls.vanetza_root = Path(
            cache_value(cache, "V2X_VANETZA_ROOT")
        ).resolve()

        geographiclib = Path(
            cache_value(cache, "V2X_GEOGRAPHICLIB_LIBRARY")
        ).resolve()

        cryptopp = Path(
            cache_value(cache, "V2X_CRYPTOPP_LIBRARY")
        ).resolve()

        compile_db = json.loads(
            compile_db_path.read_text(encoding="utf-8")
        )

        entries = [
            entry for entry in compile_db
            if Path(entry["file"]).resolve() == LOADER_SOURCE.resolve()
        ]

        if len(entries) != 1:
            raise RuntimeError(
                f"CRL_LOADER_COMPILE_DATABASE_ENTRIES={len(entries)}"
            )

        compiler, flags = compile_flags(entries[0], LOADER_SOURCE)
        compiler_path = shutil.which(compiler) or compiler

        if not Path(compiler_path).is_file():
            raise RuntimeError(f"COMPILER_NOT_FOUND={compiler}")

        libraries = sorted(
            (cls.vanetza_root / "lib").glob("libvanetza_*.a")
        )
        if not libraries:
            raise RuntimeError("VANETZA_STATIC_LIBRARIES_MISSING")

        core_candidates = sorted(
            (ROOT / "build/lib").glob("libns3*-core-default.so")
        )
        if len(core_candidates) != 1:
            raise RuntimeError(
                f"NS3_CORE_LIBRARY_COUNT={len(core_candidates)}"
            )
        ns3_core = core_candidates[0]

        cls.tempdir = tempfile.TemporaryDirectory(
            prefix="v2x-external-crl-runtime-"
        )
        build_dir = Path(cls.tempdir.name)
        cls.binary = build_dir / "test_v3_crl_external_runtime"

        sources = (
            TEST_SOURCE,
            LOADER_SOURCE,
            VERIFIER_SOURCE,
            PATH_VALIDATOR_SOURCE,
        )

        objects = []
        for index, source in enumerate(sources):
            obj = build_dir / f"external_crl_{index}.o"
            command = [
                compiler_path,
                *flags,
                "-c",
                str(source),
                "-o",
                str(obj),
            ]

            result = subprocess.run(
                command,
                cwd=ROOT,
                capture_output=True,
                text=True,
                check=False,
            )
            if result.returncode != 0:
                raise RuntimeError(
                    f"EXTERNAL_CRL_COMPILE_FAILED={source}\n"
                    f"STDOUT:\n{result.stdout}\n"
                    f"STDERR:\n{result.stderr}"
                )
            objects.append(obj)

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
                "EXTERNAL_CRL_LINK_FAILED\n"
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
        if cls.env.get("LD_LIBRARY_PATH"):
            runtime_paths.append(cls.env["LD_LIBRARY_PATH"])
        cls.env["LD_LIBRARY_PATH"] = ":".join(runtime_paths)

    @classmethod
    def tearDownClass(cls):
        if hasattr(cls, "tempdir"):
            cls.tempdir.cleanup()

    def test_external_vehicle_and_spatem_crls_are_valid(self):
        vehicle_file = VEHICLE_CRL / "crl.oer"
        spatem_file = SPATEM_CRL / "crl.oer"

        before = {
            str(vehicle_file): sha256(vehicle_file),
            str(spatem_file): sha256(spatem_file),
        }

        result = subprocess.run(
            [
                str(self.binary),
                str(VEHICLE_ROOT),
                str(VEHICLE_AA),
                str(VEHICLE_CRL),
                str(SPATEM_ROOT),
                str(SPATEM_AA),
                str(SPATEM_CRL),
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

        after = {
            str(vehicle_file): sha256(vehicle_file),
            str(spatem_file): sha256(spatem_file),
        }

        self.assertEqual(before, after, "CRL_FILES_WERE_MODIFIED")
        self.assertEqual(result.returncode, 0, output)

        required = (
            "VEHICLE_CRL_SIGNATURE_CHAIN=PASS",
            "VEHICLE_CRL_THIS_UPDATE=PASS",
            "VEHICLE_CRL_NEXT_UPDATE=PASS",
            "VEHICLE_CRL_VALID_FOR_600_SECONDS=PASS",
            "SPATEM_CRL_SIGNATURE_CHAIN=PASS",
            "SPATEM_CRL_THIS_UPDATE=PASS",
            "SPATEM_CRL_NEXT_UPDATE=PASS",
            "SPATEM_CRL_VALID_FOR_600_SECONDS=PASS",
            "EXTERNAL_CRL_RUNTIME_ACCEPTANCE=PASS",
        )

        for marker in required:
            self.assertIn(marker, output, f"MISSING={marker}\n{output}")


if __name__ == "__main__":
    unittest.main(verbosity=2)
