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

    def test_btp_contract_preserves_raw_indication_permissions(self):
        self.assertIn(
            "std::vector<uint8_t> receivedPermissions;",
            self.btp_h,
            "BTP_RX_RAW_PERMISSIONS_FIELD_MISSING",
        )

        match = re.search(
            r"if\s*\(\s*ind\.permissions\s*\)\s*"
            r"\{(?P<body>.*?)\}",
            self.btp_cc,
            re.DOTALL,
        )
        self.assertIsNotNone(match, "BTP_INDICATION_PERMISSIONS_BLOCK_MISSING")
        body = match.group("body")
        self.assertIn(
            "data.receivedPermissions.assign(",
            body,
            "BTP_INDICATION_PERMISSION_BYTES_NOT_COPIED",
        )
        self.assertIn("ind.permissions->begin()", body)
        self.assertIn("ind.permissions->end()", body)
        self.assertIn("data.hasPermissions = true;", body)
        self.assertIn("data.permissionsSize =", body)

    def test_geonet_wrapper_preserves_permission_bytes(self):
        self.assertIn(
            "std::vector<uint8_t> receivedPermissions;",
            self.geonet_h,
            "GEONET_RX_RAW_PERMISSIONS_FIELD_MISSING",
        )
        self.assertRegex(
            self.geonet_cc,
            r"data\.receivedPermissions\s*=\s*rx\.receivedPermissions\s*;",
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
            "target.geonet.receivedPermissions = source.receivedPermissions;",
            self.runtime_cc,
            "COMMON_PERMISSION_COPY_HELPER_DROPS_BYTES",
        )
        calls = re.findall(
            r"CopyReceivedGeoNetPermissions\s*\(\s*\*ctx\s*,\s*rx\s*\)",
            self.runtime_cc,
        )
        self.assertEqual(
            len(calls),
            5,
            "PERMISSIONS_NOT_PROPAGATED_TO_ALL_FIVE_BTP_HANDLERS",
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
