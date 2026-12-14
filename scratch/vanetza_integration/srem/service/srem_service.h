#pragma once

#include <memory>
#include <string>

#include "vanetza_integration/context/packet/packet_context.h"
#include "vanetza_integration/context/tx_bridge/tx_completion.h"
#include "vanetza_integration/srem/transport/srem_transport_gateway.h"
#include "vanetza_integration/srem/types/srem_message.h"

namespace ns3
{

class SremService
{
public:
    // Encodes and submits one SREM generation.
    //
    // Without completion, preserve the original synchronous Send contract.
    // With completion, a successful Submit transfers terminal result
    // ownership to the DCC/Access path.
    static bool Send(
        const std::shared_ptr<PacketContext>& context,
        const SremMessage& message,
        const SremTransportGateway& gateway,
        const std::string& reason = {},
        std::shared_ptr<TxCompletion> completion = {});
};

} // namespace ns3
