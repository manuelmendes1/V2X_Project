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


class TestItsTimeConverterWiring(unittest.TestCase):
    def test_temporal_services_delegate_to_shared_converter(self):
        root = repository_root(Path(__file__))
        integration = root / "scratch/vanetza_integration"
        paths = {
            "cpm": integration / "cpm/perception/cpm_temporal_transform.cc",
            "vam": integration / "vam/poti/vam_poti_temporal_transform.cc",
            "ns3_position": integration / "wrappers/vanetza/position/ns3_position_provider.cc",
            "spatem_position": integration / "spatem/emitter/spatem_rsu_position_provider.cc",
            "cpm_position": integration / "cpm/emitter/cpm_rsu_position_provider.cc",
            "spatem_mapper": integration / "sumo_adapter/sumo_traffic_light_timing_mapper.cc",
        }
        sources = {name: path.read_text(encoding="utf-8") for name, path in paths.items()}

        for name, source in sources.items():
            self.assertIn("ItsTimeConverter::Resolve", source, name)
        self.assertNotIn("m_itsStartTime + elapsed", sources["ns3_position"])
        self.assertNotIn("std::chrono::microseconds(nowUs)", sources["spatem_position"])
        self.assertNotIn("std::chrono::microseconds(nowUs)", sources["cpm_position"])
        self.assertIn("SimulationContext::itsEpoch", sources["spatem_position"])
        self.assertIn("SimulationContext::itsEpoch", sources["cpm_position"])


if __name__ == "__main__":
    unittest.main(verbosity=2)
