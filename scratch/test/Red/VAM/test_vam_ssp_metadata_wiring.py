from pathlib import Path
import re
import unittest


ROOT = Path(__file__).resolve().parents[4]
INTEGRATION = ROOT / "scratch/vanetza_integration"


class TestVamSspMetadataWiring(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.btp_h = (
            INTEGRATION
            / "wrappers/vanetza/btp/vanetza_btp_adapter.h"
        ).read_text(encoding="utf-8")
        cls.btp_cc = (
            INTEGRATION
            / "wrappers/vanetza/btp/vanetza_btp_adapter.cc"
        ).read_text(encoding="utf-8")
        cls.geonet_h = (
            INTEGRATION
            / "wrappers/vanetza/geonet/vanetza_geonet_adapter.h"
        ).read_text(encoding="utf-8")
        cls.geonet_cc = (
            INTEGRATION
            / "wrappers/vanetza/geonet/vanetza_geonet_adapter.cc"
        ).read_text(encoding="utf-8")
        cls.context_h = (
            INTEGRATION
            / "rx/rx_context/geonet_rx_context.h"
        ).read_text(encoding="utf-8")
        cls.runtime_cc = (
            INTEGRATION
            / "vanetza_runtime/vanetza_runtime.cc"
        ).read_text(encoding="utf-8")
        cls.permissions_h = (
            INTEGRATION
            / "rx/rx_context/geonet_rx_permissions.h"
        ).read_text(encoding="utf-8")

    def test_shared_helpers_preserve_presence_size_and_bytes(self):
        # The C++ integration harness exercises these helpers with absent,
        # present-empty and present-nonempty values. Keep this source contract
        # aligned with the common implementation used by production adapters.
        self.assertIn("target.hasPermissions = false;", self.permissions_h)
        self.assertIn("target.permissionsSize = 0;", self.permissions_h)
        self.assertIn("target.receivedPermissions.clear();", self.permissions_h)
        self.assertIn("if (source)", self.permissions_h)
        self.assertIn("target.hasPermissions = true;", self.permissions_h)
        self.assertIn("source->begin()", self.permissions_h)
        self.assertIn("source->end()", self.permissions_h)
        self.assertIn(
            "target.permissionsSize = target.receivedPermissions.size();",
            self.permissions_h,
        )
        self.assertIn("target.hasPermissions = source.hasPermissions;", self.permissions_h)
        self.assertIn(
            "target.receivedPermissions = source.receivedPermissions;",
            self.permissions_h,
        )

    def test_btp_contract_preserves_raw_indication_permissions(self):
        self.assertIn(
            "std::vector<uint8_t> receivedPermissions;",
            self.btp_h,
            "BTP_RX_RAW_PERMISSIONS_FIELD_MISSING",
        )
        self.assertIn(
            "detail::CaptureRawGeoNetPermissions(ind.permissions, data);",
            self.btp_cc,
            "BTP_INDICATION_PERMISSION_BYTES_NOT_COPIED",
        )

    def test_geonet_wrapper_preserves_permission_bytes(self):
        self.assertIn(
            "std::vector<uint8_t> receivedPermissions;",
            self.geonet_h,
            "GEONET_RX_RAW_PERMISSIONS_FIELD_MISSING",
        )
        self.assertIn(
            "detail::CopyRawGeoNetPermissions(rx, data);",
            self.geonet_cc,
            "GEONET_WRAPPER_DROPS_PERMISSION_BYTES",
        )

    def test_neutral_geonet_context_keeps_raw_permissions_and_provenance(self):
        self.assertIn(
            "#include <vector>",
            self.context_h,
            "GEONET_RX_CONTEXT_VECTOR_INCLUDE_MISSING",
        )
        self.assertIn(
            "std::vector<uint8_t> receivedPermissions;",
            self.context_h,
            "PACKET_CONTEXT_RAW_PERMISSIONS_FIELD_MISSING",
        )
        self.assertRegex(
            self.context_h,
            r"(untrusted|not an authorization|authorization result)[\s\S]{0,240}"
            r"receivedPermissions",
            "RAW_PERMISSIONS_PROVENANCE_COMMENT_MISSING",
        )

    def test_all_application_handlers_copy_permissions_into_packet_context(self):
        self.assertRegex(
            self.runtime_cc,
            r"void\s+CopyReceivedGeoNetPermissions\s*\(",
            "COMMON_PERMISSION_COPY_HELPER_MISSING",
        )
        self.assertIn(
            "detail::CopyRawGeoNetPermissions(source, target.geonet);",
            self.runtime_cc,
            "COMMON_PERMISSION_COPY_HELPER_DROPS_BYTES",
        )
        calls = re.findall(
            r"CopyReceivedGeoNetPermissions\s*\(\s*\*ctx\s*,\s*rx\s*\)",
            self.runtime_cc,
        )
        handler_markers = re.findall(
            r"ctx->btpDestinationPort\s*=\s*rx\.destinationPort",
            self.runtime_cc,
        )
        self.assertGreaterEqual(
            len(handler_markers),
            5,
            "EXPECTED_AT_LEAST_FIVE_BTP_HANDLERS",
        )
        self.assertEqual(
            len(calls),
            len(handler_markers),
            "PERMISSIONS_NOT_PROPAGATED_TO_ALL_BTP_HANDLERS",
        )

    def test_raw_permissions_are_not_mistaken_for_a_security_verdict(self):
        self.assertIn(
            "untrusted",
            self.context_h.lower(),
            "RAW_GN_PERMISSIONS_MUST_BE_MARKED_UNTRUSTED",
        )
        self.assertNotIn(
            "verificationSucceeded = true",
            self.runtime_cc,
            "GEO_NETWORKING_PERMISSIONS_MUST_NOT_CREATE_A_VERIFY_VERDICT",
        )


if __name__ == "__main__":
    unittest.main(verbosity=2)
