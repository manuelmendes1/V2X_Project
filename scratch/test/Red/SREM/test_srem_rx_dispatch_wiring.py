import unittest
from pathlib import Path


def find_file(base: Path, suffix: str) -> Path:
    matches = list(base.glob(f"**/{suffix}"))
    if not matches:
        raise AssertionError(f"arquivo não encontrado: {suffix}")
    return matches[0]


class SremRxDispatchWiringTests(unittest.TestCase):
    def test_runtime_wires_srem_btp_handler(self):
        root = Path(__file__).resolve().parents[4]
        base = root / "scratch/vanetza_integration"
        runtime_path = find_file(base, "vanetza_runtime.cc")
        policy_path = base / "srem/transport/srem_transport_policy.h"

        text = runtime_path.read_text()
        self.assertIn("kSremBtpPort", text)
        self.assertIn("SetBtpRxHandler(", text)
        self.assertIn("SremRuntimeConsumer", text)
        self.assertIn("SremRxPipeline::Process", text)

        policy = policy_path.read_text()
        self.assertIn("kSremBtpPort = 2007", policy)
        self.assertIn("kSremItsAid = 140", policy)
        self.assertIn("BtpTransportType::SHB", policy)


if __name__ == "__main__":
    unittest.main()
