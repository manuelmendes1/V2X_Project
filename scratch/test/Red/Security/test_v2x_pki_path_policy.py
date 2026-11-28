from pathlib import Path
import unittest


def repository_root(start: Path) -> Path:
    for candidate in (start.resolve(), *start.resolve().parents):
        if (
            (candidate / "ns3").is_file()
            and (candidate / "scratch" / "CMakeLists.txt").is_file()
        ):
            return candidate
    raise RuntimeError("Raiz do repositório ns-3 não encontrada")


SECURITY = Path(
    "scratch/vanetza_integration/wrappers/vanetza/security"
)

SERVICES = {
    "DENM_SIGN": "denm_v3_sign_service.cc",
    "DENM_VERIFY": "denm_v3_verify_service.cc",
    "SPATEM_SIGN": "spatem_v3_sign_service.cc",
    "SPATEM_VERIFY": "spatem_v3_verify_service.cc",
    "CPM_SIGN": "cpm_v3_sign_service.cc",
    "CPM_VERIFY": "cpm_v3_verify_service.cc",
}


class TestV2xPkiPathPolicy(unittest.TestCase):

    @classmethod
    def setUpClass(cls):
        cls.root = repository_root(Path(__file__))
        cls.sources = {}

        for name, filename in SERVICES.items():
            path = cls.root / SECURITY / filename
            if not path.is_file():
                raise RuntimeError(
                    f"Serviço {name} não encontrado: {path}"
                )
            cls.sources[name] = path.read_text(encoding="utf-8")

    def test_all_six_services_use_shared_directory_validator(self):
        for name, source in self.sources.items():
            with self.subTest(service=name):
                self.assertIn(
                    '#include "v2x_pki_path_validator.h"',
                    source,
                    f"{name}: falta incluir o validador partilhado",
                )
                self.assertIn(
                    "V2xPkiPathValidator::RequireDirectory(",
                    source,
                    f"{name}: diretório PKI não usa o validador partilhado",
                )

    def test_all_six_services_use_shared_file_validator(self):
        for name, source in self.sources.items():
            with self.subTest(service=name):
                self.assertIn(
                    "V2xPkiPathValidator::RequireSecureFile(",
                    source,
                    f"{name}: ficheiros PKI não usam o validador partilhado",
                )

    def test_no_service_retains_a_local_pki_path_validator(self):
        forbidden = (
            "RequireVehiclePkiRunDirectory",
            "RequireVehiclePkiFile",
            "RequirePkiFile",
        )

        for name, source in self.sources.items():
            with self.subTest(service=name):
                for token in forbidden:
                    self.assertNotIn(
                        token,
                        source,
                        f"{name}: validador local residual: {token}",
                    )

    def test_no_service_uses_following_regular_file_checks(self):
        forbidden = (
            "std::filesystem::is_regular_file(",
            "fs::is_regular_file(",
            "std::filesystem::symlink_status(",
            "fs::symlink_status(",
        )

        for name, source in self.sources.items():
            with self.subTest(service=name):
                for token in forbidden:
                    self.assertNotIn(
                        token,
                        source,
                        f"{name}: validação local permissiva: {token}",
                    )


    def test_shared_validator_is_registered_in_cam_object_library(self):
        cmake = (self.root / "scratch/CMakeLists.txt").read_text(
            encoding="utf-8"
        )
        self.assertIn(
            "security/v2x_pki_path_validator.cc",
            cmake,
        )



if __name__ == "__main__":
    unittest.main(verbosity=2)
