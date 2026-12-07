#include "vanetza_integration/transport/geo_net_link.h"

#include "ns3/core-module.h"
#include "ns3/internet-module.h"
#include "ns3/mobility-module.h"
#include "ns3/network-module.h"
#include "ns3/packet-socket-address.h"
#include "ns3/packet.h"
#include "ns3/simulator.h"
#include "ns3/traffic-control-module.h"
#include "ns3/wifi-module.h"

#include <cstdint>
#include <iostream>
#include <vector>

namespace
{

int failures = 0;

void Check(bool condition, const char* label)
{
    std::cout << (condition ? "PASS " : "FAIL ") << label << '\n';

    if (!condition)
    {
        ++failures;
    }
}

struct ReceiverCapture
{
    bool received = false;
    bool packetSocketAddress = false;
    bool udpAddress = false;
    bool sourceIsMac = false;
    bool etherTypeMatch = false;
    bool payloadMatch = false;
    bool sourceMacMatch = false;
    std::uint64_t sequence = 0;
    std::size_t size = 0;
    ns3::Mac48Address expectedSource;
    std::vector<std::uint8_t> expected;
    ns3::PacketSocketAddress from;
    std::vector<std::uint8_t> bytes;

    void Reset(
        std::uint64_t nextSequence,
        ns3::Mac48Address source,
        std::vector<std::uint8_t> payload)
    {
        received = false;
        packetSocketAddress = false;
        udpAddress = false;
        sourceIsMac = false;
        etherTypeMatch = false;
        payloadMatch = false;
        sourceMacMatch = false;
        sequence = nextSequence;
        size = 0;
        expectedSource = source;
        expected = std::move(payload);
        bytes.clear();
    }
};

ReceiverCapture g_capture;

void
Receive(ns3::Ptr<ns3::Socket> socket)
{
    ns3::Ptr<ns3::Packet> packet;
    ns3::Address from;

    while ((packet = socket->RecvFrom(from)) != nullptr)
    {
        g_capture.received = true;
        g_capture.packetSocketAddress =
            ns3::PacketSocketAddress::IsMatchingType(from);
        g_capture.udpAddress =
            ns3::InetSocketAddress::IsMatchingType(from);
        g_capture.size = packet->GetSize();

        if (g_capture.packetSocketAddress)
        {
            g_capture.from = ns3::PacketSocketAddress::ConvertFrom(from);
            g_capture.etherTypeMatch =
                g_capture.from.GetProtocol() ==
                ns3::kGeoNetEtherType;

            const ns3::Address physical =
                g_capture.from.GetPhysicalAddress();

            g_capture.sourceIsMac =
                ns3::Mac48Address::IsMatchingType(physical);

            if (g_capture.sourceIsMac)
            {
                const ns3::Mac48Address source =
                    ns3::Mac48Address::ConvertFrom(physical);

                g_capture.sourceMacMatch =
                    source == g_capture.expectedSource;
            }
        }

        g_capture.bytes.resize(packet->GetSize());

        if (!g_capture.bytes.empty())
        {
            packet->CopyData(
                g_capture.bytes.data(),
                g_capture.bytes.size());
        }

        g_capture.payloadMatch =
            g_capture.bytes == g_capture.expected;
    }
}

struct Link
{
    ns3::Ptr<ns3::Node> node;
    ns3::Ptr<ns3::Socket> socket;
    ns3::Mac48Address mac;
};

Link
BuildLink(
    const std::string& name,
    ns3::Ptr<ns3::YansWifiChannel> channel,
    double x,
    const ns3::Callback<void, ns3::Ptr<ns3::Socket>>& callback)
{
    Link link;
    link.node = ns3::CreateObject<ns3::Node>();

    ns3::MobilityHelper mobility;
    mobility.SetMobilityModel(
        "ns3::ConstantPositionMobilityModel");
    mobility.Install(link.node);
    link.node->GetObject<ns3::MobilityModel>()->SetPosition(
        ns3::Vector(x, 0.0, 0.0));

    ns3::InternetStackHelper internet;
    internet.Install(link.node);

    ns3::YansWifiPhyHelper phy;
    phy.SetChannel(channel);

    ns3::WifiHelper wifi;
    wifi.SetStandard(ns3::WIFI_STANDARD_80211p);
    wifi.SetRemoteStationManager(
        "ns3::ConstantRateWifiManager",
        "DataMode", ns3::StringValue("OfdmRate6MbpsBW10MHz"),
        "ControlMode", ns3::StringValue("OfdmRate6MbpsBW10MHz"));

    ns3::WifiMacHelper mac;
    mac.SetType("ns3::AdhocWifiMac");

    const ns3::NetDeviceContainer devices =
        wifi.Install(phy, mac, link.node);

    ns3::TrafficControlHelper tch;
    tch.SetRootQueueDisc("ns3::PfifoFastQueueDisc");
    tch.Install(devices);

    ns3::Ptr<ns3::WifiNetDevice> device;

    for (std::uint32_t index = 0;
         index < link.node->GetNDevices();
         ++index)
    {
        ns3::Ptr<ns3::WifiNetDevice> candidate =
            ns3::DynamicCast<ns3::WifiNetDevice>(
                link.node->GetDevice(index));

        if (candidate != nullptr)
        {
            device = candidate;
            break;
        }
    }

    if (device == nullptr)
    {
        std::cerr << "FAIL " << name << " has no WifiNetDevice\n";
        ++failures;
        return link;
    }

    link.mac = ns3::Mac48Address::ConvertFrom(device->GetAddress());
    link.socket =
        ns3::CreateGeoNetLinkSocket(link.node, callback);

    std::cout << "LINK " << name
              << " node=" << link.node->GetId()
              << " mac=" << link.mac
              << " ethertype=0x" << std::hex
              << ns3::kGeoNetEtherType << std::dec
              << '\n';

    return link;
}

std::vector<std::uint8_t>
MakePayload(std::size_t size, std::uint8_t seed)
{
    std::vector<std::uint8_t> payload(size);

    for (std::size_t i = 0; i < payload.size(); ++i)
    {
        payload[i] = static_cast<std::uint8_t>(
            (seed + i * 37U) & 0xFFU);
    }

    return payload;
}

void
SendPayload(
    const Link& sender,
    const Link& receiver,
    std::vector<std::uint8_t> payload,
    std::uint64_t sequence)
{
    g_capture.Reset(sequence, sender.mac, payload);

    ns3::Ptr<ns3::Packet> packet =
        ns3::Create<ns3::Packet>(
            payload.data(),
            payload.size());

    const int sent = sender.socket->SendTo(
        packet,
        0,
        ns3::MakeGeoNetBroadcastAddress(sender.node));

    Check(sent >= 0, "SENDTO_ACCEPTED");

    ns3::Simulator::Schedule(
        ns3::MilliSeconds(200),
        [receiver, sequence]()
        {
            const std::string prefix =
                "SEQUENCE_" + std::to_string(sequence) + "_";

            Check(
                g_capture.received,
                (prefix + "FRAME_RECEIVED").c_str());
            Check(
                g_capture.packetSocketAddress,
                (prefix + "PACKET_SOCKET_SOURCE").c_str());
            Check(
                !g_capture.udpAddress,
                (prefix + "NO_UDP_SOURCE").c_str());
            Check(
                g_capture.sourceIsMac,
                (prefix + "SOURCE_IS_MAC48").c_str());
            Check(
                g_capture.etherTypeMatch,
                (prefix + "ETHERTYPE_GEONET").c_str());
            Check(
                g_capture.sourceMacMatch,
                (prefix + "SOURCE_MAC_MATCH").c_str());
            Check(
                g_capture.payloadMatch,
                (prefix + "PAYLOAD_INTACT").c_str());
            Check(
                g_capture.size == g_capture.expected.size(),
                (prefix + "SIZE_MATCH").c_str());
            Check(
                g_capture.size <= 1500,
                (prefix + "LINK_MTU_RESPECTED").c_str());

            if (!g_capture.received)
            {
                std::cerr
                    << "RECEIVER_DETAILS sequence=" << sequence
                    << " receiver_node=" << receiver.node->GetId()
                    << '\n';
            }
        });
}

} // namespace

int
main(int argc, char* argv[])
{
    ns3::CommandLine commandLine;
    commandLine.Parse(argc, argv);

    ns3::YansWifiChannelHelper channelHelper;
    channelHelper.SetPropagationDelay(
        "ns3::ConstantSpeedPropagationDelayModel");
    channelHelper.AddPropagationLoss(
        "ns3::LogDistancePropagationLossModel",
        "Exponent", ns3::DoubleValue(2.7),
        "ReferenceDistance", ns3::DoubleValue(1.0));

    ns3::Ptr<ns3::YansWifiChannel> channel =
        channelHelper.Create();

    const ns3::Callback<void, ns3::Ptr<ns3::Socket>> rxCallback =
        ns3::MakeCallback(&Receive);

    Link first = BuildLink(
        "A", channel, 0.0, rxCallback);
    Link second = BuildLink(
        "B", channel, 10.0, rxCallback);

    Check(first.socket != nullptr, "SOCKET_A_CREATED");
    Check(second.socket != nullptr, "SOCKET_B_CREATED");
    Check(first.mac != second.mac, "DISTINCT_LINK_MACS");

    // The native bearer must carry the complete GeoNetworking PDU directly
    // in the 802.11p payload. 320 bytes matches the observed CAM frame.
    ns3::Simulator::Schedule(
        ns3::MilliSeconds(100),
        [first, second]()
        {
            SendPayload(
                first,
                second,
                MakePayload(320, 0xA5),
                1);
        });

    // A second transmission in the opposite direction proves the broadcast
    // address is station-independent and that a full-MTU frame is intact.
    ns3::Simulator::Schedule(
        ns3::MilliSeconds(400),
        [first, second]()
        {
            SendPayload(
                second,
                first,
                MakePayload(1400, 0x5A),
                2);
        });

    // A third transmission verifies that repeated frames are delivered
    // without a UDP destination port participating in the path.
    ns3::Simulator::Schedule(
        ns3::MilliSeconds(700),
        [first, second]()
        {
            SendPayload(
                first,
                second,
                MakePayload(1, 0x00),
                3);
        });

    ns3::Simulator::Stop(ns3::MilliSeconds(1100));
    ns3::Simulator::Run();
    ns3::Simulator::Destroy();

    if (failures != 0)
    {
        std::cerr << "GEO_NET_LINK_BEARER_FAILURES="
                  << failures << '\n';
        return 1;
    }

    std::cout << "GEO_NET_LINK_BEARER_TESTS=PASS\n";
    return 0;
}
