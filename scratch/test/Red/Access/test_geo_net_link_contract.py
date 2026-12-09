#!/usr/bin/env python3

from pathlib import Path
import unittest


def repository_root(start: Path) -> Path:
    for candidate in (start.resolve(), *start.resolve().parents):
        if (candidate / "scratch" / "CMakeLists.txt").is_file():
            return candidate
    raise RuntimeError("V2X_REPOSITORY_ROOT_NOT_FOUND")


class TestGeoNetLinkContract(unittest.TestCase):
    def read(self, root: Path, relative: str) -> str:
        path = root / relative
        self.assertTrue(path.is_file(), f"MISSING_FILE={relative}")
        return path.read_text(encoding="utf-8")

    def test_geo_net_bearer_contract(self):
        root = repository_root(Path(__file__))

        link = self.read(
            root,
            "scratch/vanetza_integration/transport/geo_net_link.h",
        )
        vehicle = self.read(
            root,
            "scratch/vanetza_integration/context/vehicle_network/"
            "vehicle_network_builder.cc",
        )
        its_station = self.read(
            root,
            "scratch/vanetza_integration/context/its_station/network/"
            "its_station_network_builder.cc",
        )
        access = self.read(
            root,
            "scratch/vanetza_integration/wrappers/vanetza/access/"
            "ns3_access_adapter.cc",
        )
        runtime = self.read(
            root,
            "scratch/vanetza_integration/vanetza_runtime/"
            "vanetza_runtime.cc",
        )

        self.assertIn(
            "inline constexpr std::uint16_t kGeoNetEtherType = 0x8947;",
            link,
            "GEONET_ETHERTYPE_MISSING",
        )
        self.assertIn("PacketSocketFactory::GetTypeId()", link)
        self.assertIn("Mac48Address::GetBroadcast()", link)
        self.assertIn("SetSingleDevice(", link)

        for name, source in (
            ("VEHICLE_BUILDER", vehicle),
            ("ITS_STATION_BUILDER", its_station),
        ):
            self.assertIn(
                "CreateGeoNetLinkSocket(",
                source,
                f"{name}_DOES_NOT_USE_NATIVE_BEARER",
            )
            self.assertNotIn(
                "UdpSocketFactory",
                source,
                f"{name}_STILL_USES_UDP",
            )
            self.assertNotIn(
                "5000",
                source,
                f"{name}_STILL_BINDS_UDP_PORT_5000",
            )

        self.assertIn(
            "MakeGeoNetBroadcastAddress(m_node)",
            access,
            "ACCESS_TX_DOES_NOT_USE_GEONET_BROADCAST",
        )
        self.assertNotIn(
            "10.0.0.255",
            access,
            "ACCESS_TX_STILL_USES_IPV4_BROADCAST",
        )
        self.assertNotIn(
            "InetSocketAddress(",
            access,
            "ACCESS_TX_STILL_USES_INET_SOCKET_ADDRESS",
        )

        self.assertIn(
            "StationEndpointRegistry::Instance().GetByMac(sourceMac)",
            runtime,
            "RX_DOES_NOT_RESOLVE_SENDER_BY_LINK_MAC",
        )
        self.assertIn(
            "PacketSocketAddress::IsMatchingType(from)",
            runtime,
            "RX_DOES_NOT_ACCEPT_PACKET_SOCKET_ADDRESS",
        )

        print("GEONET_LINK_CONTRACT=PASS")


if __name__ == "__main__":
    unittest.main(verbosity=2)
