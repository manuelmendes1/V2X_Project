#!/usr/bin/env python3

import os
import subprocess
import tempfile
import unittest
from pathlib import Path


ROOT = Path(__file__).resolve().parents[4]
SCRIPT = ROOT / "scripts/problem-tests.sh"


class TestProblemTestsRouting(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory(prefix="v2x-ci-routing-")
        self.addCleanup(self.temporary.cleanup)
        self.base = Path(self.temporary.name)
        self.repo = self.base / "overlay"
        self.scripts = self.repo / "scripts"
        self.profiles = self.scripts / "problem-tests"
        self.bin = self.base / "bin"
        self.repo.mkdir()
        self.scripts.mkdir()
        self.profiles.mkdir()
        self.bin.mkdir()

        self.calls = self.base / "calls.log"
        self.git = self.bin / "git"
        self.git.write_text(
            "#!/bin/sh\n"
            "if [ \"$1\" = rev-parse ] && [ \"$2\" = --show-toplevel ]; then\n"
            f"  printf '%s\\n' \"{self.repo}\"\n"
            "  exit 0\n"
            "fi\n"
            "exit 2\n",
            encoding="utf-8",
        )
        self.git.chmod(0o755)

        self.python = self.bin / "python3"
        self.python.write_text(
            "#!/bin/sh\n"
            "case \" $* \" in\n"
            "  *' unittest discover '*) printf 'analyzer\\n' >> \"$CALL_LOG\" ;;\n"
            "  *' scratch/test/run_tests.py --suite all '*)\n"
            "    printf 'all\\n' >> \"$CALL_LOG\"\n"
            "    exit \"${ALL_EXIT_CODE:-0}\"\n"
            "    ;;\n"
            "  *) exit 2 ;;\n"
            "esac\n"
            "exit 0\n",
            encoding="utf-8",
        )
        self.python.chmod(0o755)

        (self.scripts / "problem-tests.sh").symlink_to(SCRIPT)
        self.environment = os.environ.copy()
        self.environment.update(
            {
                "PATH": str(self.bin) + os.pathsep + self.environment["PATH"],
                "CALL_LOG": str(self.calls),
                "PYTHONDONTWRITEBYTECODE": "1",
                "PYTHONPATH": "scratch",
            }
        )

    def run_script(self, branch, *, with_ns3=False):
        if with_ns3:
            launcher = self.repo / "ns3"
            launcher.write_text("#!/bin/sh\nexit 0\n", encoding="utf-8")
            launcher.chmod(0o755)
        return subprocess.run(
            [str(self.scripts / "problem-tests.sh"), branch],
            cwd=self.repo,
            env=self.environment,
            text=True,
            capture_output=True,
            timeout=10,
            check=False,
        )

    def recorded_calls(self):
        if not self.calls.exists():
            return []
        return self.calls.read_text(encoding="utf-8").splitlines()

    def test_overlay_branch_runs_contracts_without_requiring_ns3_workspace(self):
        result = self.run_script("integration/v2x-f2b-identity-pki-crl")

        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertEqual(self.recorded_calls(), ["analyzer"])
        self.assertIn("full-v2x", result.stdout)
        self.assertIn("ns-3.47 workspace", result.stdout)

    def test_complete_workspace_branch_still_runs_full_suite(self):
        result = self.run_script("integration/v2x-f2b-identity-pki-crl", with_ns3=True)

        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertEqual(self.recorded_calls(), ["analyzer", "all"])

    def test_problem_profile_runs_before_workspace_detection(self):
        profile = self.profiles / "C-77.sh"
        profile.write_text(
            "#!/bin/sh\n"
            "printf 'profile\\n' >> \"$CALL_LOG\"\n",
            encoding="utf-8",
        )
        profile.chmod(0o755)
        self.addCleanup(lambda: profile.unlink(missing_ok=True))

        result = self.run_script("fix/c-77-routing")

        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertEqual(self.recorded_calls(), ["profile"])
        self.assertIn("PROBLEM_ID=C-77", result.stdout)
        self.assertIn("PROBLEM_BRANCH=fix/c-77-routing", result.stdout)

    def test_full_suite_failure_is_not_hidden_in_complete_workspace(self):
        self.environment["ALL_EXIT_CODE"] = "7"

        result = self.run_script("integration/v2x-f2b-identity-pki-crl", with_ns3=True)

        self.assertEqual(result.returncode, 7, result.stdout + result.stderr)
        self.assertEqual(self.recorded_calls(), ["analyzer", "all"])


if __name__ == "__main__":
    unittest.main(verbosity=2)
