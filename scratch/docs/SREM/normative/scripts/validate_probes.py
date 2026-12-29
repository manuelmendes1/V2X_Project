#!/usr/bin/env python3
"""Validate the SREM TS 103 301 V2.3.1 probe outputs.

The validator checks the expected UPER vectors, positive round-trip markers,
negative conformance rejections, accepted controls, and separately reported
runtime gaps.  A non-zero exit status means at least one expectation failed.
"""

from __future__ import annotations

import argparse
import sys
from pathlib import Path


EXPECTED_POSITIVE_CASES = [
    "minimal",
    "root_optionals",
    "ocit_extension",
    "provider_extension",
    "both_extensions",
    "regional_addGrpC",
    "combined",
]

EXPECTED_INVALID_SCALARS = 13

EXPECTED_NEGATIVE_ACCEPTED = [
    "COUNTRY_CODE_10_BITS_ROUNDTRIP=PASS",
    "REGIONAL_COUNT_ROUNDTRIP=PASS:1",
    "REGIONAL_COUNT_ROUNDTRIP=PASS:4",
    "SIGNAL_LIST_ROUNDTRIP=PASS:1",
    "SIGNAL_LIST_ROUNDTRIP=PASS:32",
]

EXPECTED_NEGATIVE_REJECTIONS = [
    "REGIONAL_COUNT_UPER_REJECTION=PASS:0",
    "REGIONAL_COUNT_UPER_REJECTION=PASS:5",
    "SIGNAL_LIST_UPER_REJECTION=PASS:0",
    "SIGNAL_LIST_UPER_REJECTION=PASS:33",
]

EXPECTED_ENUM_GAPS = [
    "ENUM_EXTENSION_RUNTIME_GAP=BatteryStatus_EXTENSION_4:CONSTRAINT=REJECT:UPER=REJECT",
    "ENUM_EXTENSION_RUNTIME_GAP=PriorityRequestType_EXTENSION_4:CONSTRAINT=REJECT:UPER=REJECT",
]


def parse_expected_vectors(path: Path) -> dict[str, str]:
    vectors: dict[str, str] = {}
    for line in path.read_text().splitlines():
        line = line.strip()
        if not line or not line.startswith("VECTOR "):
            continue
        name, value = line[len("VECTOR ") :].split("=", 1)
        vectors[name] = value.lower()
    return vectors


def parse_actual_vectors(text: str) -> dict[str, str]:
    vectors: dict[str, str] = {}
    for line in text.splitlines():
        if line.startswith("VECTOR ") and "=" in line:
            name, value = line[len("VECTOR ") :].split("=", 1)
            vectors[name] = value.lower()
    return vectors


def scalar_value(text: str, key: str) -> str | None:
    prefix = key + "="
    for line in text.splitlines():
        if line.startswith(prefix):
            return line[len(prefix) :]
    return None


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--positive", required=True, type=Path)
    parser.add_argument("--negative", required=True, type=Path)
    parser.add_argument("--expected-vectors", required=True, type=Path)
    args = parser.parse_args()

    failures: list[str] = []
    positive = args.positive.read_text(errors="replace")
    negative = args.negative.read_text(errors="replace")

    expected_vectors = parse_expected_vectors(args.expected_vectors)
    actual_vectors = parse_actual_vectors(positive)

    if set(expected_vectors) != set(EXPECTED_POSITIVE_CASES):
        failures.append("EXPECTED_VECTOR_FILE_CASE_SET_MISMATCH")
    if set(actual_vectors) != set(expected_vectors):
        failures.append(
            "POSITIVE_VECTOR_CASE_SET_MISMATCH missing="
            f"{sorted(set(expected_vectors) - set(actual_vectors))} "
            f"unexpected={sorted(set(actual_vectors) - set(expected_vectors))}"
        )

    matched = 0
    for name in EXPECTED_POSITIVE_CASES:
        expected = expected_vectors.get(name)
        actual = actual_vectors.get(name)
        if expected is not None and actual == expected:
            matched += 1
        else:
            failures.append(
                f"POSITIVE_VECTOR_MISMATCH {name} expected={expected} "
                f"actual={actual}"
            )
        if f"ROUNDTRIP_{name}=PASS" not in positive.splitlines():
            failures.append(f"POSITIVE_ROUNDTRIP_MISSING {name}")

    source_constraints = positive.count("CONSTRAINTS_SOURCE=PASS")
    decoded_constraints = positive.count("CONSTRAINTS_DECODED=PASS")
    if source_constraints != len(EXPECTED_POSITIVE_CASES):
        failures.append(
            f"POSITIVE_SOURCE_CONSTRAINTS={source_constraints}"
        )
    if decoded_constraints != len(EXPECTED_POSITIVE_CASES):
        failures.append(
            f"POSITIVE_DECODED_CONSTRAINTS={decoded_constraints}"
        )
    if scalar_value(positive, "REQUESTOR_DESCRIPTION_FAILURES") != "0":
        failures.append("POSITIVE_FAILURES_NOT_ZERO")
    if scalar_value(positive, "REQUESTOR_DESCRIPTION_UPER") != "PASS":
        failures.append("POSITIVE_MARKER_NOT_PASS")

    invalid_passes = [
        line for line in negative.splitlines()
        if line.startswith("INVALID_SCALAR_EXPECTATION=PASS:")
    ]
    invalid_failures = [
        line for line in negative.splitlines()
        if line.startswith("INVALID_SCALAR_EXPECTATION=FAIL")
    ]
    if len(invalid_passes) != EXPECTED_INVALID_SCALARS:
        failures.append(
            f"NEGATIVE_INVALID_SCALAR_PASSES={len(invalid_passes)} "
            f"expected={EXPECTED_INVALID_SCALARS}"
        )
    if invalid_failures:
        failures.append(
            f"NEGATIVE_INVALID_SCALAR_FAILURES={len(invalid_failures)}"
        )

    for marker in EXPECTED_NEGATIVE_ACCEPTED:
        if marker not in negative.splitlines():
            failures.append(f"NEGATIVE_EXPECTED_ACCEPTANCE_MISSING {marker}")
    for marker in EXPECTED_NEGATIVE_REJECTIONS:
        if marker not in negative.splitlines():
            failures.append(f"NEGATIVE_EXPECTED_REJECTION_MISSING {marker}")

    enum_gap_lines = [
        line for line in negative.splitlines()
        if line.startswith("ENUM_EXTENSION_RUNTIME_GAP=")
    ]
    if sorted(enum_gap_lines) != sorted(EXPECTED_ENUM_GAPS):
        failures.append(
            "ENUM_EXTENSION_RUNTIME_GAP_SET_MISMATCH "
            f"actual={sorted(enum_gap_lines)}"
        )
    if scalar_value(negative, "ENUM_EXTENSION_RUNTIME_GAPS") != str(
        len(EXPECTED_ENUM_GAPS)
    ):
        failures.append("ENUM_EXTENSION_RUNTIME_GAPS_VALUE_MISMATCH")
    if scalar_value(negative, "ENUM_EXTENSION_FAILURES") != "0":
        failures.append("ENUM_EXTENSION_FAILURES_NOT_ZERO")

    cardinality_gap_lines = [
        line for line in negative.splitlines()
        if line.startswith("RUNTIME_CARDINALITY_GAP_CANDIDATE=")
    ]
    cardinality_gaps_value = scalar_value(
        negative, "RUNTIME_CARDINALITY_GAPS"
    )
    if cardinality_gaps_value != str(len(cardinality_gap_lines)):
        failures.append(
            "RUNTIME_CARDINALITY_GAPS_COUNT_MISMATCH "
            f"reported={cardinality_gaps_value} "
            f"lines={len(cardinality_gap_lines)}"
        )

    if scalar_value(negative, "CARDINALITY_UPER_FAILURES") != "0":
        failures.append("CARDINALITY_UPER_FAILURES_NOT_ZERO")
    if scalar_value(negative, "NEGATIVE_CONFORMANCE_FAILURES") != "0":
        failures.append("NEGATIVE_CONFORMANCE_FAILURES_NOT_ZERO")
    if scalar_value(negative, "NEGATIVE_CONFORMANCE") != "PASS":
        failures.append("NEGATIVE_CONFORMANCE_NOT_PASS")

    lines = [
        "SREM_NORMATIVE_PROBE_VALIDATION",
        f"POSITIVE_VECTOR_CASES={len(EXPECTED_POSITIVE_CASES)}",
        f"POSITIVE_VECTOR_MATCHES={matched}",
        f"POSITIVE_CONSTRAINTS_SOURCE={source_constraints}",
        f"POSITIVE_CONSTRAINTS_DECODED={decoded_constraints}",
        "SREM_REQUESTOR_DESCRIPTION_UPER=PASS"
        if not any(
            f.startswith(("POSITIVE", "EXPECTED_VECTOR"))
            for f in failures
        )
        else "SREM_REQUESTOR_DESCRIPTION_UPER=FAIL",
        f"NEGATIVE_INVALID_SCALARS={len(invalid_passes)}",
        f"NEGATIVE_INVALID_SCALAR_FAILURES={len(invalid_failures)}",
        f"ENUM_EXTENSION_RUNTIME_GAPS={len(enum_gap_lines)}",
        f"RUNTIME_CARDINALITY_GAPS={len(cardinality_gap_lines)}",
        "NEGATIVE_CONFORMANCE_FAILURES="
        + (scalar_value(negative, "NEGATIVE_CONFORMANCE_FAILURES") or "MISSING"),
        "SREM_NEGATIVE_CONFORMANCE="
        + ("PASS" if scalar_value(negative, "NEGATIVE_CONFORMANCE") == "PASS" and scalar_value(negative, "NEGATIVE_CONFORMANCE_FAILURES") == "0" else "FAIL"),
    ]
    for line in cardinality_gap_lines:
        lines.append("OBSERVED_" + line)
    if failures:
        lines.append(f"PROBE_VALIDATION_FAILURES={len(failures)}")
        lines.extend("FAILURE=" + item for item in failures)
        lines.append("SREM_PROBE_VALIDATION=FAIL")
    else:
        lines.append("PROBE_VALIDATION_FAILURES=0")
        lines.append("SREM_PROBE_VALIDATION=PASS")

    print("\n".join(lines))
    return 1 if failures else 0


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except SystemExit:
        raise
    except Exception as exc:
        print(f"PROBE_VALIDATION_ERROR={type(exc).__name__}:{exc}")
        raise SystemExit(2)
