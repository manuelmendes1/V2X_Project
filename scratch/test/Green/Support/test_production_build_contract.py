#!/usr/bin/env python3

import os
import sys
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "support"))

from production_build import (  # noqa: E402
    require_configured_build,
    require_up_to_date_target,
)


class TestProductionBuildContract(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory(
            prefix="v2x-production-build-contract-"
        )
        self.addCleanup(self.temporary.cleanup)
        self.root = Path(self.temporary.name)
        self.cache = self.root / "cmake-cache"
        self.cache.mkdir()
        (self.cache / "build.ninja").write_text("", encoding="utf-8")
        self.executable = (
            self.root / "build/scratch/ns3.47-v2x_sumo-default"
        )
        self.executable.parent.mkdir(parents=True)
        self.executable.write_text("", encoding="utf-8")

        self.bin_dir = self.root / "bin"
        self.bin_dir.mkdir()
        self.ninja_log = self.root / "ninja.log"
        ninja = self.bin_dir / "ninja"
        ninja.write_text(
            "#!/bin/sh\n"
            "printf '%s\\n' \"$*\" >> \"$NINJA_LOG\"\n"
            "case \" $* \" in\n"
            "  *' -n '*) printf '%s\\n' \"${NINJA_DRY_RUN_OUTPUT:-ninja: no work to do.}\" ;;\n"
            "esac\n"
            "exit \"${NINJA_STATUS:-0}\"\n",
            encoding="utf-8",
        )
        ninja.chmod(0o755)

    def environment(self, status=0, dry_run_output="ninja: no work to do."):
        return patch.dict(
            os.environ,
            {
                "PATH": str(self.bin_dir) + os.pathsep + os.environ["PATH"],
                "NINJA_LOG": str(self.ninja_log),
                "NINJA_STATUS": str(status),
                "NINJA_DRY_RUN_OUTPUT": dry_run_output,
            },
        )

    def test_accepts_up_to_date_target_without_reconfiguring(self):
        with self.environment():
            require_up_to_date_target(
                self.root,
                "ns3.47-v2x_sumo-default",
                self.executable,
            )

        self.assertEqual(
            self.ninja_log.read_text(encoding="utf-8").splitlines(),
            ["-C cmake-cache -n ns3.47-v2x_sumo-default"],
        )

    def test_rejects_stale_target_with_actionable_build_command(self):
        with self.environment(
            dry_run_output="[1/1] Building CXX object example.cc.o"
        ):
            with self.assertRaisesRegex(
                RuntimeError,
                r"ninja -C cmake-cache -j2 ns3\.47-v2x_sumo-default",
            ):
                require_up_to_date_target(
                    self.root,
                    "ns3.47-v2x_sumo-default",
                    self.executable,
                )

    def test_rejects_missing_configured_cache(self):
        (self.cache / "build.ninja").unlink()

        with self.environment():
            with self.assertRaisesRegex(RuntimeError, "cmake-cache"):
                require_configured_build(self.root)

        self.assertFalse(self.ninja_log.exists())

    def test_rejects_missing_production_executable(self):
        self.executable.unlink()

        with self.environment():
            with self.assertRaisesRegex(RuntimeError, "executable"):
                require_up_to_date_target(
                    self.root,
                    "ns3.47-v2x_sumo-default",
                    self.executable,
                )

        self.assertFalse(self.ninja_log.exists())

    def test_reports_ninja_query_failure(self):
        with self.environment(status=2):
            with self.assertRaisesRegex(RuntimeError, "Ninja query failed"):
                require_up_to_date_target(
                    self.root,
                    "ns3.47-v2x_sumo-default",
                    self.executable,
                )


if __name__ == "__main__":
    unittest.main(verbosity=2)
