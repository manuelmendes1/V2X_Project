#!/usr/bin/env python3

from contextlib import contextmanager
from pathlib import Path
import re
import subprocess
import tempfile


@contextmanager
def temporary_pki(
    profile: str,
    vehicles: int = 1,
    *,
    revoke_aa: bool = False,
    crl_validity_seconds: int = 86400,
):
    root = Path(__file__).resolve().parents[3]
    issuer = root / "build/scratch/v2x_test_pki_issuer"
    with tempfile.TemporaryDirectory(prefix=f"v2x-{profile}-") as temporary:
        output = Path(temporary) / "run"
        command = [
            str(issuer),
            "--output",
            str(output),
            "--profile",
            profile,
            "--vehicles",
            str(vehicles),
            "--crl-validity-seconds",
            str(crl_validity_seconds),
            "--execute",
        ]
        if revoke_aa:
            command.append("--revoke-aa")
        result = subprocess.run(
            command,
            cwd=root,
            text=True,
            capture_output=True,
            check=True,
            timeout=30,
        )
        match = re.search(r"^GENERATION_PUBLISHED=(.+)$", result.stdout, re.MULTILINE)
        if not match:
            raise RuntimeError("PKI issuer did not publish a generation path")
        yield Path(match.group(1)).resolve()


def certificate_map(run_directory: Path) -> Path:
    mapping = run_directory / "credential-map.tsv"
    if not mapping.is_file():
        raise RuntimeError(f"PKI credential map is missing: {mapping}")
    return mapping
