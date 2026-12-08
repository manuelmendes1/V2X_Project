from pathlib import Path
import unittest


ROOT = Path(__file__).resolve().parents[4]
INTEGRATION = ROOT / "scratch/vanetza_integration"
SECURITY = INTEGRATION / "wrappers/vanetza/security"


class TestV2xV3SecurityDispatchGates(unittest.TestCase):

    @classmethod
    def setUpClass(cls):
        cls.dispatch_h = (
            SECURITY / "v2x_v3_verify_service.h"
        ).read_text()

        cls.dispatch_cc = (
            SECURITY / "v2x_v3_verify_service.cc"
        ).read_text()

        cls.profile = (
            SECURITY / "v2x_v3_security_profile.h"
        ).read_text()

        cls.denm_h = (
            SECURITY / "denm_v3_verify_service.h"
        ).read_text()

        cls.denm_cc = (
            SECURITY / "denm_v3_verify_service.cc"
        ).read_text()

        cls.context_h = (
            INTEGRATION / "context/simulation_context/simulation_context.h"
        ).read_text()

        cls.context_cc = (
            INTEGRATION / "context/simulation_context/simulation_context.cc"
        ).read_text()

        cls.entry = (
            ROOT / "scratch/v2x/v2x_sumo.cc"
        ).read_text()

        cls.vehicle_runtime = (
            INTEGRATION / "wrappers/vanetza/geonet/vanetza_geonet_adapter.cc"
        ).read_text()

        cls.cpm_runtime = (
            INTEGRATION / "cpm/emitter/cpm_rsu_runtime.cc"
        ).read_text()

        cls.vam_runtime = (
            INTEGRATION / "vam/emitter/vam_vru_runtime.cc"
        ).read_text()

        cls.spatem_runtime = (
            INTEGRATION / "spatem/emitter/spatem_rsu_runtime.cc"
        ).read_text()

        cls.cam_rx = (
            INTEGRATION / "rx/rx_verify/rx_verify.cc"
        ).read_text()

        cls.spatem_rx = (
            INTEGRATION / "spatem/rx/spatem_rx_pipeline.cc"
        ).read_text()

    def require_tokens(self, source, tokens):
        for token in tokens:
            with self.subTest(required=token):
                self.assertTrue(
                    token in source,
                    f"missing required contract token: {token}",
                )

    def test_dispatcher_uses_explicit_profile_classifier(self):
        self.require_tokens(
            self.dispatch_cc,
            (
                "v2x_v3_security_profile.h",
                "ClassifyV2xV3SecurityProfile(aid)",
                "switch",
                "V2xV3SecurityProfile::VehicleCamDenm",
                "V2xV3SecurityProfile::VamVru",
                "V2xV3SecurityProfile::SpatemRsu",
                "V2xV3SecurityProfile::CpmRsu",
                "V2xV3SecurityProfile::Unsupported",
            ),
        )

    def test_dispatcher_routes_each_profile_to_its_own_verifier(self):
        self.require_tokens(
            self.dispatch_h,
            (
                "m_vehicleVerifier",
                "m_vamVerifier",
                "m_spatemVerifier",
                "m_cpmVerifier",
            ),
        )

        self.require_tokens(
            self.dispatch_cc,
            (
                "m_vehicleVerifier->verify(request)",
                "m_vamVerifier->verify(request)",
                "m_spatemVerifier->verify(request)",
                "m_cpmVerifier->verify(request)",
            ),
        )

    def test_dispatcher_rejects_unknown_and_unconfigured_profiles(self):
        self.require_tokens(
            self.dispatch_cc,
            (
                "MakeConfigurationFailure",
                "RecordConfigurationFailure",
                "VerificationReport::Configuration_Problem",
                "verificationPerformed = true",
                "verificationSucceeded = false",
                "verifiedItsAid",
            ),
        )

        self.assertNotIn(
            "return m_denmVerifier->verify(request);",
            self.dispatch_cc,
            "dispatcher must not route all remaining AIDs to DENM",
        )

        self.assertNotIn(
            "DummyVerifyService",
            self.dispatch_cc,
            "dispatcher must not implement dummy verification fallback",
        )

        self.assertNotIn("fallbackVerifier", self.dispatch_h)

    def test_dispatcher_accepts_four_independent_pki_directories(self):
        self.require_tokens(
            self.dispatch_h,
            (
                "vehiclePkiRunDirectory",
                "spatemPkiDirectory",
                "cpmPkiDirectory",
                "vamPkiDirectory",
                "vamRevocationDirectory",
            ),
        )

    def test_global_vehicle_pki_run_directory_is_published(self):
        self.require_tokens(
            self.context_h,
            ("vehiclePkiRunDirectory",),
        )

        self.require_tokens(
            self.context_cc,
            ("vehiclePkiRunDirectory",),
        )

        self.require_tokens(
            self.entry,
            ("SimulationContext::vehiclePkiRunDirectory = vehiclePkiRunDir",),
        )

    def test_vehicle_runtime_passes_all_verification_profiles(self):
        self.require_tokens(
            self.vehicle_runtime,
            (
                "V2xV3VerifyService",
                "m_impl->vehicle.security.vehiclePkiRunDirectory",
                "SimulationContext::spatemPkiDirectory",
                "SimulationContext::cpmPkiDirectory",
                "SimulationContext::vamPkiDirectory",
                "SimulationContext::vamRevocationDirectory",
            ),
        )

    def test_cpm_runtime_passes_all_verification_profiles(self):
        self.require_tokens(
            self.cpm_runtime,
            (
                "V2xV3VerifyService",
                "SimulationContext::vehiclePkiRunDirectory",
                "SimulationContext::spatemPkiDirectory",
                "SimulationContext::cpmPkiDirectory",
                "SimulationContext::vamPkiDirectory",
                "SimulationContext::vamRevocationDirectory",
            ),
        )

    def test_spatem_runtime_uses_common_dispatcher_for_rx(self):
        self.require_tokens(
            self.spatem_runtime,
            (
                "V2xV3VerifyService",
                "SimulationContext::vehiclePkiRunDirectory",
                "SimulationContext::spatemPkiDirectory",
                "SimulationContext::cpmPkiDirectory",
                "SimulationContext::vamPkiDirectory",
                "SimulationContext::vamRevocationDirectory",
            ),
        )

    def test_vam_dispatch_never_uses_vehicle_verifier(self):
        start = self.dispatch_cc.index(
            "case V2xV3SecurityProfile::VamVru:"
        )
        end = self.dispatch_cc.index(
            "case V2xV3SecurityProfile::SpatemRsu:",
            start,
        )
        vam_case = self.dispatch_cc[start:end]

        self.assertIn("m_vamVerifier->verify(request)", vam_case)
        self.assertNotIn("m_vehicleVerifier->verify(request)", vam_case)

    def test_vam_runtime_passes_vam_pki_and_crl(self):
        start = self.vam_runtime.index(
            "std::make_unique<V2xV3VerifyService>("
        )
        end = self.vam_runtime.index(");", start)
        call = self.vam_runtime[start:end]

        self.require_tokens(
            call,
            (
                "pkiRunDirectory",
                "SimulationContext::vamRevocationDirectory",
            ),
        )
        self.assertNotIn(
            "SimulationContext::vehiclePkiRunDirectory",
            call,
        )
        self.assertNotIn(
            "vehicle.security.vehiclePkiRunDirectory",
            call,
        )

    def test_vehicle_verifier_enables_geographic_validation(self):
        self.require_tokens(
            self.denm_h,
            ("vanetza::PositionProvider& position",),
        )

        self.require_tokens(
            self.denm_cc,
            (
                "use_position_provider(&position)",
                "use_location_checker(&locationChecker)",
                "disable_location_checks(false)",
            ),
        )

    def test_cam_rx_requires_successful_v3_verification(self):
        self.require_tokens(
            self.cam_rx,
            (
                "ctx.verificationPerformed",
                "ctx.verificationSucceeded",
                "ctx.verifiedItsAid != 36",
            ),
        )

        self.assertLess(
            self.cam_rx.index("ctx.verificationPerformed"),
            self.cam_rx.index("V2xV3IdentityRegistry::Instance().Validate"),
            "V3 verdict must be checked before certificate binding",
        )

    def test_spatem_rx_requires_successful_v3_verification(self):
        self.require_tokens(
            self.spatem_rx,
            (
                "context.verificationPerformed",
                "context.verificationSucceeded",
                "context.verifiedItsAid != 137",
                "spatem_cryptographic_verification_failed",
            ),
        )

        self.assertLess(
            self.spatem_rx.index("context.verificationPerformed"),
            self.spatem_rx.index("PipelineStage::DECODE"),
            "SPATEM cryptographic verdict must be enforced before decode",
        )


if __name__ == "__main__":
    unittest.main(verbosity=2)
