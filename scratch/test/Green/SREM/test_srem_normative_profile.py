import json
import subprocess
import unittest
from pathlib import Path


class SremNormativeProfileTests(unittest.TestCase):
    def test_profile_constants_and_evidence(self):
        root = Path(__file__).resolve().parents[4]
        profile = root / "scratch/vanetza_integration/srem/profile/srem_normative_profile.json"
        evidence = root / "scratch/test/Green/SREM/evidence/source.md"
        self.assertTrue(profile.is_file())
        self.assertTrue(evidence.is_file())
        data = json.loads(profile.read_text())
        self.assertEqual(data["messageId"], 9)
        self.assertEqual(data["protocolVersion"], 2)
        self.assertEqual(data["itsAid"], 140)
        self.assertEqual(data["btpDestinationPort"], 2007)
        self.assertEqual(data["sspVersion"], 3)

    def test_worktree_preserved_and_repository_visible(self):
        result = subprocess.run(
            ["git", "status", "--short", "--branch"],
            text=True,
            capture_output=True,
            check=False,
        )
        self.assertEqual(result.returncode, 0)


if __name__ == "__main__":
    unittest.main()
