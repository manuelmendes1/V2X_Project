#!/usr/bin/env python3
"""Reproducible ASN.1 audit for the SREM TS 103 301 V2.1.1/V2.3.1 gate.

The script reads only the normative modules vendored in this repository
(relative to this file), checks their SHA-256 digests, extracts module
identifiers/imports/definitions, reports structural differences between the
V2.1.1 and V2.3.1 trees, and prints a deterministic report suitable for
versioned evidence.

It intentionally ignores comments and whitespace so only semantic ASN.1
differences are reported as changed definitions.
"""

from __future__ import annotations

import argparse
import hashlib
import re
import sys
from pathlib import Path

EXPECTED_HASHES = {
    # V2.1.1 baseline (Vanetza 26.02 / local ITS-Container model)
    "v211/TS103301v211-SREM.asn": "652bc65ced1c42c62d5c93d3959557b5457271c0c36419fcd78327d3b0081abf",
    "v211/TS102894-2v131-CDD.asn": "b9cf27ce23ac80061414d708301724aece3e9df759bbe7448a45f51807c224eb",
    "v211/ISO-TS-19091-DSRC.raw.asn": "6f485362b58219f3b2e6924e0b831a4a9525560b9bb47998d8968d09558c267c",
    "v211/ISO-TS-19091-REGION.raw.asn": "3e8a4c0ef07058fd9edb3ecde1b6e9d48b86c730272215339169dd2fbce410db",
    "v211/ISO-TS-19091-AddGrpC.raw.asn": "6592ef36315dd3f6dfef15406a9f18d5d05692bc6270592ee94ed5396b45f136",
    "v211/ISO-TS-19091-addgrp-C-2018.asn": "c0721da1fab4104fb3a6b4cb6c0d66133d4155c3d4bcb5bf5d6a34484bfb09d2",
    "v211/ISO-TS-19091-addgrp-C-2018.raw.asn": "2cd45b7bd19974a36281112d8bb944e1883f48d285436f98e5c3cc809d35d6e4",
    # V2.3.1 official ETSI release2_v2.3.1 artefacts
    "v231/SREM-PDU-Descriptions.asn": "8381a329ed5259679bacc1919b8de16976d057828217d04a10a3b6946aa59596",
    "v231/DSRC.asn": "c6c1de963ec43302da11aa491d8936d924e70a11f0d4732e23bcefde2e33339d",
    "v231/DSRC-region.asn": "55b2592f630a0104a2d03db7faebd387c50a4345471969585faafa621b67c55a",
    "v231/DSRC-addgrp-C.asn": "a5a97244c826797fc7dab4cf506a04fd1ec6a6369c31a9315b4d6ee5a4146da5",
    "v231/ETSI-ITS-CDD.asn": "5b256fd75281a1403d8c6293409d59096f946faefa784ff99461c98f2c7d72b6",
}

MODULE_PAIRS = [
    (
        "SREM",
        "v211/TS103301v211-SREM.asn",
        "v231/SREM-PDU-Descriptions.asn",
        {"ETSI-ITS-DSRC", "ETSI-ITS-CDD"},
    ),
    (
        "DSRC",
        "v211/ISO-TS-19091-DSRC.raw.asn",
        "v231/DSRC.asn",
        {"ETSI-ITS-CDD", "ETSI-ITS-DSRC-REGION"},
    ),
    (
        "CDD",
        "v211/TS102894-2v131-CDD.asn",
        "v231/ETSI-ITS-CDD.asn",
        set(),
    ),
    (
        "REGION",
        "v211/ISO-TS-19091-REGION.raw.asn",
        "v231/DSRC-region.asn",
        {"ETSI-ITS-DSRC", "ETSI-ITS-DSRC-AddGrpC"},
    ),
    (
        "AddGrpC",
        "v211/ISO-TS-19091-AddGrpC.raw.asn",
        "v231/DSRC-addgrp-C.asn",
        {"ETSI-ITS-DSRC", "ETSI-ITS-CDD"},
    ),
]

TOKEN_RE = re.compile(r"[A-Za-z][A-Za-z0-9-]*|\d+|\.\.\.|\.\.|[{}()\[\],;:.|^@!<>=+-]")
KIND_RE = re.compile(
    r"^(?:"
    r"ENUMERATED|SEQUENCE\s+OF|SEQUENCE|CHOICE|SET\s+OF|SET|INTEGER|"
    r"BIT\s+STRING|OCTET\s+STRING|CLASS|BOOLEAN|REAL|FLOAT|NULL|"
    r"OBJECT\s+IDENTIFIER|IA5String|UTF8String|NumericString|"
    r"PrintableString|VisibleString|GeneralString|BMPString|"
    r"UniversalString|TeletexString|VideotexString|GraphicString|"
    r"GeneralizedTime|UTCTime"
    r")\b"
)


def sha256(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def strip_comments(text: str) -> str:
    text = re.sub(
        r"/\*.*?\*/",
        lambda match: "\n" * match.group(0).count("\n"),
        text,
        flags=re.S,
    )
    return re.sub(r"--[^\n]*", "", text)


def normalize_tokens(text: str) -> str:
    return " ".join(TOKEN_RE.findall(text))


def normalize_oid(text: str) -> str:
    return " ".join(text.split())


def split_top_level(body: str) -> list[str]:
    parts: list[str] = []
    current: list[str] = []
    depth_round = 0
    depth_brace = 0
    depth_bracket = 0
    in_string = False
    escape = False
    for ch in body:
        if in_string:
            current.append(ch)
            if escape:
                escape = False
            elif ch == "\\":
                escape = True
            elif ch == '"':
                in_string = False
            continue
        if ch == '"':
            in_string = True
            current.append(ch)
            continue
        if ch == "(":
            depth_round += 1
        elif ch == ")":
            depth_round -= 1
        elif ch == "{":
            depth_brace += 1
        elif ch == "}":
            depth_brace -= 1
        elif ch == "[":
            depth_bracket += 1
        elif ch == "]":
            depth_bracket -= 1
        if (
            ch == ","
            and depth_round == 0
            and depth_brace == 0
            and depth_bracket == 0
        ):
            parts.append("".join(current).strip())
            current = []
        else:
            current.append(ch)
    tail = "".join(current).strip()
    if tail:
        parts.append(tail)
    return parts


def find_balanced(text: str, start: int, open_ch: str, close_ch: str) -> tuple[str, int]:
    if start >= len(text) or text[start] != open_ch:
        raise ValueError("balanced block does not start with opener")
    depth = 0
    in_string = False
    escape = False
    for index in range(start, len(text)):
        ch = text[index]
        if in_string:
            if escape:
                escape = False
            elif ch == "\\":
                escape = True
            elif ch == '"':
                in_string = False
            continue
        if ch == '"':
            in_string = True
            continue
        if ch == open_ch:
            depth += 1
        elif ch == close_ch:
            depth -= 1
            if depth == 0:
                return text[start + 1 : index], index
    raise ValueError("unbalanced block")


def parse_imports(text: str) -> list[tuple[str, str, str]]:
    stripped = strip_comments(text)
    match = re.search(r"\bIMPORTS\b(.*?);", stripped, re.S)
    if not match:
        return []
    body = match.group(1)
    imports: list[tuple[str, str, str]] = []
    pattern = re.compile(
        r"([^;]*?)FROM\s+([A-Za-z][A-Za-z0-9-]*)\s*\{([^{}]*)\}\s*"
        r"(?:WITH\s+SUCCESSORS)?",
        re.S,
    )
    for item in pattern.finditer(body):
        symbols = [s.strip() for s in re.split(r"[\s,]+", item.group(1).strip()) if s.strip()]
        imports.append(
            (
                item.group(2),
                normalize_oid(item.group(3)),
                ",".join(symbols),
            )
        )
    return imports


def parse_header(text: str) -> tuple[str, str, str]:
    stripped = strip_comments(text)
    def_match = re.search(r"\bDEFINITIONS\b", stripped)
    if not def_match:
        raise ValueError("missing DEFINITIONS clause")
    header = stripped[: def_match.start()].strip()
    name_match = re.match(r"([A-Za-z][A-Za-z0-9-]*)", header)
    if not name_match:
        raise ValueError("missing module name")
    oid_match = re.search(r"\{([^{}]*)\}", header, re.S)
    oid = normalize_oid(oid_match.group(1)) if oid_match else ""
    return name_match.group(1), oid, stripped


def parse_definitions(text: str) -> dict[str, str]:
    stripped = strip_comments(text)
    lines = stripped.splitlines()
    begin_index = 0
    for index, line in enumerate(lines):
        if "DEFINITIONS" in line:
            if re.search(r"\bBEGIN\b", line):
                begin_index = index + 1
            else:
                for next_index in range(index + 1, len(lines)):
                    if re.match(r"^\s*BEGIN\b", lines[next_index]):
                        begin_index = next_index + 1
                        break
            break
    starts: list[tuple[int, str]] = []
    for index, line in enumerate(lines):
        if index < begin_index:
            continue
        match = re.match(
            r"^([A-Za-z][A-Za-z0-9-]*)(?:\s+([A-Za-z][A-Za-z0-9-]*))?\s*::=",
            line,
        )
        if match:
            starts.append((index, match.group(1)))
    definitions: dict[str, str] = {}
    for position, (line_index, name) in enumerate(starts):
        end_index = (
            starts[position + 1][0] if position + 1 < len(starts) else len(lines)
        )
        body_lines = lines[line_index:end_index]
        while body_lines and not body_lines[-1].strip():
            body_lines.pop()
        if body_lines and re.match(r"^\s*END\s*$", body_lines[-1]):
            body_lines.pop()
        definitions[name] = "\n".join(body_lines).strip()
    return definitions


def definition_kind(definition: str) -> str:
    rhs = definition.split("::=", 1)[1].strip()
    if rhs.startswith("{"):
        return "OBJECT/EXTENSION"
    match = KIND_RE.match(rhs)
    if match:
        kind = re.sub(r"\s+", " ", match.group(0))
        return kind.replace(" ", "_")
    return "OTHER"


def brace_body(definition: str, keyword: str) -> str | None:
    rhs = definition.split("::=", 1)[1]
    keyword_match = re.search(r"\b" + keyword + r"\b", rhs)
    if not keyword_match:
        return None
    brace_start = rhs.find("{", keyword_match.end())
    if brace_start == -1:
        return None
    body, _ = find_balanced(rhs, brace_start, "{", "}")
    return body


def sequence_fields(definition: str, keyword: str = "SEQUENCE") -> dict[str, str]:
    body = brace_body(definition, keyword)
    if body is None:
        return {}
    fields: dict[str, str] = {}
    for item in split_top_level(body):
        if not item:
            continue
        if item.startswith("..."):
            continue
        match = re.match(r"([A-Za-z][A-Za-z0-9-]*)\s+(.*)", item, re.S)
        if match:
            fields[match.group(1)] = normalize_tokens(match.group(2))
        else:
            fields[normalize_tokens(item)] = ""
    return fields


def enum_values(definition: str) -> dict[str, str]:
    body = brace_body(definition, "ENUMERATED")
    if body is None:
        return {}
    values: dict[str, str] = {}
    for item in split_top_level(body):
        if not item or item.strip() == "...":
            continue
        match = re.match(r"([A-Za-z][A-Za-z0-9-]*)\s*(?:\((.*?)\))?", item, re.S)
        if match:
            values[match.group(1)] = normalize_tokens(match.group(2) or "")
    return values


def format_map_diff(old: dict[str, str], new: dict[str, str], label: str) -> list[str]:
    lines: list[str] = []
    added = sorted(set(new) - set(old))
    removed = sorted(set(old) - set(new))
    changed = sorted(k for k in set(old) & set(new) if old[k] != new[k])
    if added:
        lines.append(f"    {label}_ADDED={','.join(added)}")
    if removed:
        lines.append(f"    {label}_REMOVED={','.join(removed)}")
    for name in changed:
        old_value = old[name] or "<none>"
        new_value = new[name] or "<none>"
        lines.append(f"    {label}_CHANGED={name}: {old_value} -> {new_value}")
    return lines


def describe_changed_definition(name: str, old: str, new: str) -> list[str]:
    old_kind = definition_kind(old)
    new_kind = definition_kind(new)
    lines = [f"  CHANGED_DEFINITION {name} KIND_V211={old_kind} KIND_V231={new_kind}"]
    if old_kind == "ENUMERATED" and new_kind == "ENUMERATED":
        lines.extend(format_map_diff(enum_values(old), enum_values(new), "ENUM"))
    elif old_kind == "CHOICE" and new_kind == "CHOICE":
        lines.extend(
            format_map_diff(
                sequence_fields(old, "CHOICE"),
                sequence_fields(new, "CHOICE"),
                "CHOICE_COMPONENT",
            )
        )
    elif old_kind.startswith("SEQUENCE") and new_kind.startswith("SEQUENCE"):
        lines.extend(
            format_map_diff(
                sequence_fields(old, "SEQUENCE"),
                sequence_fields(new, "SEQUENCE"),
                "FIELD",
            )
        )
    else:
        old_tokens = normalize_tokens(old)
        new_tokens = normalize_tokens(new)
        lines.append(f"    OLD={old_tokens[:400]}")
        lines.append(f"    NEW={new_tokens[:400]}")
    return lines


def inventory(definitions: dict[str, str]) -> dict[str, int]:
    counts: dict[str, int] = {}
    for definition in definitions.values():
        kind = definition_kind(definition)
        counts[kind] = counts.get(kind, 0) + 1
    return counts


def count_pattern(definitions: dict[str, str], pattern: str) -> int:
    return sum(len(re.findall(pattern, definition)) for definition in definitions.values())


def bool_marker(value: bool) -> str:
    return "PASS" if value else "FAIL"


def cdd_version_from_oids(module_oid: str, imported_oid: str) -> tuple[str | None, bool]:
    major = re.search(r"\bmajor-version-(\d+)\s*\(\s*(\d+)\s*\)", module_oid)
    minor = re.search(r"\bminor-version-(\d+)\s*\(\s*(\d+)\s*\)", module_oid)
    if not major or not minor:
        return None, False

    major_label, major_value = (int(major.group(1)), int(major.group(2)))
    minor_label, minor_value = (int(minor.group(1)), int(minor.group(2)))
    version = f"{major_label}.{minor_label}"
    oid_labels_match_values = (
        major_label == major_value and minor_label == minor_value
    )
    return version, oid_labels_match_values and module_oid == imported_oid


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument(
        "--normative-root",
        type=Path,
        default=Path(__file__).resolve().parents[1],
    )
    args = parser.parse_args()
    root = args.normative_root

    failures = 0
    lines: list[str] = []
    lines.append("SREM_NORMATIVE_ASN1_AUDIT")
    lines.append("NORMATIVE_ROOT=scratch/docs/SREM/normative")
    lines.append("")

    lines.append("===== 1. SHA-256 =====")
    v231_hash_ok = True
    for relative, expected in EXPECTED_HASHES.items():
        path = root / relative
        if not path.is_file():
            lines.append(f"HASH {relative}=MISSING")
            failures += 1
            if relative.startswith("v231/"):
                v231_hash_ok = False
            continue
        actual = sha256(path)
        ok = actual == expected
        lines.append(f"HASH {relative}={actual} EXPECTED={expected} {bool_marker(ok)}")
        if not ok:
            failures += 1
            if relative.startswith("v231/"):
                v231_hash_ok = False
    lines.append(f"SREM_ASN1_V231_HASH={bool_marker(v231_hash_ok)}")
    lines.append("")

    lines.append("===== 2. MODULE IDENTIFIERS, IMPORTS, DEFINITIONS =====")
    parsed: dict[str, tuple[str, dict[str, str], list[tuple[str, str, str]]]] = {}
    for label, old_rel, new_rel, _ in MODULE_PAIRS:
        old_path = root / old_rel
        new_path = root / new_rel
        old_text = old_path.read_text(errors="replace")
        new_text = new_path.read_text(errors="replace")
        old_name, old_oid, _ = parse_header(old_text)
        new_name, new_oid, _ = parse_header(new_text)
        old_defs = parse_definitions(old_text)
        new_defs = parse_definitions(new_text)
        old_imports = parse_imports(old_text)
        new_imports = parse_imports(new_text)
        parsed[label] = (new_name, new_defs, new_imports)

        common = sorted(set(old_defs) & set(new_defs))
        changed = [name for name in common if normalize_tokens(old_defs[name]) != normalize_tokens(new_defs[name])]
        added = sorted(set(new_defs) - set(old_defs))
        removed = sorted(set(old_defs) - set(new_defs))

        lines.append(f"--- MODULE {label} ---")
        lines.append(f"V211_FILE={old_rel}")
        lines.append(f"V211_MODULE={old_name}")
        lines.append(f"V211_OID={old_oid}")
        lines.append(f"V231_FILE={new_rel}")
        lines.append(f"V231_MODULE={new_name}")
        lines.append(f"V231_OID={new_oid}")
        lines.append(f"MODULE_NAME_SAME={'YES' if old_name == new_name else 'NO'}")
        lines.append(f"MODULE_OID_SAME={'YES' if old_oid == new_oid else 'NO'}")
        lines.append(
            f"DEFINITIONS_V211={len(old_defs)} DEFINITIONS_V231={len(new_defs)} "
            f"COMMON={len(common)} CHANGED={len(changed)} ADDED={len(added)} REMOVED={len(removed)}"
        )
        old_inv = inventory(old_defs)
        new_inv = inventory(new_defs)
        lines.append(
            "KINDS_V211="
            + ",".join(f"{kind}:{old_inv[kind]}" for kind in sorted(old_inv))
        )
        lines.append(
            "KINDS_V231="
            + ",".join(f"{kind}:{new_inv[kind]}" for kind in sorted(new_inv))
        )
        lines.append(
            "CONSTRAINT_COUNTS_V211="
            f"SIZE:{count_pattern(old_defs, r'\bSIZE\b')},"
            f"WITH_COMPONENTS:{count_pattern(old_defs, r'\bWITH\s+COMPONENTS\b')},"
            f"OPTIONAL:{count_pattern(old_defs, r'\bOPTIONAL\b')},"
            f"EXTENSION_MARKERS:{count_pattern(old_defs, r'\.\.\.')}"
        )
        lines.append(
            "CONSTRAINT_COUNTS_V231="
            f"SIZE:{count_pattern(new_defs, r'\bSIZE\b')},"
            f"WITH_COMPONENTS:{count_pattern(new_defs, r'\bWITH\s+COMPONENTS\b')},"
            f"OPTIONAL:{count_pattern(new_defs, r'\bOPTIONAL\b')},"
            f"EXTENSION_MARKERS:{count_pattern(new_defs, r'\.\.\.')}"
        )
        if added:
            lines.append("ADDED_DEFINITIONS=" + ",".join(added))
        if removed:
            lines.append("REMOVED_DEFINITIONS=" + ",".join(removed))
        if changed:
            lines.append("CHANGED_DEFINITIONS=" + ",".join(changed))

        old_import_map = {mod: (oid, syms) for mod, oid, syms in old_imports}
        new_import_map = {mod: (oid, syms) for mod, oid, syms in new_imports}
        for mod in sorted(set(old_import_map) | set(new_import_map)):
            old_entry = old_import_map.get(mod)
            new_entry = new_import_map.get(mod)
            if old_entry == new_entry:
                lines.append(f"IMPORT_SAME={mod}")
            else:
                lines.append(
                    f"IMPORT_CHANGED={mod} V211={old_entry} V231={new_entry}"
                )
        for module_name, oid, symbols in new_imports:
            lines.append(f"IMPORT_V231 FROM {module_name} {{{oid}}} SYMBOLS={symbols}")
        lines.append("")

    lines.append("===== 3. CHANGED DEFINITIONS DETAIL =====")
    for label, old_rel, new_rel, _ in MODULE_PAIRS:
        old_defs = parse_definitions((root / old_rel).read_text(errors="replace"))
        new_defs = parse_definitions((root / new_rel).read_text(errors="replace"))
        changed = [
            name
            for name in sorted(set(old_defs) & set(new_defs))
            if normalize_tokens(old_defs[name]) != normalize_tokens(new_defs[name])
        ]
        if not changed:
            lines.append(f"MODULE {label}: NO_CHANGED_COMMON_DEFINITIONS")
            continue
        lines.append(f"MODULE {label}: CHANGED_COMMON_DEFINITIONS_COUNT={len(changed)}")
        for name in changed:
            lines.extend(describe_changed_definition(name, old_defs[name], new_defs[name]))
        lines.append("")

    lines.append("===== 4. REQUIRED V2.3.1 STRUCTURAL FACTS =====")
    _, dsrc_v231, _ = parsed["DSRC"]
    _, cdd_v231, _ = parsed["CDD"]
    dsrc_v211 = parse_definitions((root / "v211/ISO-TS-19091-DSRC.raw.asn").read_text(errors="replace"))
    cdd_v211 = parse_definitions((root / "v211/TS102894-2v131-CDD.asn").read_text(errors="replace"))

    rd_old = sequence_fields(dsrc_v211.get("RequestorDescription", ""), "SEQUENCE")
    rd_new = sequence_fields(dsrc_v231.get("RequestorDescription", ""), "SEQUENCE")
    rd_added = sorted(set(rd_new) - set(rd_old))
    rd_removed = sorted(set(rd_old) - set(rd_new))
    rd_changed = sorted(
        name for name in set(rd_old) & set(rd_new) if rd_old[name] != rd_new[name]
    )
    lines.append("REQUESTORDESCRIPTION_V211_FIELDS=" + ",".join(rd_old))
    lines.append("REQUESTORDESCRIPTION_V231_FIELDS=" + ",".join(rd_new))
    lines.append(
        "REQUESTORDESCRIPTION_DIFF="
        f"ADDED:{','.join(rd_added)} REMOVED:{','.join(rd_removed)} "
        f"CHANGED:{','.join(rd_changed)}"
    )
    required_rd_ok = (
        {"ocit", "serviceProviderId"}.issubset(rd_new)
        and "ocit" not in rd_old
        and "serviceProviderId" not in rd_old
    )
    lines.append(f"REQUESTORDESCRIPTION_V231_EXTENSIONS={bool_marker(required_rd_ok)}")
    if not required_rd_ok:
        failures += 1

    provider_fields = sequence_fields(cdd_v231.get("Provider", ""), "SEQUENCE")
    provider_ok = (
        provider_fields.get("countryCode") == "CountryCode"
        and provider_fields.get("providerIdentifier") == "IssuerIdentifier"
    )
    lines.append(
        "PROVIDER_V231_FIELDS="
        + ",".join(f"{k}:{v}" for k, v in provider_fields.items())
    )
    lines.append(f"PROVIDER_V231_SHAPE={bool_marker(provider_ok)}")
    if not provider_ok:
        failures += 1

    country_def = cdd_v231.get("CountryCode", "")
    issuer_def = cdd_v231.get("IssuerIdentifier", "")
    country_rhs = normalize_tokens(country_def.split("::=", 1)[1]) if "::=" in country_def else ""
    issuer_rhs = normalize_tokens(issuer_def.split("::=", 1)[1]) if "::=" in issuer_def else ""
    country_ok = country_rhs == "BIT STRING ( SIZE ( 10 ) )"
    issuer_ok = issuer_rhs == "INTEGER ( 0 .. 16383 )"
    lines.append(f"COUNTRYCODE_V231={country_rhs}")
    lines.append(f"COUNTRYCODE_V231_SHAPE={bool_marker(country_ok)}")
    lines.append(f"ISSUERIDENTIFIER_V231={issuer_rhs}")
    lines.append(f"ISSUERIDENTIFIER_V231_SHAPE={bool_marker(issuer_ok)}")
    if not country_ok or not issuer_ok:
        failures += 1

    cdd_oid = parse_header((root / "v231/ETSI-ITS-CDD.asn").read_text())[1]
    srem_imports = parsed["SREM"][2]
    srem_cdd_oid = next(
        (oid for module, oid, _ in srem_imports if module == "ETSI-ITS-CDD"), ""
    )
    cdd_version, cdd_v231_ok = cdd_version_from_oids(cdd_oid, srem_cdd_oid)
    lines.append(f"CDD_V231_OID={cdd_oid}")
    lines.append(f"SREM_V231_IMPORT_CDD_OID={srem_cdd_oid}")
    lines.append(f"CDD_V231_VERSION={cdd_version or 'UNKNOWN'}")
    lines.append(
        "OFFICIAL_README_CDD_VERSION_DISCREPANCY="
        + (
            "RESOLVED_FROM_PARSED_MODULE_OID_AND_SREM_IMPORT"
            if cdd_v231_ok
            else "UNRESOLVED"
        )
    )
    lines.append(f"CDD_V231_VERSION_MATCH_IMPORTS={bool_marker(cdd_v231_ok)}")
    if not cdd_v231_ok:
        failures += 1

    srem_header = parse_header((root / "v231/SREM-PDU-Descriptions.asn").read_text())
    lines.append(f"SREM_V231_MODULE={srem_header[0]}")
    lines.append(f"SREM_V231_OID={srem_header[1]}")
    lines.append("")

    lines.append("===== 5. TARGETED CHANGED FACTS =====")
    def tokens_rhs(definitions: dict[str, str], name: str) -> str:
        definition = definitions.get(name, "")
        return normalize_tokens(definition.split("::=", 1)[1]) if "::=" in definition else ""

    for name in ["BasicVehicleRole", "Locations", "ProtectedZoneRadius"]:
        old_value = tokens_rhs(dsrc_v211, name) or tokens_rhs(cdd_v211, name)
        new_value = tokens_rhs(dsrc_v231, name) or tokens_rhs(cdd_v231, name)
        if old_value or new_value:
            lines.append(f"FACT {name} V211={old_value[:300]}")
            lines.append(f"FACT {name} V231={new_value[:300]}")
    for name in ["ItsPduHeader", "ActionID", "AccelerationConfidence", "StationType", "Latitude"]:
        old_value = tokens_rhs(cdd_v211, name)
        new_value = tokens_rhs(cdd_v231, name)
        lines.append(f"FACT {name} V211={old_value[:300]}")
        lines.append(f"FACT {name} V231={new_value[:300]}")
    lines.append(
        "FACT ItsPduHeader_stationId_vs_stationID="
        + (
            "PASS"
            if "stationId" in sequence_fields(cdd_v231.get("ItsPduHeader", ""))
            and "stationID" in sequence_fields(cdd_v211.get("ItsPduHeader", ""))
            else "FAIL"
        )
    )
    lines.append("")

    lines.append("===== 6. RESULT =====")
    lines.append(f"ASN1_AUDIT_FAILURES={failures}")
    lines.append(f"ASN1_AUDIT={bool_marker(failures == 0)}")
    print("\n".join(lines))
    return 0 if failures == 0 else 1


if __name__ == "__main__":
    raise SystemExit(main())
