from pathlib import Path
import unittest


ROOT = Path(__file__).resolve().parents[4]

RUNTIMES = {
    "VEHICLE_CAM_DENM": (
        ROOT
        / "scratch/vanetza_integration/wrappers/vanetza/geonet/"
        "vanetza_geonet_adapter.cc"
    ),
    "SPATEM_RSU": (
        ROOT
        / "scratch/vanetza_integration/spatem/emitter/"
        "spatem_rsu_runtime.cc"
    ),
    "CPM_RSU": (
        ROOT
        / "scratch/vanetza_integration/cpm/emitter/"
        "cpm_rsu_runtime.cc"
    ),
}

STRICT_ASSIGNMENT = (
    "itsGnSnDecapResultHandling = "
    "vanetza::geonet::SecurityDecapHandling::Strict"
)


class TestGeoNetStrictDecapPolicy(unittest.TestCase):

    def test_all_security_runtimes_explicitly_configure_strict(self):
        for runtime_name, path in RUNTIMES.items():
            with self.subTest(runtime=runtime_name):
                source = path.read_text()

                self.assertIn(
                    STRICT_ASSIGNMENT,
                    source,
                    f"{runtime_name} does not explicitly configure Strict",
                )

                security_position = source.index("itsGnSecurity = true")
                strict_position = source.index(STRICT_ASSIGNMENT)
                router_position = source.index(
                    "make_unique<vanetza::geonet::Router>"
                )

                self.assertLess(
                    security_position,
                    strict_position,
                    f"{runtime_name}: Strict must follow security activation",
                )
                self.assertLess(
                    strict_position,
                    router_position,
                    f"{runtime_name}: Strict must be set before Router creation",
                )

                self.assertNotIn(
                    "SecurityDecapHandling::Non_Strict",
                    source,
                    f"{runtime_name} must not configure Non_Strict",
                )


if __name__ == "__main__":
    unittest.main(verbosity=2)
