#!/usr/bin/env python3
"""Collect reproducible SREM TS 103 301 V2.3.1 generation/probe evidence.

The script intentionally copies the asn1c binary and skeleton directory into
the work directory and invokes them through relative paths, so generated
headers, compiler diagnostics, and runtime logs do not contain home paths.
"""

from __future__ import annotations

import argparse
import hashlib
import os
import re
import shutil
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

EXPECTED_ASN1C_SHA256 = (
    "5255c65ce40345b7524641ee66a8860ad308441a94d7713a84f83ee4623fcd96"
)
INPUT_ORDER = [
    "ETSI-ITS-CDD.asn",
    "DSRC.asn",
    "DSRC-region.asn",
    "DSRC-addgrp-C.asn",
    "SREM-PDU-Descriptions.asn",
]
PROBES = [
    "requestor_description_uper_probe.c",
    "negative_conformance_probe.c",
]
EXPECTED_PROBES = "expected_requestor_description_vectors.txt"
HOME_PATH_MARKER = "/" + "home" + "/"

SCRIPT_PATH = Path(__file__).resolve()
NORMATIVE_DIR = SCRIPT_PATH.parents[1]
REPO_ROOT = SCRIPT_PATH.parents[5]


def sha256(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def run_command(
    command: list[str],
    cwd: Path,
    env: dict[str, str] | None = None,
) -> subprocess.CompletedProcess[str]:
    return subprocess.run(
        command,
        cwd=str(cwd),
        text=True,
        capture_output=True,
        check=False,
        env=env,
    )


def combined_output(result: subprocess.CompletedProcess[str]) -> str:
    return result.stdout + result.stderr


def check_no_home_paths(paths: list[Path], failures: list[str]) -> None:
    for path in paths:
        if not path.is_file() or path.suffix in {".o", ".a"}:
            continue
        try:
            text = path.read_text(errors="ignore")
        except OSError:
            continue
        if HOME_PATH_MARKER in text:
            failures.append(f"HOME_PATH_FOUND={path.name}")


def compile_entries(
    entries: list[tuple[str, str]],
    work_dir: Path,
) -> tuple[list[tuple[str, str, int, str]], int]:
    def compile_one(entry: tuple[str, str]) -> tuple[str, str, int, str]:
        source, obj = entry
        command = [
            "gcc",
            "-O2",
            "-Inormalized",
            "-Itoolchain/skeletons",
            "-c",
            source,
            "-o",
            obj,
        ]
        result = run_command(command, work_dir)
        return source, obj, result.returncode, combined_output(result)

    with ThreadPoolExecutor(max_workers=int(os.environ.get("SREM_JOBS", "8"))) as pool:
        results = list(pool.map(compile_one, entries))
    return results, sum(1 for _, _, rc, _ in results if rc != 0)


def write_compile_log(
    path: Path,
    generated: list[tuple[str, str, int, str]],
    skeletons: list[tuple[str, str, int, str]],
    probes: list[tuple[str, str, int, str]],
) -> tuple[int, int]:
    warning_count = 0
    lines: list[str] = []
    for title, section in [
        ("===== GENERATED C COMPILATION =====", generated),
        ("===== SKELETON C COMPILATION =====", skeletons),
        ("===== PROBE C COMPILATION =====", probes),
    ]:
        lines.append(title)
        for source, obj, rc, output in section:
            lines.append(f"COMPILE {source} -> {obj} RC={rc}")
            if output:
                warning_count += output.count("warning:")
                lines.append(output.rstrip("\n"))
        lines.append("")
    path.write_text("\n".join(lines).rstrip("\n") + "\n")
    errors = sum(1 for section in (generated, skeletons, probes) for _, _, rc, _ in section if rc != 0)
    return warning_count, errors


def write_manifest(path: Path, root: Path, files: list[Path]) -> None:
    lines = []
    for file_path in sorted(files, key=lambda item: item.as_posix()):
        if not file_path.is_file():
            continue
        relative = file_path.relative_to(root).as_posix()
        lines.append(f"{sha256(file_path)}  {relative}")
    path.write_text("\n".join(lines) + "\n")


def c_identical(
    raw_c: list[Path], normalized_dir: Path, failures: list[str]
) -> bool:
    identical = True
    for source in raw_c:
        normalized_source = normalized_dir / source.name
        try:
            if not source.is_file() or not normalized_source.is_file():
                identical = False
                continue
            if source.read_bytes() != normalized_source.read_bytes():
                identical = False
        except OSError:
            identical = False

    if not identical and "C_SOURCE_BYTES_CHANGED_BY_NORMALIZATION" not in failures:
        failures.append("C_SOURCE_BYTES_CHANGED_BY_NORMALIZATION")
    return identical


def read_asn1c_version(header_path: Path, failures: list[str]) -> str:
    if not header_path.is_file():
        failures.append("REQUESTORDESCRIPTION_HEADER_MISSING")
        return "UNKNOWN"
    try:
        first_header = header_path.read_text(errors="replace")
    except OSError:
        failures.append(f"REQUESTORDESCRIPTION_HEADER_READ_FAILED={header_path.name}")
        return "UNKNOWN"

    version_match = re.search(r"Generated by ([^(]+?)\s+\(", first_header)
    return version_match.group(1).strip() if version_match else "UNKNOWN"


def create_evidence_staging_dir(evidence_dir: Path) -> Path:
    evidence_dir.parent.mkdir(parents=True, exist_ok=True)
    return Path(
        tempfile.mkdtemp(
            prefix=f".{evidence_dir.name}.staging-",
            dir=evidence_dir.parent,
        )
    )


def preserve_failed_evidence(staging_dir: Path, evidence_dir: Path) -> Path:
    failed_root = Path(
        tempfile.mkdtemp(
            prefix=f".{evidence_dir.name}.failed-",
            dir=evidence_dir.parent,
        )
    )
    failed_dir = failed_root / "evidence"
    try:
        os.replace(staging_dir, failed_dir)
    except Exception:
        failed_root.rmdir()
        raise
    return failed_dir


def publish_evidence(staging_dir: Path, evidence_dir: Path) -> None:
    backup_root = None
    backup_dir = None
    if evidence_dir.exists() or evidence_dir.is_symlink():
        backup_root = Path(
            tempfile.mkdtemp(
                prefix=f".{evidence_dir.name}.backup-",
                dir=evidence_dir.parent,
            )
        )
        backup_dir = backup_root / "previous"
        try:
            os.replace(evidence_dir, backup_dir)
        except Exception:
            backup_root.rmdir()
            raise

    try:
        os.replace(staging_dir, evidence_dir)
    except Exception:
        if (
            backup_dir is not None
            and (backup_dir.exists() or backup_dir.is_symlink())
            and not evidence_dir.exists()
        ):
            os.replace(backup_dir, evidence_dir)
            backup_root.rmdir()
        raise

    # Publication succeeded. Cleanup of the old snapshot is best-effort and
    # must not turn a successful publish into a reported failed run.
    if backup_root is not None:
        shutil.rmtree(backup_root, ignore_errors=True)


def run_built_binary(binary_name: str, work_dir: Path) -> subprocess.CompletedProcess[str]:
    command = [f"./build/{binary_name}"]
    binary_path = work_dir / "build" / binary_name
    if not binary_path.is_file():
        return subprocess.CompletedProcess(
            command,
            127,
            "",
            f"EXECUTABLE_MISSING={binary_name}\n",
        )
    return run_command(command, work_dir)


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--asn1c", required=True, type=Path)
    parser.add_argument("--skeletons", required=True, type=Path)
    parser.add_argument(
        "--work-dir",
        type=Path,
        default=Path("/tmp/opencode/srem-v231-gate-20261228"),
    )
    parser.add_argument(
        "--evidence-dir",
        type=Path,
        default=NORMATIVE_DIR / "evidence",
    )
    parser.add_argument("--jobs", type=int, default=8)
    args = parser.parse_args()

    work_dir = args.work_dir.resolve()
    target_evidence_dir = args.evidence_dir.resolve()
    failures: list[str] = []

    if not args.asn1c.is_file():
        print(f"ASN1C_MISSING={args.asn1c}", file=sys.stderr)
        return 2
    if sha256(args.asn1c) != EXPECTED_ASN1C_SHA256:
        print("ASN1C_HASH_MISMATCH", file=sys.stderr)
        return 2
    if not args.skeletons.is_dir():
        print(f"SKELETONS_MISSING={args.skeletons}", file=sys.stderr)
        return 2

    if (
        work_dir == target_evidence_dir
        or work_dir in target_evidence_dir.parents
        or target_evidence_dir in work_dir.parents
    ):
        print("WORK_AND_EVIDENCE_DIRECTORIES_OVERLAP", file=sys.stderr)
        return 2

    os.environ["SREM_JOBS"] = str(max(1, args.jobs))

    if work_dir.exists():
        shutil.rmtree(work_dir)
    work_dir.mkdir(parents=True)
    evidence_dir = create_evidence_staging_dir(target_evidence_dir)

    (work_dir / "inputs").mkdir()
    (work_dir / "toolchain").mkdir()
    (work_dir / "probes").mkdir()
    (work_dir / "raw").mkdir()
    (work_dir / "build" / "generated").mkdir(parents=True)
    (work_dir / "build" / "skeletons").mkdir(parents=True)
    (work_dir / "build" / "probes").mkdir(parents=True)

    shutil.copyfile(args.asn1c, work_dir / "toolchain" / "asn1c")
    (work_dir / "toolchain" / "asn1c").chmod(0o755)
    shutil.copytree(args.skeletons, work_dir / "toolchain" / "skeletons")

    for name in INPUT_ORDER:
        shutil.copyfile(
            NORMATIVE_DIR / "v231" / name,
            work_dir / "inputs" / name,
        )
    for name in [*PROBES, EXPECTED_PROBES]:
        shutil.copyfile(
            NORMATIVE_DIR / "probes" / name,
            work_dir / "probes" / name,
        )

    asn1c_command = [
        "./toolchain/asn1c",
        "-fcompound-names",
        "-fincludes-quoted",
        "-no-gen-example",
        "-gen-UPER",
        "-R",
        "-S",
        "toolchain/skeletons",
        "-D",
        "raw",
        *[f"inputs/{name}" for name in INPUT_ORDER],
    ]
    generation = run_command(asn1c_command, work_dir)
    (evidence_dir / "generation.txt").write_text(combined_output(generation))
    if generation.returncode != 0:
        failures.append(f"GENERATION_RC={generation.returncode}")

    raw_c = sorted((work_dir / "raw").glob("*.c"))
    raw_h = sorted((work_dir / "raw").glob("*.h"))
    if len(raw_c) != 547 or len(raw_h) != 548:
        failures.append(
            f"RAW_COUNTS C={len(raw_c)} H={len(raw_h)}"
        )

    normalization = run_command(
        [
            sys.executable,
            str(NORMATIVE_DIR / "scripts" / "normalize_headers.py"),
            "--input",
            "raw",
            "--output",
            "normalized",
        ],
        work_dir,
    )
    (evidence_dir / "normalization.txt").write_text(combined_output(normalization))
    if normalization.returncode != 0:
        failures.append(f"NORMALIZATION_RC={normalization.returncode}")

    normalized_dir = work_dir / "normalized"
    normalized_c = sorted(normalized_dir.glob("*.c")) if normalized_dir.is_dir() else []
    normalized_h = sorted(normalized_dir.glob("*.h")) if normalized_dir.is_dir() else []
    if len(normalized_c) != 547 or len(normalized_h) != 550:
        failures.append(
            f"NORMALIZED_COUNTS C={len(normalized_c)} H={len(normalized_h)}"
        )
    c_sources_identical = c_identical(raw_c, normalized_dir, failures)

    skeleton_sources = sorted(
        source
        for source in (work_dir / "toolchain" / "skeletons").glob("*.c")
        if source.name != "converter-example.c"
    )
    generated_entries = [
        (
            f"normalized/{source.name}",
            f"build/generated/generated_{source.stem}.o",
        )
        for source in normalized_c
    ]
    skeleton_entries = [
        (
            f"toolchain/skeletons/{source.name}",
            f"build/skeletons/skeleton_{source.stem}.o",
        )
        for source in skeleton_sources
    ]
    probe_entries = [
        (
            f"probes/{name}",
            f"build/probes/{Path(name).stem}.o",
        )
        for name in PROBES
    ]

    generated_results, generated_errors = compile_entries(generated_entries, work_dir)
    skeleton_results, skeleton_errors = compile_entries(skeleton_entries, work_dir)
    probe_results, probe_errors = compile_entries(probe_entries, work_dir)
    warnings, compile_errors = write_compile_log(
        evidence_dir / "compile.txt",
        generated_results,
        skeleton_results,
        probe_results,
    )
    if compile_errors != 0:
        failures.append(
            f"COMPILE_ERRORS generated={generated_errors} "
            f"skeletons={skeleton_errors} probes={probe_errors}"
        )

    generated_and_skeleton_objects = sorted(
        [
            work_dir / "build" / "generated" / f"generated_{source.stem}.o"
            for source in normalized_c
        ]
        + [
            work_dir / "build" / "skeletons" / f"skeleton_{source.stem}.o"
            for source in skeleton_sources
        ]
    )
    probe_object_files = sorted(
        work_dir / "build" / "probes" / f"{Path(name).stem}.o"
        for name in PROBES
    )
    object_files = sorted(generated_and_skeleton_objects + probe_object_files)
    response_file = work_dir / "build" / "objects.rsp"
    response_file.write_text(
        "\n".join(
            path.relative_to(work_dir).as_posix()
            for path in generated_and_skeleton_objects
        )
        + "\n"
    )

    link_lines: list[str] = []
    binaries: list[str] = []
    for probe_name in PROBES:
        stem = Path(probe_name).stem
        binary_name = (
            "requestor_description_uper_probe"
            if stem == "requestor_description_uper_probe"
            else "negative_conformance_probe"
        )
        binary_path = work_dir / "build" / binary_name
        command = [
            "gcc",
            "-O2",
            f"build/probes/{stem}.o",
            "@build/objects.rsp",
            "-lm",
            "-o",
            f"build/{binary_name}",
        ]
        result = run_command(command, work_dir)
        link_lines.append(
            f"LINK {' '.join(command)} RC={result.returncode}"
        )
        if combined_output(result):
            link_lines.append(combined_output(result).rstrip("\n"))
        if result.returncode != 0:
            failures.append(f"LINK_FAILED={binary_name}")
        binaries.append(binary_name)
    (evidence_dir / "link.txt").write_text("\n".join(link_lines) + "\n")

    positive_runtime = run_built_binary("requestor_description_uper_probe", work_dir)
    (evidence_dir / "positive_probe_runtime.txt").write_text(
        combined_output(positive_runtime)
    )
    if positive_runtime.returncode != 0:
        failures.append(
            f"POSITIVE_PROBE_RC={positive_runtime.returncode}"
        )

    negative_runtime = run_built_binary("negative_conformance_probe", work_dir)
    (evidence_dir / "negative_probe_runtime.txt").write_text(
        combined_output(negative_runtime)
    )
    if negative_runtime.returncode != 0:
        failures.append(
            f"NEGATIVE_PROBE_RC={negative_runtime.returncode}"
        )

    validation = run_command(
        [
            sys.executable,
            str(NORMATIVE_DIR / "scripts" / "validate_probes.py"),
            "--positive",
            "positive_probe_runtime.txt",
            "--negative",
            "negative_probe_runtime.txt",
            "--expected-vectors",
            os.path.relpath(
                work_dir / "probes" / EXPECTED_PROBES,
                evidence_dir,
            ),
        ],
        evidence_dir,
    )
    (evidence_dir / "probe_validation.txt").write_text(
        combined_output(validation)
    )
    if validation.returncode != 0:
        failures.append(f"PROBE_VALIDATION_RC={validation.returncode}")

    audit = run_command(
        [
            sys.executable,
            str(NORMATIVE_DIR / "scripts" / "audit_asn1.py"),
            "--normative-root",
            str(NORMATIVE_DIR),
        ],
        work_dir,
    )
    (evidence_dir / "asn1_audit.txt").write_text(combined_output(audit))
    if audit.returncode != 0:
        failures.append(f"ASN1_AUDIT_RC={audit.returncode}")

    write_manifest(
        evidence_dir / "inputs.sha256",
        work_dir,
        [work_dir / "inputs" / name for name in INPUT_ORDER],
    )
    skeleton_files = sorted(
        path
        for path in (work_dir / "toolchain" / "skeletons").rglob("*")
        if path.is_file()
    )
    write_manifest(
        evidence_dir / "toolchain.sha256",
        work_dir,
        [work_dir / "toolchain" / "asn1c", *skeleton_files],
    )
    write_manifest(
        evidence_dir / "object_manifest.sha256",
        work_dir,
        object_files,
    )
    probe_repo_files = [
        NORMATIVE_DIR / "probes" / name for name in [*PROBES, EXPECTED_PROBES]
    ]
    write_manifest(
        evidence_dir / "probe_sources.sha256",
        REPO_ROOT,
        probe_repo_files,
    )
    write_manifest(
        evidence_dir / "binaries.sha256",
        work_dir,
        [work_dir / "build" / name for name in binaries],
    )

    asn1c_version = read_asn1c_version(
        work_dir / "raw" / "RequestorDescription.h", failures
    )
    gcc_version = run_command(["gcc", "--version"], work_dir).stdout.splitlines()[0]
    environment_lines = [
        "SREM_NORMATIVE_PROBE_ENVIRONMENT",
        f"ASN1C_VERSION={asn1c_version}",
        f"ASN1C_SHA256={sha256(work_dir / 'toolchain' / 'asn1c')}",
        f"SKELETON_FILES={len(skeleton_files)}",
        f"SKELETON_C_FILES={len(list((work_dir / 'toolchain' / 'skeletons').glob('*.c')))}",
        f"SKELETON_LINK_C_FILES={len(skeleton_sources)}",
        f"GCC_VERSION={gcc_version}",
        f"INPUT_ASN1_FILES={len(INPUT_ORDER)}",
        f"RAW_C_FILES={len(raw_c)}",
        f"RAW_H_FILES={len(raw_h)}",
        f"NORMALIZED_C_FILES={len(normalized_c)}",
        f"NORMALIZED_H_FILES={len(normalized_h)}",
        "C_SOURCES_BYTE_IDENTICAL=" + ("PASS" if c_sources_identical else "FAIL"),
        f"GENERATED_OBJECTS={len(generated_results)}",
        f"SKELETON_OBJECTS={len(skeleton_results)}",
        f"PROBE_OBJECTS={len(probe_results)}",
        f"COMPILE_WARNINGS={warnings}",
        f"COMPILE_ERRORS={compile_errors}",
        f"LINKED_BINARIES={len(binaries)}",
    ]

    evidence_files = sorted(
        path for path in evidence_dir.iterdir() if path.is_file()
    )
    check_no_home_paths(evidence_files, failures)
    check_no_home_paths(
        sorted((work_dir / "raw").glob("*")) + sorted((work_dir / "normalized").glob("*")),
        failures,
    )
    environment_lines.append(
        "HOME_PATH_SCAN=" + ("PASS" if not any("HOME_PATH" in f for f in failures) else "FAIL")
    )
    environment_lines.append(
        "SREM_NORMATIVE_PROBE_EVIDENCE=" + ("PASS" if not failures else "FAIL")
    )
    if failures:
        environment_lines.extend("FAILURE=" + item for item in failures)
    (evidence_dir / "environment.txt").write_text(
        "\n".join(environment_lines) + "\n"
    )

    if failures:
        failed_evidence_dir = preserve_failed_evidence(evidence_dir, target_evidence_dir)
        failure_marker = f"FAILED_EVIDENCE_DIR={failed_evidence_dir.as_posix()}"
        with (failed_evidence_dir / "environment.txt").open("a") as report:
            report.write(failure_marker + "\n")
        print("\n".join(environment_lines))
        print(failure_marker)
        return 1

    try:
        publish_evidence(evidence_dir, target_evidence_dir)
    except OSError as exc:
        failure_marker = f"EVIDENCE_PUBLISH_FAILED={exc}"
        with (evidence_dir / "environment.txt").open("a") as report:
            report.write(failure_marker + "\n")
        failed_evidence_dir = preserve_failed_evidence(evidence_dir, target_evidence_dir)
        failure_location = f"FAILED_EVIDENCE_DIR={failed_evidence_dir.as_posix()}"
        print(failure_marker, file=sys.stderr)
        print(failure_location, file=sys.stderr)
        return 1

    print("\n".join(environment_lines))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
