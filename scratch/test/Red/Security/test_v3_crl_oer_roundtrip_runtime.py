import json
import os
import shlex
import shutil
import stat
import subprocess
import tempfile
import unittest
from pathlib import Path


ROOT = Path("/home/mmendes/final/ns-3.47").resolve()

DEFAULT_VEHICLE_RUN = (
    ROOT.parent
    / "v2x-pki-lab/pki/domains/vehicle-v3/issuance/runs/"
    "vehicle-dual-aid-20261123T092433Z-11254-e75205d4"
)

VEHICLE_RUN = Path(
    os.environ.get(
        "V2X_TEST_CRL_VEHICLE_RUN_DIR",
        str(DEFAULT_VEHICLE_RUN),
    )
).expanduser().resolve()

SPATEM_RUN = (
    ROOT.parent
    / "v2x-pki-lab/pki/domains/rsu-spatem-v3/issuance/runs/"
    "spatem-rsu-20261124T165937Z-71117-e22d5253/ns3-runtime"
).resolve()

VEHICLE_ROOT_CERT = VEHICLE_RUN / "certificate-chain/root.cert"
VEHICLE_ROOT_KEY = VEHICLE_RUN / "authorities/root/root.pem"
VEHICLE_AA_CERT = VEHICLE_RUN / "certificate-chain/aa.cert"

SPATEM_ROOT_CERT = SPATEM_RUN / "spatem-root.cert"
SPATEM_ROOT_KEY = SPATEM_RUN.parent / "authorities/root/root.pem"
SPATEM_AA_CERT = SPATEM_RUN / "spatem-aa.cert"

TEST_SOURCE = (
    ROOT / "scratch/test/Red/Security/"
    "test_v3_crl_oer_roundtrip_runtime.cc"
)

LOADER_SOURCE = (
    ROOT / "scratch/vanetza_integration/wrappers/vanetza/security/"
    "v2x_v3_crl_loader.cc"
)

PATH_VALIDATOR_SOURCE = (
    ROOT / "scratch/vanetza_integration/wrappers/vanetza/security/"
    "v2x_pki_path_validator.cc"
)

DISPATCHER_SOURCE = (
    ROOT / "scratch/vanetza_integration/wrappers/vanetza/security/"
    "v2x_v3_verify_service.cc"
)


def cache_value(cache_path, key):
    prefix = key + ":"

    for line in cache_path.read_text().splitlines():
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


class TestV3CrlOerRoundtripRuntime(unittest.TestCase):

    @classmethod
    def setUpClass(cls):
        required = [
            TEST_SOURCE,
            VEHICLE_ROOT_CERT,
            VEHICLE_ROOT_KEY,
            VEHICLE_AA_CERT,
            SPATEM_ROOT_CERT,
            SPATEM_ROOT_KEY,
            SPATEM_AA_CERT,
        ]

        for path in required:
            if not path.is_file():
                raise RuntimeError(f"REQUIRED_FILE_MISSING={path}")

        for key_path in (VEHICLE_ROOT_KEY, SPATEM_ROOT_KEY):
            mode = stat.S_IMODE(key_path.stat().st_mode)
            if mode & 0o077:
                raise RuntimeError(
                    f"ROOT_PRIVATE_KEY_PERMISSIONS_INVALID "
                    f"path={key_path} mode={oct(mode)}"
                )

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

        compile_db = json.loads(compile_db_path.read_text())
        entries = [
            entry for entry in compile_db
            if Path(entry["file"]).resolve() == DISPATCHER_SOURCE.resolve()
        ]

        if len(entries) != 1:
            raise RuntimeError(
                f"COMPILE_DATABASE_ENTRY_COUNT={len(entries)}"
            )

        compiler, flags = compile_flags(entries[0], DISPATCHER_SOURCE)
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
            prefix="c02-v3-crl-oer-roundtrip-"
        )
        build_dir = Path(cls.tempdir.name)

        cls.binary = build_dir / "test_v3_crl_oer_roundtrip_runtime"

        sources = [
            TEST_SOURCE,
            LOADER_SOURCE,
            PATH_VALIDATOR_SOURCE,
        ]

        objects = []

        for source in sources:
            obj = build_dir / f"{source.stem}.o"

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
                    "CRL_OER_RUNTIME_COMPILE=FAIL\\n"
                    f"Source: {source}\\n"
                    f"Command: {' '.join(compile_command)}\\n"
                    f"STDOUT:\\n{compiled.stdout}\\n"
                    f"STDERR:\\n{compiled.stderr}"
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
                "CRL_OER_RUNTIME_LINK=FAIL\n"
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

        configured_output_dir = os.environ.get(
            "V2X_TEST_CRL_OUTPUT_DIR", ""
        ).strip()
        cls.output_dir = (
            Path(configured_output_dir).expanduser()
            if configured_output_dir
            else build_dir / "persisted-crls"
        )

        print("CRL_OER_RUNTIME_COMPILE=PASS", flush=True)
        print("CRL_OER_RUNTIME_LINK=PASS", flush=True)
        print(f"CRL_TEST_OUTPUT_DIR={cls.output_dir}", flush=True)

    @classmethod
    def tearDownClass(cls):
        if hasattr(cls, "tempdir"):
            cls.tempdir.cleanup()

    def test_root_identity_and_oer_persistence(self):
        self.output_dir.mkdir(parents=True, exist_ok=True)

        command = [
            str(self.binary),
            str(VEHICLE_ROOT_CERT),
            str(VEHICLE_ROOT_KEY),
            str(VEHICLE_AA_CERT),
            str(SPATEM_ROOT_CERT),
            str(SPATEM_ROOT_KEY),
            str(SPATEM_AA_CERT),
            str(self.output_dir),
        ]

        result = subprocess.run(
            command,
            cwd=ROOT,
            env=self.env,
            capture_output=True,
            text=True,
            check=False,
        )

        output = result.stdout + result.stderr
        print(output, flush=True)

        self.assertEqual(
            result.returncode,
            0,
            f"CRL_SIGNED_PAYLOAD_BASELINE_FAILED\n{output}",
        )

        self.assertIn(
            "CRL_ROOT_SIGNATURE_VERIFY DOMAIN=vehicle-v3",
            output,
        )
        self.assertIn(
            "CRL_ROOT_SIGNATURE_VERIFY DOMAIN=rsu-spatem-v3",
            output,
        )

        required_evidence = (
            ("CRL_ROOT_CERTIFICATE_IDENTITY", "vehicle-v3"),
            ("CRL_ROOT_CERTIFICATE_IDENTITY", "rsu-spatem-v3"),
            ("CRL_OER_FILE_PERSISTENCE", "vehicle-v3"),
            ("CRL_OER_FILE_PERSISTENCE", "rsu-spatem-v3"),
            ("CRL_OER_ROUNDTRIP", "vehicle-v3"),
            ("CRL_OER_ROUNDTRIP", "rsu-spatem-v3"),
            ("CRL_ROUNDTRIP_VERIFY", "vehicle-v3"),
            ("CRL_ROUNDTRIP_VERIFY", "rsu-spatem-v3"),
            ("CRL_CROSS_DOMAIN_REJECTION", "vehicle-v3"),
            ("CRL_CROSS_DOMAIN_REJECTION", "rsu-spatem-v3"),
            ("CRL_LOADER_VALID", "vehicle-v3"),
            ("CRL_LOADER_VALID", "rsu-spatem-v3"),
            ("CRL_LOADER_NEGATIVE_SUITE", "vehicle-v3"),
            ("CRL_LOADER_NEGATIVE_SUITE", "rsu-spatem-v3"),
            ("CRL_LOADER_EMPTY", "vehicle-v3"),
            ("CRL_LOADER_EMPTY", "rsu-spatem-v3"),
            ("CRL_TLM_FIXTURE", "vehicle-v3"),
            ("CRL_TLM_FIXTURE", "rsu-spatem-v3"),
        )

        for domain in ("vehicle-v3", "rsu-spatem-v3"):
            for case in (
                "missing-file",
                "malformed-oer",
                "tampered-envelope",
                "wrong-expected-root",
                "file-symlink",
                "oversized-file",
                "future-this-update",
                "expired-next-update",
                "inverted-time-range",
                "equal-time-range",
                "unsupported-data-version",
                "unsupported-crl-version",
                "duplicate-hash",
                "truncated-hash-entry",
                "wrong-payload-choice",
                "wrong-aid",
            ):
                required_evidence += (
                    ("CRL_LOADER_NEGATIVE", domain + " CASE=" + case),
                )

        output_lines = output.splitlines()
        missing = []

        for marker, domain in required_evidence:
            prefix = f"{marker} DOMAIN={domain} "
            matches = [
                line for line in output_lines
                if line.startswith(prefix)
            ]

            if len(matches) != 1:
                missing.append(
                    f"{marker} DOMAIN={domain} "
                    f"MATCH_COUNT={len(matches)}"
                )
            elif not matches[0].endswith("RESULT=PASS"):
                missing.append(matches[0])

        self.assertFalse(
            missing,
            "CRL_OER_RUNTIME_EVIDENCE_INCOMPLETE\\n"
            f"MISSING_OR_INVALID={missing}\\n"
            f"HARNESS_OUTPUT:\\n{output}",
        )

        for domain in ("vehicle-v3", "rsu-spatem-v3"):
            persisted = self.output_dir / domain / "crl.oer"
            self.assertTrue(
                persisted.is_file(),
                f"CRL_OER_FILE_NOT_CREATED={persisted}",
            )
            self.assertGreater(
                persisted.stat().st_size,
                0,
                f"CRL_OER_FILE_EMPTY={persisted}",
            )


if __name__ == "__main__":
    unittest.main(verbosity=2)
