from pathlib import Path
import unittest


ROOT = Path(__file__).resolve().parents[4]
INTEGRATION = ROOT / "scratch/vanetza_integration"


class TestSpatemRuntimeSecurityWiring(unittest.TestCase):

    @classmethod
    def setUpClass(cls):
        cls.runtime = (
            INTEGRATION / "spatem/emitter/spatem_rsu_runtime.cc"
        ).read_text()
        cls.entry = (ROOT / "scratch/v2x/v2x_sumo.cc").read_text()
        cls.context_h = (
            INTEGRATION / "context/simulation_context/simulation_context.h"
        ).read_text()
        cls.context_cc = (
            INTEGRATION / "context/simulation_context/simulation_context.cc"
        ).read_text()

    def test_spatem_runtime_uses_real_signer_and_common_v3_dispatcher(self):
        for token in (
            "spatem_v3_sign_service.h",
            "v2x_v3_verify_service.h",
            "SpatemV3SignService",
            "V2xV3VerifyService",
            "SimulationContext::spatemPkiDirectory",
            "SimulationContext::vamPkiDirectory",
            "SimulationContext::vamRevocationDirectory",
        ):
            with self.subTest(required=token):
                self.assertIn(token, self.runtime)

        self.assertNotIn("DummySignService", self.runtime)
        self.assertNotIn("DenmV3VerifyService", self.runtime)
        self.assertNotIn("SpatemV3VerifyService", self.runtime)

    def test_spatem_runtime_fails_closed_without_pki(self):
        self.assertIn(
            "SimulationContext::spatemPkiDirectory.empty()",
            self.runtime,
        )
        self.assertIn("SPATEM_PKIDIR_REQUIRED", self.runtime)

    def test_spatem_pki_is_exposed_as_command_line_option(self):
        self.assertIn('"spatemPkiDir"', self.entry)
        self.assertIn("spatemPkiDir);", self.entry)

    def test_spatem_pki_is_required_when_spatem_is_enabled(self):
        self.assertIn(
            "enableSpatem && spatemPkiDir.empty()",
            self.entry,
        )
        self.assertIn("SPATEM_PKIDIR_REQUIRED", self.entry)

    def test_spatem_pki_is_published_to_simulation_context(self):
        self.assertIn("spatemPkiDirectory", self.context_h)
        self.assertIn("spatemPkiDirectory", self.context_cc)
        self.assertIn(
            "SimulationContext::spatemPkiDirectory =",
            self.entry,
        )
        self.assertIn(
            "SimulationContext::ResolvePkiRunDirectory(",
            self.entry,
        )
        self.assertIn('"spatem-root.cert"', self.entry)


if __name__ == "__main__":
    unittest.main(verbosity=2)
