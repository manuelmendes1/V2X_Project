from pathlib import Path
import unittest


ROOT = Path("/home/mmendes/final/ns-3.47")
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
            "spatem": read(SECURITY / "spatem_v3_verify_service.h"),
            "cpm": read(SECURITY / "cpm_v3_verify_service.h"),
        }

        cls.sources = {
            "vehicle": read(SECURITY / "denm_v3_verify_service.cc"),
            "spatem": read(SECURITY / "spatem_v3_verify_service.cc"),
            "cpm": read(SECURITY / "cpm_v3_verify_service.cc"),
        }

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

    def test_every_profile_loads_and_attaches_its_own_lookup(self):
        for domain, source in self.sources.items():
            with self.subTest(domain=domain):
                self.assertIn(
                    "V2xV3CrlLoader::Load(",
                    source,
                    f"{domain.upper()}_CRL_LOADER_NOT_CALLED",
                )
                self.assertIn(
                    "use_revocation_lookup(",
                    source,
                    f"{domain.upper()}_LOOKUP_NOT_ATTACHED_TO_VALIDATOR",
                )
                self.assertIn(
                    "RevocationMemoryLookup",
                    source,
                    f"{domain.upper()}_LOOKUP_OWNERSHIP_NOT_EXPLICIT",
                )

    def test_lookup_lifetime_outlasts_validator(self):
        for domain, source in self.sources.items():
            with self.subTest(domain=domain):
                required_tokens = (
                    "RevocationMemoryLookup",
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

                lookup_pos = source.index(
                    "std::unique_ptr<vanetza::security::v3::RevocationMemoryLookup> revocationLookup;"
                )
                validator_pos = source.index(
                    "vanetza::security::v3::DefaultCertificateValidator certificateValidator;"
                )
                verifier_pos = source.index(
                    "std::unique_ptr<vanetza::security::StraightVerifyService>"
                )

                self.assertLess(
                    lookup_pos,
                    validator_pos,
                    f"{domain.upper()}_LOOKUP_MUST_BE_DECLARED_BEFORE_VALIDATOR",
                )
                self.assertLess(
                    validator_pos,
                    verifier_pos,
                    f"{domain.upper()}_VALIDATOR_MUST_OUTLIVE_VERIFIER",
                )

    def test_vehicle_profile_requires_pki_and_crl_as_a_pair(self):
        source = self.sources["vehicle"]

        self.assertIn(
            "vehiclePkiRunDirectory.empty()",
            source,
        )
        self.assertIn(
            "revocationDirectory.empty()",
            source,
        )
        self.assertIn(
            "vehiclePkiConfigured",
            source,
        )

    def test_spatem_and_cpm_require_crl_with_pki(self):
        for domain, source in (
            ("spatem", self.sources["spatem"]),
            ("cpm", self.sources["cpm"]),
        ):
            with self.subTest(domain=domain):
                self.assertIn("pkiDirectory.empty()", source)
                self.assertIn("revocationDirectory.empty()", source)

    def test_dispatcher_forwards_each_domain_path_to_its_verifier(self):
        expected = (
            (
                "DenmV3VerifyService",
                "vehiclePkiRunDirectory",
                "vehicleRevocationDirectory",
            ),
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

    def test_loader_source_is_registered_exactly_once(self):
        token = "wrappers/vanetza/security/v2x_v3_crl_loader.cc"
        self.assertEqual(
            self.cmake.count(token),
            1,
            "CRL_LOADER_SOURCE_MUST_BE_REGISTERED_EXACTLY_ONCE",
        )


if __name__ == "__main__":
    unittest.main(verbosity=2)
