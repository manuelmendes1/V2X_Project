#pragma once

#include <cstdint>

#include "ns3/abort.h"
#include "ns3/callback.h"
#include "ns3/mac48-address.h"
#include "ns3/node.h"
#include "ns3/packet-socket-address.h"
#include "ns3/packet-socket-factory.h"
#include "ns3/socket.h"
#include "ns3/wifi-net-device.h"

namespace ns3
{

// ETSI GeoNetworking EtherType used when the GeoNet PDU is carried directly
// as an 802.11p link-layer payload instead of being tunnelled over UDP.
inline constexpr std::uint16_t kGeoNetEtherType = 0x8947;

inline Ptr<WifiNetDevice>
FindWifiNetDevice(Ptr<Node> node)
{
    if (node == nullptr)
    {
        return nullptr;
    }

    for (std::uint32_t index = 0; index < node->GetNDevices(); ++index)
    {
        Ptr<WifiNetDevice> device =
            DynamicCast<WifiNetDevice>(node->GetDevice(index));

        if (device != nullptr)
        {
            return device;
        }
    }

    return nullptr;
}

inline std::uint32_t
FindWifiDeviceIndex(Ptr<Node> node)
{
    Ptr<WifiNetDevice> device = FindWifiNetDevice(node);

    NS_ABORT_MSG_IF(
        device == nullptr,
        "[GEONET_LINK] node has no WifiNetDevice");

    return device->GetIfIndex();
}

inline PacketSocketAddress
MakeGeoNetBroadcastAddress(Ptr<Node> node)
{
    PacketSocketAddress address;
    address.SetProtocol(kGeoNetEtherType);
    address.SetSingleDevice(FindWifiDeviceIndex(node));
    address.SetPhysicalAddress(Mac48Address::GetBroadcast());
    return address;
}

inline Ptr<Socket>
CreateGeoNetLinkSocket(
    Ptr<Node> node,
    const Callback<void, Ptr<Socket>>& rxCallback)
{
    NS_ABORT_MSG_IF(
        node == nullptr,
        "[GEONET_LINK] cannot create socket: node is null");

    Ptr<Socket> socket =
        Socket::CreateSocket(
            node,
            PacketSocketFactory::GetTypeId());

    NS_ABORT_MSG_IF(
        socket == nullptr,
        "[GEONET_LINK] PacketSocket creation failed");

    PacketSocketAddress bindAddress;
    bindAddress.SetProtocol(kGeoNetEtherType);
    bindAddress.SetSingleDevice(FindWifiDeviceIndex(node));

    const int result = socket->Bind(bindAddress);

    NS_ABORT_MSG_IF(
        result != 0,
        "[GEONET_LINK] failed to bind GeoNet EtherType 0x8947");

    if (!rxCallback.IsNull())
    {
        socket->SetRecvCallback(rxCallback);
    }

    return socket;
}

} // namespace ns3
