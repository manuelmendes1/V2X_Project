from __future__ import annotations

import subprocess
from pathlib import Path


def read_cache_value(cache_path: Path, key: str) -> str:
    prefix = key + ":"
    for line in cache_path.read_text(encoding="utf-8").splitlines():
        if line.startswith(prefix):
            return line.split("=", 1)[1]
    raise RuntimeError(f"Missing CMake cache value: {key}")


def build_cpp_test(
    test_source: Path,
    sources: list[Path],
    libraries: list[str],
    output_path: Path,
    repo_root: Path,
) -> None:
    cache_path = repo_root / "cmake-cache/CMakeCache.txt"
    compiler = read_cache_value(cache_path, "CMAKE_CXX_COMPILER")
    vanetza_root = Path(read_cache_value(cache_path, "V2X_VANETZA_ROOT"))
    geographic_root = Path(read_cache_value(cache_path, "V2X_GEOGRAPHICLIB_ROOT"))
    cryptopp_library = read_cache_value(cache_path, "V2X_CRYPTOPP_LIBRARY")
    integration = repo_root / "scratch/vanetza_integration"
    command = [
        compiler,
        "-std=c++23",
        "-O0",
        "-g",
        f"-I{repo_root / 'scratch'}",
        f"-I{repo_root / 'build/include'}",
        f"-I{integration}",
        f"-I{vanetza_root / 'include'}",
        f"-I{vanetza_root / 'include/vanetza/asn1'}",
        f"-I{vanetza_root / 'include/vanetza/asn1/support'}",
        f"-I{geographic_root / 'include'}",
        str(test_source),
        *(str(source) for source in sources),
        f"-L{vanetza_root / 'lib'}",
        f"-Wl,-rpath,{vanetza_root / 'lib'}",
        cryptopp_library,
        *libraries,
        "-o",
        str(output_path),
    ]
    subprocess.run(command, cwd=repo_root, check=True)
