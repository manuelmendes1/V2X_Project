import unittest
from pathlib import Path


ROOT = Path(__file__).resolve().parents[4]
POLICY = (
    ROOT / "scratch/vanetza_integration/ssem/transport/ssem_transport_policy.h"
)
CMAKE = ROOT / "scratch/CMakeLists.txt"


class TestSsemTransportPolicy(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.policy = POLICY.read_text()
        cls.cmake = CMAKE.read_text()

    def test_profile_constants(self):
        self.assertIn("kSsemBtpPort = 2008", self.policy)
        self.assertIn("kSsemItsAid = 637", self.policy)
        self.assertIn("request.transport = BtpTransportType::SHB", self.policy)
        self.assertIn(
            "request.communicationProfile = BtpCommunicationProfile::ITS_G5",
            self.policy,
        )

    def test_codec_is_in_production_object_library(self):
        self.assertIn("vanetza_ssem_obj", self.cmake)
        self.assertIn("vanetza_ssem_codec.cc", self.cmake)
        self.assertIn("$<TARGET_OBJECTS:vanetza_ssem_obj>", self.cmake)


if __name__ == "__main__":
    unittest.main(verbosity=2)
