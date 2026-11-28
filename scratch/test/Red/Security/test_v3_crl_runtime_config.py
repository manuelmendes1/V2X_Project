#!/usr/bin/env python3

from pathlib import Path
import unittest


ROOT = Path(__file__).resolve().parents[4]


def source(relative_path):
    path = ROOT / relative_path
    if not path.is_file():
        raise AssertionError(f"Source file not found: {path}")
    return path.read_text(encoding="utf-8")


class V3CrlRuntimeConfigContract(unittest.TestCase):

    @classmethod
    def setUpClass(cls):
        cls.main = source("scratch/v2x/v2x_sumo.cc")

        cls.context_h = source(
            "scratch/vanetza_integration/context/"
            "simulation_context/simulation_context.h"
        )
        cls.context_cc = source(
            "scratch/vanetza_integration/context/"
            "simulation_context/simulation_context.cc"
        )

        cls.dispatcher_h = source(
            "scratch/vanetza_integration/wrappers/vanetza/"
            "security/v2x_v3_verify_service.h"
        )
        cls.dispatcher_cc = source(
            "scratch/vanetza_integration/wrappers/vanetza/"
            "security/v2x_v3_verify_service.cc"
        )

        cls.runtimes = {
            "vehicle": source(
                "scratch/vanetza_integration/wrappers/vanetza/"
                "geonet/vanetza_geonet_adapter.cc"
            ),
            "spatem": source(
                "scratch/vanetza_integration/spatem/emitter/"
                "spatem_rsu_runtime.cc"
            ),
            "cpm": source(
                "scratch/vanetza_integration/cpm/emitter/"
                "cpm_rsu_runtime.cc"
            ),
        }

    def test_cli_declares_and_registers_three_domain_directories(self):
        for name in (
            "vehicleRevocationDir",
            "spatemRevocationDir",
            "cpmRevocationDir",
        ):
            with self.subTest(argument=name):
                self.assertIn(f"std::string {name};", self.main)
                self.assertIn(f'"{name}"', self.main)
                self.assertIn(f"{name});", self.main)

    def test_vehicle_revocation_directory_requires_vehicle_pki(self):
        self.assertIn("VEHICLE_CRL_REQUIRED", self.main)
        self.assertIn("VEHICLE_CRL_WITHOUT_PKI", self.main)
        self.assertIn("vehiclePkiConfigured", self.main)
        self.assertIn("vehicleRevocationDir.empty()", self.main)

    def test_spatem_revocation_directory_requires_spatem_pki(self):
        self.assertIn("SPATEM_CRL_REQUIRED", self.main)
        self.assertIn("SPATEM_CRL_WITHOUT_PKI", self.main)
        self.assertIn("spatemPkiDir.empty()", self.main)
        self.assertIn("spatemRevocationDir.empty()", self.main)

    def test_cpm_revocation_directory_requires_cpm_pki(self):
        self.assertIn("CPM_CRL_REQUIRED", self.main)
        self.assertIn("CPM_CRL_WITHOUT_PKI", self.main)
        self.assertIn("cpmPkiDir.empty()", self.main)
        self.assertIn("cpmRevocationDir.empty()", self.main)

    def test_simulation_context_declares_and_defines_all_paths(self):
        for name in (
            "vehicleRevocationDirectory",
            "spatemRevocationDirectory",
            "cpmRevocationDirectory",
        ):
            with self.subTest(context_field=name):
                self.assertIn(f"extern std::string {name};", self.context_h)
                self.assertIn(f"std::string {name};", self.context_cc)

    def test_cli_publishes_all_paths_to_simulation_context(self):
        for context_name, cli_name in (
            ("vehicleRevocationDirectory", "vehicleRevocationDir"),
            ("spatemRevocationDirectory", "spatemRevocationDir"),
            ("cpmRevocationDirectory", "cpmRevocationDir"),
        ):
            with self.subTest(path=context_name):
                self.assertIn(
                    f"SimulationContext::{context_name} = {cli_name}",
                    self.main,
                )

    def test_dispatcher_accepts_all_three_revocation_directories(self):
        for name in (
            "vehicleRevocationDirectory",
            "spatemRevocationDirectory",
            "cpmRevocationDirectory",
        ):
            with self.subTest(dispatcher_argument=name):
                self.assertIn(name, self.dispatcher_h)
                self.assertIn(name, self.dispatcher_cc)

    def test_all_three_runtimes_forward_all_domain_directories(self):
        expected = (
            "SimulationContext::vehicleRevocationDirectory",
            "SimulationContext::spatemRevocationDirectory",
            "SimulationContext::cpmRevocationDirectory",
        )

        for runtime_name, runtime_source in self.runtimes.items():
            missing = [
                expression
                for expression in expected
                if expression not in runtime_source
            ]
            self.assertEqual(
                missing,
                [],
                f"{runtime_name} runtime does not forward: {missing}",
            )



if __name__ == "__main__":
    unittest.main(verbosity=2)
