from pathlib import Path
import unittest


ROOT = Path(__file__).resolve().parents[4]
SECURITY = ROOT / "scratch/vanetza_integration/wrappers/vanetza/security"


class TestSpatemV3ServiceContract(unittest.TestCase):

    @classmethod
    def setUpClass(cls):
        cls.signer = SECURITY / "spatem_v3_sign_service.cc"
        cls.signer_header = SECURITY / "spatem_v3_sign_service.h"
        cls.verifier = SECURITY / "spatem_v3_verify_service.cc"
        cls.verifier_header = SECURITY / "spatem_v3_verify_service.h"
        cls.cmake = (ROOT / "scratch/CMakeLists.txt").read_text()

    def test_spatem_signer_uses_real_v3_pki(self):
        self.assertTrue(self.signer.is_file(), "SPATEM V3 signer source missing")
        source = self.signer.read_text()

        for token in (
            "StraightSignService",
            "StaticCertificateProvider",
            "DefaultSignHeaderPolicy",
            "VehicleCredentialBindingValidator::Validate",
            "spatem-root.cert",
            "spatem-aa.cert",
            "spatem-rsu-ticket-000.cert",
            "spatem-rsu-ticket-000.pem",
            "use_runtime",
            "use_position_provider",
            "use_location_checker",
            "use_issuer_lookup",
            "use_trust_store",
            "request_certificate",
            "request.its_aid != kSpatemItsAid",
        ):
            with self.subTest(required=token):
                self.assertIn(token, source)

        self.assertNotIn("DummySignService", source)

    def test_spatem_verifier_uses_real_v3_trust_validation(self):
        self.assertTrue(
            self.verifier.is_file(),
            "SPATEM V3 verifier source missing",
        )
        source = self.verifier.read_text()

        for token in (
            "StraightVerifyService",
            "CertificateCache",
            "DefaultCertificateValidator",
            "DefaultLocationChecker",
            "spatem-root.cert",
            "spatem-aa.cert",
            "use_runtime",
            "use_position_provider",
            "use_location_checker",
            "use_issuer_lookup",
            "use_trust_store",
            "requestedAid != static_cast<vanetza::ItsAid>(137)",
            "verificationPerformed",
            "verificationSucceeded",
            "verifiedItsAid",
        ):
            with self.subTest(required=token):
                self.assertIn(token, source)

        self.assertNotIn("DummyVerifyService", source)

    def test_spatem_service_headers_exist(self):
        self.assertTrue(self.signer_header.is_file())
        self.assertTrue(self.verifier_header.is_file())
        self.assertIn("class SpatemV3SignService", self.signer_header.read_text())
        self.assertIn("class SpatemV3VerifyService", self.verifier_header.read_text())

    def test_spatem_services_are_registered_in_cmake(self):
        self.assertIn(
            "wrappers/vanetza/security/spatem_v3_sign_service.cc",
            self.cmake,
        )
        self.assertIn(
            "wrappers/vanetza/security/spatem_v3_verify_service.cc",
            self.cmake,
        )


if __name__ == "__main__":
    unittest.main(verbosity=2)
