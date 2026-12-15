from pathlib import Path
import unittest


def repository_root(start: Path) -> Path:
    for candidate in (start.resolve(), *start.resolve().parents):
        if (
            (candidate / "ns3").is_file()
            and (candidate / "scratch" / "CMakeLists.txt").is_file()
        ):
            return candidate
    raise RuntimeError("Raiz do repositorio ns-3 não encontrada")


def extract_block(source: str, marker: str) -> str:
    marker_pos = source.find(marker)
    if marker_pos < 0:
        raise AssertionError(f"Bloco não encontrado: {marker}")

    open_pos = source.find("{", marker_pos)
    if open_pos < 0:
        raise AssertionError(f"Bloco sem '{{': {marker}")

    depth = 0
    for pos in range(open_pos, len(source)):
        if source[pos] == "{":
            depth += 1
        elif source[pos] == "}":
            depth -= 1
            if depth == 0:
                return source[open_pos + 1:pos]

    raise AssertionError(f"Bloco não terminado: {marker}")


class TestVehicleV3VerifyDispatch(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        root = repository_root(Path(__file__))
        path = (
            root
            / "scratch/vanetza_integration/wrappers/vanetza/security/"
            "denm_v3_verify_service.cc"
        )
        cls.source = path.read_text(encoding="utf-8")
        start = cls.source.index("DenmV3VerifyService::verify(")
        end = cls.source.index("\n} // namespace ns3", start)
        cls.verify_method = cls.source[start:end]

    def test_cam_aid36_is_vehicle_profile_only(self):
        marker = "if (aid == 36 &&"
        marker_pos = self.verify_method.index(marker)
        condition_end = self.verify_method.index("{", marker_pos)
        condition = self.verify_method[marker_pos:condition_end]

        self.assertIn(
            "m_impl->profile == DenmV3VerifyProfile::Vehicle",
            condition,
        )
        self.assertIn("m_impl->pkiConfigured", condition)

        body = extract_block(self.verify_method, marker)
        self.assertIn("m_impl->realVerifier->verify(request)", body)
        self.assertIn("RxBridgeContext::Current()", body)
        self.assertIn("ctx->verificationPerformed = true", body)
        self.assertIn("ctx->verifiedItsAid", body)
        self.assertIn("CAM_V3_VERIFY", body)

    def test_denm_aid37_is_vehicle_profile_only(self):
        self.assertIn(
            "const bool isVehicleDenm =\n"
            "        m_impl->profile == DenmV3VerifyProfile::Vehicle && aid == 37;",
            self.verify_method,
        )
        marker = "if ((isVehicleDenm || isVam || isSrem || isSsem) && m_impl->pkiConfigured)"
        body = extract_block(self.verify_method, marker)
        self.assertIn("m_impl->realVerifier->verify(request)", body)
        self.assertIn("ctx->verifiedItsAid", body)
        self.assertIn("DENM_V3", self.source)

    def test_vam_aid638_is_vam_profile_only(self):
        self.assertIn(
            "const bool isVam =\n"
            "        m_impl->profile == DenmV3VerifyProfile::Vam && aid == 638;",
            self.verify_method,
        )
        marker = "if ((isVehicleDenm || isVam || isSrem || isSsem) && m_impl->pkiConfigured)"
        body = extract_block(self.verify_method, marker)
        self.assertIn("m_impl->EnsureCrlValid(aid)", body)
        self.assertIn("m_impl->realVerifier->verify(request)", body)
        self.assertIn("VAM_V3", self.source)

    def test_srem_aid140_is_srem_profile_only(self):
        self.assertIn(
            "const bool isSrem =\n"
            "        m_impl->profile == DenmV3VerifyProfile::Srem && aid == 140;",
            self.verify_method,
        )
        marker = "if ((isVehicleDenm || isVam || isSrem || isSsem) && m_impl->pkiConfigured)"
        body = extract_block(self.verify_method, marker)
        self.assertIn("m_impl->realVerifier->verify(request)", body)
        self.assertIn("SREM_V3", self.source)

    def test_vehicle_profile_rejects_vam_and_unknown_aids(self):
        self.assertIn(
            'const char* rejectionReason = "aid_not_permitted_for_profile";',
            self.verify_method,
        )
        self.assertIn(
            "m_impl->profile == DenmV3VerifyProfile::Vehicle",
            self.verify_method,
        )
        self.assertIn(
            "VerificationReport::Configuration_Problem",
            self.verify_method,
        )
        self.assertIn("ctx->verificationSucceeded = false", self.verify_method)
        self.assertIn("ctx->verifiedItsAid", self.verify_method)

    def test_unconfigured_vehicle_profile_fails_closed(self):
        self.assertIn(
            'rejectionReason = "vehicle_pki_not_configured";',
            self.verify_method,
        )
        self.assertNotIn("DummyVerifyService", self.source)
        self.assertNotIn("fallbackVerifier", self.source)


if __name__ == "__main__":
    unittest.main(verbosity=2)
