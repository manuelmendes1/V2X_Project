import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "support"))

from cpp_harness import build_cpp_test


def find_repository_root(start):
    resolved = start.resolve()
    for candidate in (resolved, *resolved.parents):
        if (
            (candidate / "ns3").is_file()
            and (candidate / "scratch" / "CMakeLists.txt").is_file()
        ):
            return candidate
    raise RuntimeError("Não foi possível localizar a raiz do ns-3.")


class TestSpatemRxMultiIntersection(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.root = find_repository_root(Path(__file__))
        cls.tempdir = tempfile.TemporaryDirectory(
            prefix="spatem-rx-multi-intersection-"
        )
        cls.binary = (
            Path(cls.tempdir.name) / "test_spatem_rx_multi_intersection"
        )

        integration = cls.root / "scratch/vanetza_integration"
        test_source = (
            cls.root / "scratch/test/Green/SPATEM/"
            "test_spatem_rx_multi_intersection.cc"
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

        build_cpp_test(
            test_source,
            sources,
            libraries,
            cls.binary,
            cls.root,
        )

    @classmethod
    def tearDownClass(cls):
        cls.tempdir.cleanup()

    def test_two_intersections_survive_rx_pipeline_and_replay(self):
        result = subprocess.run(
            [str(self.binary)],
            cwd=self.root,
            capture_output=True,
            text=True,
            check=False,
        )

        output = result.stdout + result.stderr
        print(output, end="")

        self.assertEqual(result.returncode, 0, msg=output)
        self.assertIn("SPATEM_RX_MULTI_INTERSECTION_TESTS=PASS", output)
        self.assertIn("intersection_count=2", output)
        self.assertIn("intersection_ids=42,43", output)
        self.assertIn("replay_entries=2", output)
        self.assertIn("replay_has_42=1", output)
        self.assertIn("replay_has_43=1", output)


if __name__ == "__main__":
    unittest.main(verbosity=2)
