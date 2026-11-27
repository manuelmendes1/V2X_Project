from pathlib import Path
import unittest


ROOT = Path(__file__).resolve().parents[4]
SECURITY = ROOT / "scratch/vanetza_integration/wrappers/vanetza/security"
DISPATCHER = SECURITY / "v2x_v3_verify_service.cc"


class TestV2xV3SecurityVersionGate(unittest.TestCase):

    @classmethod
    def setUpClass(cls):
        cls.dispatcher = DISPATCHER.read_text()
        cls.version_header = (
            SECURITY / "v2x_v3_security_version.h"
        ).read_text()

    def test_dispatcher_checks_envelope_version_before_aid_routing(self):
        version_call = (
            "EvaluateV2xV3SecurityVersionGate(request.secured_message)"
        )
        profile_call = "ClassifyV2xV3SecurityProfile(aid)"

        self.assertIn(
            version_call,
            self.dispatcher,
            "dispatcher does not use the shared V2/V3 security policy",
        )
        self.assertIn(
            "V2xV3SecurityVersionGateResult::AcceptV3",
            self.dispatcher,
            "dispatcher does not require the V3 gate result",
        )
        self.assertLess(
            self.dispatcher.index(version_call),
            self.dispatcher.index(profile_call),
            "version gate must execute before AID profile dispatch",
        )

    def test_shared_policy_uses_real_variant_visitor(self):
        self.assertIn("SecuredMessageView", self.version_header)
        self.assertIn("securedMessage.apply_visitor(visitor)", self.version_header)
        self.assertIn(
            "EvaluateV2xV3SecurityVersionGate",
            self.version_header,
        )
        self.assertIn(
            "V2xV3SecurityVersionGateResult::RejectV2",
            self.version_header,
        )
        self.assertIn(
            "V2xV3SecurityVersionGateResult::AcceptV3",
            self.version_header,
        )

    def test_v2_rejection_uses_incompatible_protocol_and_records_failure(self):
        self.assertIn(
            "VerificationReport::Incompatible_Protocol",
            self.dispatcher,
            "V2 envelopes must be rejected as an incompatible protocol",
        )
        self.assertIn(
            "RecordVerificationFailure",
            self.dispatcher,
            "V2 rejection must be recorded in PacketContext",
        )

    def test_v2_rejection_is_fail_closed(self):
        version_call = (
            "EvaluateV2xV3SecurityVersionGate(request.secured_message)"
        )
        profile_call = "ClassifyV2xV3SecurityProfile(aid)"

        gate_start = self.dispatcher.index(version_call)
        gate_end = self.dispatcher.index(profile_call, gate_start)
        version_gate = self.dispatcher[gate_start:gate_end]

        self.assertIn(
            "versionGate != V2xV3SecurityVersionGateResult::AcceptV3",
            version_gate,
        )
        self.assertIn(
            "RecordVerificationFailure(aid, report)",
            version_gate,
        )
        self.assertIn(
            "MakeVerificationFailure(aid, report)",
            version_gate,
        )

        handler_start = self.dispatcher.index(
            "RecordVerificationFailure(\n    vanetza::ItsAid aid,"
        )
        handler_end = self.dispatcher.index(
            "RecordConfigurationFailure",
            handler_start,
        )
        failure_handler = self.dispatcher[handler_start:handler_end]

        self.assertIn("verificationPerformed = true", failure_handler)
        self.assertIn("verificationSucceeded = false", failure_handler)
        self.assertIn("verificationReport", failure_handler)
        self.assertIn("verifiedItsAid", failure_handler)


if __name__ == "__main__":
    unittest.main(verbosity=2)
