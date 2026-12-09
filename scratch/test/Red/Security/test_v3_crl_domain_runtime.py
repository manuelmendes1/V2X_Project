#!/usr/bin/env python3

import json
import os
from pathlib import Path
import shlex
import shutil
import subprocess
import sys
import tempfile
import unittest


ROOT = Path(__file__).resolve().parents[4]
SECURITY = ROOT / "scratch/vanetza_integration/wrappers/vanetza/security"
TEST_SOURCE = ROOT / "scratch/test/Red/Security/test_v3_crl_domain_runtime.cc"
SOURCES = (
    TEST_SOURCE,
    SECURITY / "denm_v3_verify_service.cc",
    SECURITY / "spatem_v3_verify_service.cc",
    SECURITY / "cpm_v3_verify_service.cc",
    SECURITY / "v2x_v3_certificate_id.cc",
    SECURITY / "v2x_pki_path_validator.cc",
    SECURITY / "v2x_v3_crl_loader.cc",
    SECURITY / "v2x_v3_crl_manager.cc",
    SECURITY / "v2x_v3_crl_verifier.cc",
    ROOT / "scratch/vanetza_integration/context/rx_bridge/rx_bridge_context.cc",
)
DISPATCHER_SOURCE = SECURITY / "v2x_v3_verify_service.cc"

sys.path.insert(0, str(ROOT / "scratch/test/support"))
from pki_fixture import temporary_pki
from production_build import require_up_to_date_target


def cache_value(cache_path: Path, key: str) -> str:
    prefix = key + ":"
    for line in cache_path.read_text(encoding="utf-8").splitlines():
        if line.startswith(prefix) and "=" in line:
            return line.split("=", 1)[1].strip()
    raise RuntimeError(f"CMAKE_CACHE_KEY_MISSING={key}")


def compile_flags(entry: dict, production_source: Path):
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


class TestV3CrlDomainRuntime(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        for source in SOURCES:
            if not source.is_file():
                raise RuntimeError(f"CRL_DOMAIN_SOURCE_MISSING={source}")

        issuer = ROOT / "build/scratch/v2x_test_pki_issuer"
        require_up_to_date_target(ROOT, "v2x_test_pki_issuer", issuer)

        cache = ROOT / "cmake-cache/CMakeCache.txt"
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
            (ROOT / "cmake-cache/compile_commands.json").read_text(encoding="utf-8")
        )
        entries = [
            entry for entry in compile_db
            if Path(entry["file"]).resolve() == DISPATCHER_SOURCE.resolve()
        ]
        if len(entries) != 1:
            raise RuntimeError(f"COMPILE_DATABASE_ENTRY_COUNT={len(entries)}")
        compiler, flags = compile_flags(entries[0], DISPATCHER_SOURCE)
        compiler_path = shutil.which(compiler) or compiler
        if not Path(compiler_path).is_file():
            raise RuntimeError(f"COMPILER_NOT_FOUND={compiler}")

        libraries = sorted((cls.vanetza_root / "lib").glob("libvanetza_*.a"))
        if not libraries:
            raise RuntimeError("VANETZA_STATIC_LIBRARIES_MISSING")
        core_candidates = sorted(
            (ROOT / "build/lib").glob("libns3*-core-default.so")
        )
        if len(core_candidates) != 1:
            raise RuntimeError(f"NS3_CORE_LIBRARY_COUNT={len(core_candidates)}")
        ns3_core = core_candidates[0]

        cls.tempdir = tempfile.TemporaryDirectory(prefix="v2x-crl-domain-")
        build_dir = Path(cls.tempdir.name)
        cls.binary = build_dir / "test_v3_crl_domain_runtime"
        objects = []

        for source in SOURCES:
            obj = build_dir / f"{source.stem}.o"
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
                text=True,
                capture_output=True,
                check=False,
            )
            if compiled.returncode != 0:
                raise RuntimeError(
                    "CRL_DOMAIN_COMPILE=FAIL\n"
                    f"Source: {source}\n"
                    f"STDOUT:\n{compiled.stdout}\nSTDERR:\n{compiled.stderr}"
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
            text=True,
            capture_output=True,
            check=False,
        )
        if linked.returncode != 0:
            raise RuntimeError(
                "CRL_DOMAIN_LINK=FAIL\n"
                f"STDOUT:\n{linked.stdout}\nSTDERR:\n{linked.stderr}"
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

    def test_four_domains_fail_closed_and_recover(self):
        with temporary_pki("vehicle-dual-aid") as vehicle:
            with temporary_pki("spatem-rsu") as spatem:
                with temporary_pki("cpm-rsu") as cpm:
                    with temporary_pki("vehicle-vam") as vam:
                        work = Path(self.tempdir.name) / "domain-work"
                        result = subprocess.run(
                            [
                                str(self.binary),
                                str(vehicle),
                                str(spatem),
                                str(cpm),
                                str(vam),
                                str(work),
                            ],
                            cwd=ROOT,
                            env=self.env,
                            text=True,
                            capture_output=True,
                            check=False,
                            timeout=90,
                        )
        output = result.stdout + result.stderr
        self.assertEqual(result.returncode, 0, output)
        markers = ["CRL_DOMAIN_RUNTIME=PASS"]
        for domain in ("vehicle", "spatem", "cpm", "vam"):
            for case in (
                "MISSING_CLOSED",
                "RECOVERED",
                "EXPIRED_CLOSED",
                "REFRESH_RECOVERED",
            ):
                markers.append(f"CRL_DOMAIN_{domain}_{case}=PASS")
        lines = output.splitlines()
        for marker in markers:
            self.assertEqual(lines.count(marker), 1, output)


if __name__ == "__main__":
    unittest.main(verbosity=2)
