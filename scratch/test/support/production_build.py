"""Read-only production-build preconditions for integration tests."""

from __future__ import annotations

import os
import subprocess
from pathlib import Path


def require_configured_build(repo_root: Path) -> None:
    build_file = repo_root / "cmake-cache/build.ninja"
    if not build_file.is_file():
        raise RuntimeError(
            "Configured Ninja build is missing: "
            f"{build_file}. Run cmake -S . -B cmake-cache before the tests."
        )


def require_up_to_date_target(
    repo_root: Path,
    target: str,
    executable: Path,
) -> None:
    require_configured_build(repo_root)

    if not executable.is_file():
        raise RuntimeError(
            f"Production executable is missing: {executable}. "
            f"Run ninja -C cmake-cache -j2 {target} before the tests."
        )

    try:
        query = subprocess.run(
            ["ninja", "-C", "cmake-cache", "-n", target],
            cwd=repo_root,
            env={**os.environ, "LC_ALL": "C"},
            text=True,
            capture_output=True,
            timeout=30,
        )
    except FileNotFoundError as exc:
        raise RuntimeError("Ninja is required to verify the production build") from exc
    except subprocess.TimeoutExpired as exc:
        raise RuntimeError(
            f"Ninja query timed out while checking production target {target}"
        ) from exc

    if query.returncode != 0:
        raise RuntimeError(
            "Ninja query failed while checking production target "
            f"{target} (exit {query.returncode}):\n{query.stderr}"
        )

    if "no work to do." in query.stdout:
        return

    raise RuntimeError(
        f"Production target {target} is stale. "
        f"Run ninja -C cmake-cache -j2 {target} before the tests."
    )
