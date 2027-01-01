#!/usr/bin/env python3
"""Normalize asn1c r5 headers for the ETSI TS 103 301 V2.3.1 generated tree.

The r5 generator emits a header cycle through RegionalExtension.h and
NodeOffsetPointXY.h.  Compilation of the complete generated tree is restored
without touching generated C sources by:

1. replacing the full RegionalExtension.h include with forward declarations in
   the headers that only need the Reg_* type names (SignalControlZone.h keeps
   the full include);
2. moving the complete Reg_NodeOffsetPointXY and NodeOffsetPointXY definitions
   into NodeOffsetPointXY-types.h;
3. adding the complete NodeOffsetPointXY definitions include to NodeXY.h.

All paths printed by this script are relative to the supplied directories.
"""

from __future__ import annotations

import argparse
import re
import shutil
from pathlib import Path

REG_INCLUDE = '#include "RegionalExtension.h"'
FWD_INCLUDE = '#include "RegionalExtension-fwd.h"'
FULL_INCLUDE_PRESERVED = {"SignalControlZone.h"}


def extract_block(text: str, start_marker: str, end_marker: str) -> str:
    start = text.index(start_marker)
    end = text.index(end_marker, start) + len(end_marker)
    return text[start:end]


def make_regional_fwd(raw_regional: str) -> str:
    names = re.findall(r"^\} (Reg_[A-Za-z0-9_]+_t);$", raw_regional, re.MULTILINE)
    if not names:
        raise RuntimeError("no Reg_*_t definitions found in RegionalExtension.h")
    lines = [
        "#ifndef REGIONAL_EXTENSION_FWD_H",
        "#define REGIONAL_EXTENSION_FWD_H",
        "",
        '#include "asn_application.h"',
        "",
        "#ifdef __cplusplus",
        'extern "C" {',
        "#endif",
        "",
    ]
    for struct_name in sorted(name[:-2] for name in names):
        lines.append(f"struct {struct_name};")
        lines.append(f"extern asn_TYPE_descriptor_t asn_DEF_{struct_name};")
    lines.extend(
        [
            "",
            "#ifdef __cplusplus",
            "}",
            "#endif",
            "",
            "#endif",
            "",
        ]
    )
    return "\n".join(lines)


def make_node_types(
    raw_node_offset: str,
    raw_regional: str,
) -> str:
    preamble = raw_node_offset.split("#ifdef __cplusplus", 1)[0]
    include_lines = re.findall(r'^#include "[^"]+"$', preamble, re.MULTILINE)
    includes = [line for line in include_lines if "RegionalExtension.h" not in line]
    if '#include "constr_CHOICE.h"' not in includes:
        raise RuntimeError("unexpected NodeOffsetPointXY.h include layout")
    insert_at = includes.index('#include "constr_CHOICE.h"') + 1
    includes.insert(insert_at, '#include "RegionId.h"')

    reg_enum_block = extract_block(
        raw_regional,
        "typedef enum Reg_NodeOffsetPointXY__regExtValue_PR {",
        "} Reg_NodeOffsetPointXY__regExtValue_PR;",
    )
    reg_struct_block = extract_block(
        raw_regional,
        "typedef struct Reg_NodeOffsetPointXY {",
        "} Reg_NodeOffsetPointXY_t;",
    )
    node_block = extract_block(
        raw_node_offset,
        "typedef enum NodeOffsetPointXY_PR {",
        "} NodeOffsetPointXY_t;",
    ).replace("\n/* NodeOffsetPointXY */", "")
    lines = [
        "#ifndef NODEOFFSETOFFSETPOINTXY_TYPES_H",
        "#define NODEOFFSETOFFSETPOINTXY_TYPES_H",
        "",
        "/* Shared complete ASN.1 definitions. */",
        *includes,
        "",
        reg_enum_block,
        "",
        reg_struct_block,
        "",
        node_block,
        "",
        "#endif",
        "",
    ]
    return "\n".join(lines)


def normalize(raw_dir: Path, out_dir: Path) -> dict[str, int]:
    raw_c = sorted(raw_dir.glob("*.c"))
    raw_h = sorted(raw_dir.glob("*.h"))
    if len(raw_c) != 547 or len(raw_h) != 548:
        raise RuntimeError(
            f"unexpected raw tree counts: C={len(raw_c)} H={len(raw_h)}"
        )

    if out_dir.exists():
        shutil.rmtree(out_dir)
    out_dir.mkdir(parents=True)

    for source in [*raw_c, *raw_h]:
        shutil.copyfile(source, out_dir / source.name)

    raw_regional = (raw_dir / "RegionalExtension.h").read_text()
    raw_node_offset = (raw_dir / "NodeOffsetPointXY.h").read_text()

    replaced = 0
    full_preserved = []
    for path in raw_h:
        text = path.read_text()
        if REG_INCLUDE not in text.splitlines():
            continue
        if path.name in FULL_INCLUDE_PRESERVED:
            full_preserved.append(path.name)
            continue
        updated = text.replace(REG_INCLUDE, FWD_INCLUDE)
        if updated == text:
            raise RuntimeError(f"failed to normalize {path.name}")
        (out_dir / path.name).write_text(updated)
        replaced += 1

    if full_preserved != ["SignalControlZone.h"]:
        raise RuntimeError(f"SignalControlZone.h full include changed: {full_preserved}")

    fwd = make_regional_fwd(raw_regional)
    (out_dir / "RegionalExtension-fwd.h").write_text(fwd)

    node_types = make_node_types(raw_node_offset, raw_regional)
    (out_dir / "NodeOffsetPointXY-types.h").write_text(node_types)

    node_enum_block = extract_block(
        raw_node_offset,
        "typedef enum NodeOffsetPointXY_PR {",
        "} NodeOffsetPointXY_PR;",
    )
    node_struct_block = extract_block(
        raw_node_offset,
        "typedef struct NodeOffsetPointXY {",
        "} NodeOffsetPointXY_t;",
    )
    node_offset = (out_dir / "NodeOffsetPointXY.h").read_text()
    node_offset = node_offset.replace(
        node_enum_block,
        '#include "NodeOffsetPointXY-types.h"\n',
        1,
    )
    node_offset = node_offset.replace(node_struct_block, "", 1)
    (out_dir / "NodeOffsetPointXY.h").write_text(node_offset)

    reg_enum_block = extract_block(
        raw_regional,
        "typedef enum Reg_NodeOffsetPointXY__regExtValue_PR {",
        "} Reg_NodeOffsetPointXY__regExtValue_PR;",
    )
    reg_struct_block = extract_block(
        raw_regional,
        "typedef struct Reg_NodeOffsetPointXY {",
        "} Reg_NodeOffsetPointXY_t;",
    )
    regional = (out_dir / "RegionalExtension.h").read_text()
    regional = regional.replace(
        reg_enum_block,
        '#include "NodeOffsetPointXY-types.h"\n',
        1,
    )
    regional = regional.replace(reg_struct_block, "", 1)
    (out_dir / "RegionalExtension.h").write_text(regional)

    node_xy = (out_dir / "NodeXY.h").read_text()
    if '#include "NodeOffsetPointXY-types.h"' not in node_xy:
        marker = '#include "NodeOffsetPointXY.h"'
        if marker not in node_xy:
            raise RuntimeError("NodeXY.h has no NodeOffsetPointXY.h include")
        node_xy = node_xy.replace(
            marker,
            '#include "NodeOffsetPointXY-types.h"\n' + marker,
            1,
        )
        (out_dir / "NodeXY.h").write_text(node_xy)

    raw_c_identical = all(
        (raw_dir / path.name).read_bytes() == (out_dir / path.name).read_bytes()
        for path in raw_c
    )
    if not raw_c_identical:
        raise RuntimeError("normalization modified a generated C source")

    out_c = sorted(out_dir.glob("*.c"))
    out_h = sorted(out_dir.glob("*.h"))
    result = {
        "raw_c": len(raw_c),
        "raw_h": len(raw_h),
        "replaced": replaced,
        "reg_types": len(re.findall(r"^\} Reg_[A-Za-z0-9_]+_t;$", raw_regional, re.MULTILINE)),
        "out_c": len(out_c),
        "out_h": len(out_h),
    }
    if result["out_c"] != 547 or result["out_h"] != 550:
        raise RuntimeError(f"unexpected normalized tree counts: {result}")
    return result


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--input", required=True, type=Path)
    parser.add_argument("--output", required=True, type=Path)
    args = parser.parse_args()

    stats = normalize(args.input, args.output)
    print(f"RAW_C_FILES={stats['raw_c']}")
    print(f"RAW_H_FILES={stats['raw_h']}")
    print(f"FWD_HEADERS_REPLACED={stats['replaced']}")
    print(f"REG_TYPES={stats['reg_types']}")
    print("REGIONAL_EXTENSION_FWD=CREATED")
    print("NODEOFFSETPOINTXY_TYPES=CREATED")
    print("NODEXY_BY_VALUE_DEPENDENCY=PASS")
    print("SIGNALCONTROLZONE_FULL_INCLUDE=PRESERVED")
    print("C_SOURCES_BYTE_IDENTICAL=PASS")
    print(f"NORMALIZED_C_FILES={stats['out_c']}")
    print(f"NORMALIZED_H_FILES={stats['out_h']}")
    print("SREM_V231_HEADER_NORMALIZATION=COMPLETE")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
