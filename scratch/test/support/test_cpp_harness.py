import tempfile
import unittest
from pathlib import Path

from cpp_harness import read_cache_value


class TestCppHarnessCache(unittest.TestCase):
    def test_reads_vanetza_root_from_cmake_cache(self):
        with tempfile.TemporaryDirectory() as directory:
            cache = Path(directory) / "CMakeCache.txt"
            cache.write_text(
                "V2X_VANETZA_ROOT:PATH=/opt/vanetza\n"
                "CMAKE_CXX_COMPILER:FILEPATH=/usr/bin/g++-11\n",
                encoding="utf-8",
            )
            self.assertEqual(
                read_cache_value(cache, "V2X_VANETZA_ROOT"),
                "/opt/vanetza",
            )
            self.assertEqual(
                read_cache_value(cache, "CMAKE_CXX_COMPILER"),
                "/usr/bin/g++-11",
            )


if __name__ == "__main__":
    unittest.main()
