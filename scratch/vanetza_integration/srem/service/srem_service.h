#pragma once

#include <memory>
#include <string>
#include <vector>

#include "vanetza_integration/context/packet/packet_context.h"
#include "vanetza_integration/srem/transport/srem_transport_gateway.h"
#include "vanetza_integration/srem/types/srem_message.h"

namespace ns3
{

class SremService
{
public:
    static bool Send(
        const std::shared_ptr<PacketContext>& context,
        const SremMessage& message,
        const SremTransportGateway& gateway,
        const std::string& reason = {});
};

} // namespace ns3
