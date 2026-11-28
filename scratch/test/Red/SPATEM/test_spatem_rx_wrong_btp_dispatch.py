import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path


def find_repository_root(start):
    resolved = start.resolve()

    for candidate in (resolved, *resolved.parents):
        if (
            (candidate / "ns3").is_file()
            and (candidate / "scratch" / "CMakeLists.txt").is_file()
        ):
            return candidate

    raise RuntimeError("Não foi possível localizar a raiz do ns-3.")


class TestSpatemRxWrongBtpDispatch(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.root = find_repository_root(Path(__file__))
        cls.tempdir = tempfile.TemporaryDirectory(
            prefix="spatem-rx-wrong-btp-"
        )
        cls.binary = (
            Path(cls.tempdir.name) / "test_spatem_rx_wrong_btp_dispatch"
        )

        compiler = shutil.which("g++-11") or shutil.which("g++")
        if not compiler:
            raise RuntimeError("Não foi encontrado g++-11 nem g++.")

        integration = cls.root / "scratch/vanetza_integration"
        test_source = (
            cls.root / "scratch/test/Red/SPATEM/"
            "test_spatem_rx_wrong_btp_dispatch.cc"
        )

        sources = [
            integration / "spatem/rx/spatem_rx_pipeline.cc",
            integration / "spatem/replay/spatem_replay_protection.cc",
            integration / "wrappers/vanetza/spatem/vanetza_spatem_codec.cc",
            integration / "wrappers/vanetza/spatem/spatem_asn1_builder.cc",
            integration / "wrappers/vanetza/spatem/spatem_converter.cc",
            integration / "wrappers/vanetza/spatem/uper/spatem_uper_encoder.cc",
            integration / "wrappers/vanetza/spatem/uper/spatem_uper_decoder.cc",
            integration / "wrappers/vanetza/security/v2x_v3_certificate_id.cc",
            integration / "context/its_station_identity/v2x_v3_identity_registry.cc",
            integration / "context/packet/packet_context.cc",
            integration / "context/packet/packet_payload.cc",
            integration / "context/packet/packet_types.cc",
            integration / "context/its_time/its_start_time_parser.cc",
            integration / "context/its_time/its_time_converter.cc",
        ]

        libraries = [
            "-lvanetza_access",
            "-lvanetza_asn1",
            "-lvanetza_asn1_its",
            "-lvanetza_asn1_security",
            "-lvanetza_asn1_support",
            "-lvanetza_btp",
            "-lvanetza_common",
            "-lvanetza_dcc",
            "-lvanetza_facilities",
            "-lvanetza_geonet",
            "-lvanetza_gnss",
            "-lvanetza_net",
            "-lvanetza_security",
            "-lssl",
            "-lcrypto",
        ]

        command = [
            compiler,
            "-std=c++23",
            "-O0",
            "-g",
            f"-I{cls.root / 'scratch'}",
            f"-I{cls.root / 'build/include'}",
            f"-I{integration}",
            "-I/usr/local/include",
            "-I/usr/local/include/vanetza",
            "-I/usr/local/include/vanetza/asn1",
            "-I/usr/local/include/vanetza/asn1/support",
            str(test_source),
            *(str(source) for source in sources),
            "-L/usr/local/lib",
            "-Wl,-rpath,/usr/local/lib",
            *libraries,
            "-o",
            str(cls.binary),
        ]

        compiled = subprocess.run(
            command,
            cwd=cls.root,
            capture_output=True,
            text=True,
            check=False,
        )

        if compiled.returncode != 0:
            raise RuntimeError(
                "Compilação do teste C++ falhou.\n"
                f"Comando: {' '.join(command)}\n"
                f"STDOUT:\n{compiled.stdout}\n"
                f"STDERR:\n{compiled.stderr}"
            )

    @classmethod
    def tearDownClass(cls):
        cls.tempdir.cleanup()

    def test_wrong_btp_port_rejected_before_decode_replay_and_delivery(self):
        result = subprocess.run(
            [str(self.binary)],
            cwd=self.root,
            capture_output=True,
            text=True,
            check=False,
        )

        self.assertEqual(
            result.returncode,
            0,
            msg=f"STDOUT:\n{result.stdout}\nSTDERR:\n{result.stderr}",
        )
        self.assertIn("SPATEM_WRONG_BTP_DISPATCH_TESTS=PASS", result.stdout)
        self.assertIn("SPATEM_WRONG_BTP_DISPATCH_PASSED=1", result.stdout)
        self.assertIn("stage=BTP_RX", result.stdout)
        self.assertIn("reason=\"invalid_spatem_btp_port\"", result.stdout)
        self.assertIn("replay_entries=0", result.stdout)

        print(result.stdout, end="")


if __name__ == "__main__":
    unittest.main(verbosity=2)
