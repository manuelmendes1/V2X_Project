from pathlib import Path
import unittest


ROOT = Path(__file__).resolve().parents[4]
INTEGRATION = ROOT / "scratch/vanetza_integration"
SECURITY = INTEGRATION / "wrappers/vanetza/security"


def function_body(source, marker, occurrence=0):
    """Extract a C++ function body using brace balancing."""
    start = -1
    offset = 0

    for _ in range(occurrence + 1):
        start = source.find(marker, offset)
        if start < 0:
            raise AssertionError(f"function marker not found: {marker}")
        offset = start + len(marker)

    opening = source.find("{", start)
    if opening < 0:
        raise AssertionError(f"function body not found: {marker}")

    depth = 0
    for index in range(opening, len(source)):
        if source[index] == "{":
            depth += 1
        elif source[index] == "}":
            depth -= 1
            if depth == 0:
                return source[opening + 1:index]

    raise AssertionError(f"unbalanced function body: {marker}")


class TestVehicleRxOnlyContract(unittest.TestCase):

    @classmethod
    def setUpClass(cls):
        cls.context_h = (
            INTEGRATION / "context/simulation_context/simulation_context.h"
        ).read_text()
        cls.context_cc = (
            INTEGRATION / "context/simulation_context/simulation_context.cc"
        ).read_text()

        cls.entry = (ROOT / "scratch/v2x/v2x_sumo.cc").read_text()

        cls.initializer = (
            INTEGRATION
            / "context/vehicle_security/vehicle_security_initializer/"
              "vehicle_security_initializer.cc"
        ).read_text()

        cls.runtime_h = (
            INTEGRATION / "vanetza_runtime/vanetza_runtime.h"
        ).read_text()
        cls.runtime_cc = (
            INTEGRATION / "vanetza_runtime/vanetza_runtime.cc"
        ).read_text()

        cls.geonet = (
            INTEGRATION
            / "wrappers/vanetza/geonet/vanetza_geonet_adapter.cc"
        ).read_text()

        cls.position_h = (
            INTEGRATION
            / "wrappers/vanetza/position/ns3_position_provider.h"
        ).read_text()
        cls.position_cc = (
            INTEGRATION
            / "wrappers/vanetza/position/ns3_position_provider.cc"
        ).read_text()

        cls.access_h = (
            INTEGRATION / "wrappers/vanetza/access/ns3_access_adapter.h"
        ).read_text()
        cls.access_cc = (
            INTEGRATION / "wrappers/vanetza/access/ns3_access_adapter.cc"
        ).read_text()

        cls.denm_verify = (
            SECURITY / "denm_v3_verify_service.cc"
        ).read_text()

    def test_rx_only_mode_is_explicit_and_defaults_to_disabled(self):
        self.assertIn("vehicleRxOnly", self.context_h)
        self.assertIn("vehicleRxOnly", self.context_cc)
        self.assertIn("vehicleRxOnly = false", self.context_cc)

        self.assertIn("bool vehicleRxOnly = false", self.entry)
        self.assertIn('"vehicleRxOnly"', self.entry)
        self.assertIn(
            "SimulationContext::vehicleRxOnly = vehicleRxOnly",
            self.entry,
        )

    def test_rx_only_cli_rejects_enabled_cam_or_denm(self):
        self.assertIn("vehicleRxOnly", self.entry)
        self.assertIn("enableCam", self.entry)
        self.assertIn("enableDenm", self.entry)

        self.assertTrue(
            "vehicleRxOnly && (enableCam || enableDenm)" in self.entry
            or (
                "vehicleRxOnly" in self.entry
                and "enableCam" in self.entry
                and "enableDenm" in self.entry
                and "RX_ONLY" in self.entry
            ),
            "RX-only must reject a configuration that enables CAM or DENM",
        )

    def test_rx_only_requires_spatem_trust_material_and_its_time(self):
        self.assertIn("vehicleRxOnly", self.entry)
        self.assertIn("spatemPkiDir", self.entry)
        self.assertIn("spatemRevocationDir", self.entry)
        self.assertIn("itsStartTime", self.entry)
        self.assertIn("SimulationContext::itsEpoch", self.entry)
        self.assertIn("SPATEM_PKIDIR_REQUIRED", self.entry)
        self.assertIn("SPATEM_CRL_REQUIRED", self.entry)

    def test_security_initializer_skips_all_vehicle_credential_provisioning(self):
        body = function_body(
            self.initializer,
            "VehicleSecurityInitializer::Initialize(",
        )

        rx_guard = body.find("SimulationContext::vehicleRxOnly")
        strict_pki = body.find("g_vehiclePkiConfiguration.enabled")

        self.assertGreaterEqual(rx_guard, 0)
        self.assertGreaterEqual(strict_pki, 0)
        self.assertLess(
            rx_guard,
            strict_pki,
            "RX-only must be handled before strict vehicle PKI discovery",
        )

        rx_branch = body[rx_guard:strict_pki]
        self.assertIn("credentialPool.SetCredentials({})", rx_branch)
        self.assertNotIn("GenerateEcdsaKeyAndCert", rx_branch)

    def test_runtime_blocks_prepare_tx_and_both_btp_tx_overloads(self):
        self.assertIn("m_txEnabled", self.runtime_h)
        self.assertIn(
            "m_txEnabled = !SimulationContext::vehicleRxOnly",
            self.runtime_cc,
        )

        prepare = function_body(
            self.runtime_cc,
            "VanetzaRuntime::PrepareTx()",
        )
        send_request = function_body(
            self.runtime_cc,
            "VanetzaRuntime::SendBtpB(\n"
            "    PacketContext& context,\n"
            "    const BtpTxRequest& request",
        )
        send_legacy = function_body(
            self.runtime_cc,
            "VanetzaRuntime::SendBtpB(\n"
            "    PacketContext& context,\n"
            "    uint16_t destinationPort",
        )

        for name, body in (
            ("PrepareTx", prepare),
            ("SendBtpB(request)", send_request),
            ("SendBtpB(port)", send_legacy),
        ):
            with self.subTest(entry_point=name):
                self.assertIn("m_txEnabled", body)
                self.assertIn("return false", body)

    def test_geonet_adapter_rejects_signing_and_blocks_direct_tx(self):
        self.assertIn("RejectingSignService", self.geonet)
        self.assertIn("SignConfirmError::No_Service", self.geonet)

        send_request = function_body(
            self.geonet,
            "VanetzaGeoNetAdapter::SendBtpB(",
            occurrence=0,
        )
        send_legacy = function_body(
            self.geonet,
            "VanetzaGeoNetAdapter::SendBtpB(",
            occurrence=1,
        )

        for name, body in (
            ("GeoNet SendBtpB(request)", send_request),
            ("GeoNet SendBtpB(port)", send_legacy),
        ):
            with self.subTest(entry_point=name):
                self.assertIn("txEnabled", body)
                self.assertIn("return false", body)

    def test_rx_only_keeps_verification_and_disables_beaconing(self):
        self.assertIn("SimulationContext::spatemPkiDirectory", self.geonet)
        self.assertIn("SimulationContext::cpmPkiDirectory", self.geonet)
        self.assertIn("SimulationContext::vamPkiDirectory", self.geonet)
        self.assertIn("SimulationContext::vehicleRevocationDirectory", self.geonet)
        self.assertIn("SimulationContext::spatemRevocationDirectory", self.geonet)
        self.assertIn("SimulationContext::cpmRevocationDirectory", self.geonet)
        self.assertIn("SimulationContext::vamRevocationDirectory", self.geonet)
        self.assertIn("V2xV3VerifyService", self.geonet)
        self.assertIn("itsGnSecurity = true", self.geonet)
        self.assertIn("SecurityDecapHandling::Strict", self.geonet)
        self.assertIn(
            "m_impl->mib->vanetzaDisableBeaconing = rxOnly",
            self.geonet,
        )

    def test_access_adapter_blocks_vehicle_tx_only(self):
        self.assertIn("bool txEnabled = true", self.access_h)
        self.assertIn("bool m_txEnabled = true", self.access_h)

        vehicle_ctor = function_body(
            self.access_cc,
            "VehicleState& vehicle,",
        )
        self.assertIn("m_txEnabled = txEnabled", vehicle_ctor)
        self.assertRegex(
            self.geonet,
            r"make_unique<Ns3AccessAdapter>\(\s*"
            r"m_impl->vehicle,\s*\*m_impl->mib,\s*"
            r"\*m_impl->router,\s*m_impl->txEnabled\s*\)",
        )

        body = function_body(
            self.access_cc,
            "Ns3AccessAdapter::request(",
        )
        self.assertIn("if (!m_txEnabled)", body)
        self.assertIn("ACCESS_TX_FAIL", body)
        self.assertIn('completeFailure("vehicle_rx_only")', body)
        self.assertLess(
            body.find("if (!m_txEnabled)"),
            body.find("SerializePacket"),
            "RX-only must reject before serialization",
        )

    def test_position_fix_uses_the_absolute_its_clock_domain(self):
        self.assertIn("vanetza::Clock::time_point", self.position_h)
        self.assertIn("m_itsStartTime", self.position_h)
        self.assertIn("ItsTimeConverter::Resolve", self.position_cc)

        self.assertIn(
            "m_impl->itsStartTime",
            self.geonet,
            "GeoNetworking runtime must provide its absolute start time "
            "to the position provider",
        )

    def test_denm_verifier_rejects_aids_outside_cam_and_denm_profiles(self):
        body = function_body(
            self.denm_verify,
            "DenmV3VerifyService::verify(",
        )

        self.assertIn("aid == 37", body)
        self.assertIn("aid == 36", body)
        self.assertIn(
            "VerificationReport::Configuration_Problem",
            body,
            "Unsupported AIDs must return a configuration failure",
        )

        self.assertNotIn(
            "fallbackVerifier->verify(request)",
            body,
            "Current V3 verification must not use a dummy fallback",
        )

        self.assertIn("verificationPerformed", body)
        self.assertIn("verificationSucceeded", body)
        self.assertIn("verifiedItsAid", body)


    def test_station_access_endpoints_remain_tx_enabled(self):
        self.assertIn("bool m_txEnabled = true", self.access_h)

        station_ctor = function_body(
            self.access_cc,
            "ItsStationState& station,",
        )
        self.assertNotIn("m_txEnabled = false", station_ctor)

        for relative in (
            "spatem/emitter/spatem_rsu_runtime.cc",
            "cpm/emitter/cpm_rsu_runtime.cc",
            "vam/emitter/vam_vru_runtime.cc",
        ):
            endpoint = (INTEGRATION / relative).read_text()
            with self.subTest(endpoint=relative):
                self.assertIn("m_endpoint.StationState()", endpoint)


    def test_rx_only_requires_vehicle_trust_without_credential_mapping(self):
        validation_start = self.entry.index(
            "// The explicit vehicle PKI configuration is an atomic pair."
        )
        validation_end = self.entry.index(
            "// Load the optional network projection",
            validation_start,
        )
        validation = self.entry[validation_start:validation_end]

        self.assertIn(
            "VEHICLE_TRUST_PKI_REQUIRED",
            validation,
            "RX_ONLY_MUST_REQUIRE_VEHICLE_TRUST_PKI",
        )
        self.assertIn(
            "vehicleTrustConfigured",
            validation,
            "VEHICLE_TRUST_CONFIGURATION_MUST_BE_DISTINCT_FROM_CREDENTIALS",
        )
        self.assertIn(
            "VEHICLE_CRL_REQUIRED",
            validation,
            "RX_ONLY_MUST_REQUIRE_VEHICLE_CRL",
        )
        self.assertIn(
            'SimulationController::ConfigureVehiclePki(\n'
            '                "",\n'
            '                "",',
            validation,
            "RX_ONLY_MUST_CLEAR_ACTIVE_VEHICLE_CREDENTIAL_CONFIGURATION",
        )

    def test_vehicle_verifier_uses_shared_vehicle_trust_directory(self):
        start = self.geonet.index(
            "std::make_unique<V2xV3VerifyService>("
        )
        end = self.geonet.index(");", start)
        verifier_call = self.geonet[start:end]

        self.assertIn(
            "SimulationContext::vehiclePkiRunDirectory",
            verifier_call,
            "VEHICLE_RX_VERIFIER_MUST_USE_SHARED_TRUST_DIRECTORY",
        )
        self.assertNotIn(
            "m_impl->vehicle.security.vehiclePkiRunDirectory",
            verifier_call,
            "VEHICLE_RX_VERIFIER_MUST_NOT_DEPEND_ON_ACTIVE_SIGNING_CREDENTIAL",
        )


if __name__ == "__main__":
    unittest.main(verbosity=2)
