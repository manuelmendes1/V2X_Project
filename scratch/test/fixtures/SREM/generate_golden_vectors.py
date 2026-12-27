#!/usr/bin/env python3
"""Valida os golden vectors semânticos SREM.

Os vectors são semânticos (não são bytes UPER); a codificação é
responsabilidade de `vanetza::asn1::Srem` e já está coberta por
`test_srem_uper_codec.py`.
"""
import json
import sys
from pathlib import Path


def load_golden_vectors(path: Path) -> dict:
    data = json.loads(path.read_text())
    required = ("fixture_version", "message_type", "timestamp",
                "sequence_number", "requestor", "requests")
    missing = [key for key in required if key not in data]
    if missing:
        raise SystemExit(f"golden vector em falta: {missing}")
    if data["message_type"] != "SREM":
        raise SystemExit("message_type deve ser SREM")
    return data


def main() -> int:
    path = Path(__file__).resolve().parent / "srem_golden_vectors.json"
    data = load_golden_vectors(path)
    print("SREM_GOLDEN_VECTORS=PASS")
    return 0


if __name__ == "__main__":
    sys.exit(main())
