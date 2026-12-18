import argparse
import hashlib
import json
import os
import shlex
import shutil
import stat
import subprocess
import tempfile
from pathlib import Path


ROOT = Path(__file__).resolve().parents[4]

GENERATOR_SOURCE = (
    ROOT / "scratch/test/Red/Security/v3_crl_live_generator.cc"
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


def run_checked(command, cwd, env=None):
    result = subprocess.run(
        command,
        cwd=cwd,
        env=env,
        capture_output=True,
        text=True,
        check=False,
    )

    if result.stdout:
        print(result.stdout, end="", flush=True)

    if result.stderr:
        print(result.stderr, end="", flush=True)

    if result.returncode != 0:
        raise RuntimeError(
            f"COMMAND_FAILED rc={result.returncode}: "
            f"{' '.join(map(str, command))}"
        )


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--output-dir", required=True, type=Path)
    parser.add_argument(
        "--vehicle-pki-run-dir",
        required=True,
        type=Path,
        help="Vehicle V3 PKI issuance run directory",
    )
    parser.add_argument(
        "--spatem-pki-run-dir",
        required=True,
        type=Path,
        help="SPATEM RSU V3 PKI issuance run directory",
    )
    parser.add_argument(
        "--validity-seconds",
        type=int,
        default=86400,
    )
    args = parser.parse_args()

    if not 1200 <= args.validity_seconds <= 31536000:
        raise RuntimeError("VALIDITY_SECONDS_OUT_OF_RANGE")

    vehicle_run = args.vehicle_pki_run_dir.expanduser().resolve()
    spatem_run = args.spatem_pki_run_dir.expanduser().resolve()

    if not vehicle_run.is_dir():
        raise RuntimeError(
            f"VEHICLE_PKI_RUN_DIR_NOT_FOUND={vehicle_run}"
        )

    if not spatem_run.is_dir():
        raise RuntimeError(
            f"SPATEM_PKI_RUN_DIR_NOT_FOUND={spatem_run}"
        )

    vehicle_root_cert = (
        vehicle_run / "certificate-chain/root.cert"
    )
    vehicle_root_key = (
        vehicle_run / "authorities/root/root.pem"
    )
    vehicle_aa_cert = (
        vehicle_run / "certificate-chain/aa.cert"
    )

    spatem_root_cert = (
        spatem_run / "ns3-runtime/spatem-root.cert"
    )
    spatem_root_key = (
        spatem_run / "authorities/root/root.pem"
    )
    spatem_aa_cert = (
        spatem_run / "ns3-runtime/spatem-aa.cert"
    )

    output_dir = args.output_dir.expanduser()

    if output_dir.is_symlink():
        raise RuntimeError("OUTPUT_DIRECTORY_MUST_NOT_BE_A_SYMLINK")

    output_dir.mkdir(parents=True, exist_ok=True, mode=0o700)
    output_dir = output_dir.resolve()

    if any(output_dir.iterdir()):
        raise RuntimeError(f"OUTPUT_DIRECTORY_NOT_EMPTY={output_dir}")

    required = [
        GENERATOR_SOURCE,
        LOADER_SOURCE,
        PATH_VALIDATOR_SOURCE,
        vehicle_root_cert,
        vehicle_root_key,
        vehicle_aa_cert,
        spatem_root_cert,
        spatem_root_key,
        spatem_aa_cert,
    ]

    for path in required:
        if not path.is_file():
            raise RuntimeError(f"REQUIRED_FILE_MISSING={path}")

    for key_path in (vehicle_root_key, spatem_root_key):
        mode = stat.S_IMODE(key_path.stat().st_mode)

        if mode & 0o077:
            raise RuntimeError(
                f"ROOT_PRIVATE_KEY_PERMISSIONS_INVALID "
                f"path={key_path} mode={oct(mode)}"
            )

    cache = ROOT / "cmake-cache/CMakeCache.txt"
    compile_db_path = ROOT / "cmake-cache/compile_commands.json"

    vanetza_root = Path(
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
        (vanetza_root / "lib").glob("libvanetza_*.a")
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

    with tempfile.TemporaryDirectory(
        prefix="v3-crl-live-build-"
    ) as temporary:
        build_dir = Path(temporary)
        objects = []

        sources = [
            GENERATOR_SOURCE,
            LOADER_SOURCE,
            PATH_VALIDATOR_SOURCE,
        ]

        for source in sources:
            obj = build_dir / f"{source.stem}.o"

            command = [
                compiler_path,
                *flags,
                "-c",
                str(source),
                "-o",
                str(obj),
            ]

            run_checked(command, ROOT)
            objects.append(obj)

        binary = build_dir / "v3_crl_live_generator"

        link_command = [
            compiler_path,
            *(str(obj) for obj in objects),
            f"-L{vanetza_root / 'lib'}",
            f"-Wl,-rpath,{vanetza_root / 'lib'}",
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
            str(binary),
        ]

        run_checked(link_command, ROOT)
        print("CRL_LIVE_COMPILE_LINK=PASS", flush=True)

        env = os.environ.copy()
        runtime_paths = [
            str(vanetza_root / "lib"),
            str(geographiclib.parent),
            str(cryptopp.parent),
            str(ns3_core.parent),
        ]

        previous = env.get("LD_LIBRARY_PATH", "")
        if previous:
            runtime_paths.append(previous)

        env["LD_LIBRARY_PATH"] = ":".join(runtime_paths)

        command = [
            str(binary),
            str(vehicle_root_cert),
            str(vehicle_root_key),
            str(vehicle_aa_cert),
            str(spatem_root_cert),
            str(spatem_root_key),
            str(spatem_aa_cert),
            str(output_dir),
            str(args.validity_seconds),
        ]

        run_checked(command, ROOT, env)

    expected_files = {
        "vehicle": output_dir / "vehicle/revocation/crl.oer",
        "spatem": output_dir / "spatem/revocation/crl.oer",
    }

    for label, path in expected_files.items():
        if not path.is_file() or path.stat().st_size == 0:
            raise RuntimeError(f"CRL_LIVE_FILE_MISSING label={label}")

        digest = hashlib.sha256(path.read_bytes()).hexdigest()

        print(
            f"CRL_LIVE_ARTIFACT DOMAIN={label} "
            f"SIZE={path.stat().st_size} SHA256={digest}",
            flush=True,
        )

    print(f"CRL_LIVE_OUTPUT_ROOT={output_dir}", flush=True)
    print("CRL_LIVE_RUNNER=PASS", flush=True)


if __name__ == "__main__":
    main()
