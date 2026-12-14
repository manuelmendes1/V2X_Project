from pathlib import Path
import unittest


ROOT = Path(__file__).resolve().parents[4]
SECURITY = (
    ROOT / "scratch/vanetza_integration/wrappers/vanetza/security"
)


def read(path):
    if not path.is_file():
        raise RuntimeError(f"REQUIRED_SOURCE_MISSING={path}")
    return path.read_text(encoding="utf-8")


class TestV3CrlServiceWiring(unittest.TestCase):

    @classmethod
    def setUpClass(cls):
        cls.headers = {
            "vehicle": read(SECURITY / "denm_v3_verify_service.h"),
            "vam": read(SECURITY / "denm_v3_verify_service.h"),
            "spatem": read(SECURITY / "spatem_v3_verify_service.h"),
            "cpm": read(SECURITY / "cpm_v3_verify_service.h"),
        }

        cls.sources = {
            "vehicle": read(SECURITY / "denm_v3_verify_service.cc"),
            "vam": read(SECURITY / "denm_v3_verify_service.cc"),
            "spatem": read(SECURITY / "spatem_v3_verify_service.cc"),
            "cpm": read(SECURITY / "cpm_v3_verify_service.cc"),
        }

        cls.crl_verifier = read(SECURITY / "v2x_v3_crl_verifier.cc")
        cls.dispatcher = read(SECURITY / "v2x_v3_verify_service.cc")
        cls.cmake = read(ROOT / "scratch/CMakeLists.txt")

    def test_domain_verifier_constructors_require_revocation_path(self):
        for domain, header in self.headers.items():
            with self.subTest(domain=domain):
                self.assertIn(
                    "revocationDirectory",
                    header,
                    f"{domain.upper()}_CONSTRUCTOR_MISSING_CRL_PATH",
                )

    def test_every_profile_owns_manager_and_dedicated_crl_verifier(self):
        for domain, source in self.sources.items():
            with self.subTest(domain=domain):
                self.assertIn("V2xV3CrlVerifier", source)
                self.assertIn("V2xV3CrlManager", source)
                self.assertIn("use_revocation_lookup(", source)
                self.assertIn("crlManager.get()", source)
                self.assertNotIn("V2xV3CrlLoader::Load(", source)

    def test_dedicated_crl_verifier_does_not_recurse_through_revocation(self):
        self.assertIn("use_trust_store(", self.crl_verifier)
        self.assertIn("use_issuer_lookup(", self.crl_verifier)
        self.assertNotIn("use_revocation_lookup(", self.crl_verifier)

    def test_lookup_lifetime_outlasts_validator(self):
        for domain, source in self.sources.items():
            with self.subTest(domain=domain):
                required_tokens = (
                    "V2xV3CrlVerifier",
                    "V2xV3CrlManager",
                    "DefaultCertificateValidator",
                    "StraightVerifyService",
                )
                missing = [
                    token for token in required_tokens
                    if token not in source
                ]
                if missing:
                    self.fail(
                        f"{domain.upper()}_LIFETIME_SYMBOLS_MISSING: "
                        + ", ".join(missing)
                    )

                verifier_pos = source.index(
                    "std::unique_ptr<V2xV3CrlVerifier> crlVerifier;"
                )
                manager_pos = source.index(
                    "std::unique_ptr<V2xV3CrlManager> crlManager;"
                )
                validator_pos = source.index(
                    "vanetza::security::v3::DefaultCertificateValidator certificateValidator;"
                )
                application_verifier_pos = source.index(
                    "std::unique_ptr<vanetza::security::StraightVerifyService>"
                )

                self.assertLess(verifier_pos, manager_pos)
                self.assertLess(manager_pos, validator_pos)
                self.assertLess(validator_pos, application_verifier_pos)

    def test_every_profile_checks_crl_before_application_verification(self):
        for domain, source in self.sources.items():
            with self.subTest(domain=domain):
                ensure_pos = source.index("crlManager->EnsureValid(")
                verify_pos = source.index("->verify(request)")
                self.assertLess(ensure_pos, verify_pos)
                self.assertIn('"crl_unavailable"', source)
                self.assertIn(
                    "VerificationReport::Configuration_Problem",
                    source,
                )

    def test_vehicle_profile_requires_pki_and_crl_as_a_pair(self):
        source = self.sources["vehicle"]

        self.assertIn("pkiRunDirectory.empty()", source)
        self.assertIn("revocationDirectory.empty()", source)
        self.assertIn("DenmV3VerifyProfile::Vehicle", source)
        self.assertIn("pkiConfigured", source)

    def test_vam_profile_requires_its_own_pki_and_crl_pair(self):
        source = self.sources["vam"]

        self.assertIn("pkiRunDirectory.empty()", source)
        self.assertIn("revocationDirectory.empty()", source)
        self.assertIn("DenmV3VerifyProfile::Vam", source)
        self.assertIn("pkiConfigured", source)
        self.assertIn('"VAM VRU"', source)

    def test_spatem_and_cpm_require_crl_with_pki(self):
        for domain, source in (
            ("spatem", self.sources["spatem"]),
            ("cpm", self.sources["cpm"]),
        ):
            with self.subTest(domain=domain):
                self.assertIn("pkiDirectory.empty()", source)
                self.assertIn("revocationDirectory.empty()", source)

    def test_dispatcher_forwards_each_domain_path_to_its_verifier(self):
        denm_calls = self.dispatcher.split(
            "std::make_unique<DenmV3VerifyService>("
        )[1:]
        self.assertEqual(len(denm_calls), 4)

        vehicle_call = denm_calls[0].split(");", 1)[0]
        srem_call = denm_calls[1].split(");", 1)[0]
        ssem_call = denm_calls[2].split(");", 1)[0]
        vam_call = denm_calls[3].split(");", 1)[0]

        for token in (
            "vehiclePkiRunDirectory",
            "vehicleRevocationDirectory",
            "DenmV3VerifyProfile::Ssem",
        ):
            with self.subTest(ssem_required=token):
                self.assertIn(token, ssem_call)

        for token in (
            "vehiclePkiRunDirectory",
            "vehicleRevocationDirectory",
            "DenmV3VerifyProfile::Srem",
        ):
            with self.subTest(srem_required=token):
                self.assertIn(token, srem_call)

        for token in (
            "vehiclePkiRunDirectory",
            "vehicleRevocationDirectory",
            "DenmV3VerifyProfile::Vehicle",
        ):
            with self.subTest(vehicle_required=token):
                self.assertIn(token, vehicle_call)

        for token in (
            "vamPkiDirectory",
            "vamRevocationDirectory",
            "DenmV3VerifyProfile::Vam",
        ):
            with self.subTest(vam_required=token):
                self.assertIn(token, vam_call)

        expected = (
            (
                "SpatemV3VerifyService",
                "spatemPkiDirectory",
                "spatemRevocationDirectory",
            ),
            (
                "CpmV3VerifyService",
                "cpmPkiDirectory",
                "cpmRevocationDirectory",
            ),
        )

        for service, pki_path, crl_path in expected:
            with self.subTest(service=service):
                start = self.dispatcher.index(
                    f"std::make_unique<{service}>("
                )
                end = self.dispatcher.index(");", start)
                call = self.dispatcher[start:end]
                self.assertIn(pki_path, call)
                self.assertIn(crl_path, call)

    def test_crl_sources_are_registered_exactly_once(self):
        for token in (
            "wrappers/vanetza/security/v2x_v3_crl_loader.cc",
            "wrappers/vanetza/security/v2x_v3_crl_manager.cc",
            "wrappers/vanetza/security/v2x_v3_crl_verifier.cc",
        ):
            with self.subTest(source=token):
                self.assertEqual(
                    self.cmake.count(token),
                    1,
                    f"CRL_SOURCE_MUST_BE_REGISTERED_EXACTLY_ONCE={token}",
                )


if __name__ == "__main__":
    unittest.main(verbosity=2)
