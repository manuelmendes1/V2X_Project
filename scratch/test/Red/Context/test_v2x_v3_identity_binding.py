#!/usr/bin/env python3

import unittest
from pathlib import Path


def repository_root(start: Path) -> Path:
    for candidate in (start.resolve(), *start.resolve().parents):
        if (
            (candidate / ".git").exists()
            and (candidate / "scratch" / "CMakeLists.txt").is_file()
        ):
            return candidate
    raise RuntimeError("NS3_REPOSITORY_ROOT_NOT_FOUND")


class TestV2xV3IdentityBindingWiring(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.root = repository_root(Path(__file__))
        cls.integration = cls.root / "scratch/vanetza_integration"

    def source(self, relative: str) -> str:
        return (self.integration / relative).read_text(encoding="utf-8")

    def test_verifiers_record_only_the_verified_certificate_id(self):
        for name in ("denm", "spatem", "cpm"):
            source = self.source(
                f"wrappers/vanetza/security/{name}_v3_verify_service.cc"
            )
            self.assertIn("confirm.certificate_id", source, name)
            self.assertIn("verifiedCertificateIdHex", source, name)
            self.assertIn("V2xV3CertificateId::ToHex", source, name)

    def test_signers_register_certificate_digests_with_station_ids(self):
        for name in ("denm", "spatem", "cpm"):
            source = self.source(
                f"wrappers/vanetza/security/{name}_v3_sign_service.cc"
            )
            self.assertIn("V2xV3IdentityRegistry::Instance()", source, name)
            self.assertIn(".Register(", source, name)
            self.assertIn("stationId", source, name)

    def test_cam_binding_runs_after_crypto_and_before_decode(self):
        source = self.source("rx/rx_verify/rx_verify.cc")
        self.assertLess(
            source.index("CamSecurity::Verify"),
            source.index("V2xV3IdentityRegistry::Instance().Validate"),
        )

    def test_spatem_and_cpm_binding_precedes_decode(self):
        for relative in (
            "spatem/rx/spatem_rx_pipeline.cc",
            "cpm/rx/cpm_rx_pipeline.cc",
        ):
            source = self.source(relative)
            self.assertLess(
                source.index("V2xV3IdentityRegistry::Instance().Validate"),
                source.index("PipelineStage::DECODE"),
            )

    def test_denm_resolves_origin_before_decode_and_binding(self):
        source = self.source("denm/rx/denm_rx_pipeline.cc")
        self.assertLess(
            source.index("VehicleRegistry::Instance().GetByMid"),
            source.index("PipelineStage::DECODE"),
        )
        self.assertLess(
            source.index("V2xV3IdentityRegistry::Instance().Validate"),
            source.index("PipelineStage::DECODE"),
        )


if __name__ == "__main__":
    unittest.main(verbosity=2)
