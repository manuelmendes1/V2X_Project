#pragma once

#include <memory>
#include <string>

#include "vanetza_integration/context/packet/packet_context.h"
#include "vanetza_integration/context/tx_bridge/tx_completion.h"
#include "vanetza_integration/ssem/transport/ssem_transport_gateway.h"
#include "vanetza_integration/ssem/types/ssem_message.h"

namespace ns3
{

// Encodes and submits one SSEM generation. The synchronous contract is
// preserved when no completion is supplied; with completion, a successful
// Submit transfers terminal result ownership to DCC/Access.
class SsemService
{
public:
    static bool Send(
        const std::shared_ptr<PacketContext>& context,
        const SsemMessage& message,
        const SsemTransportGateway& gateway,
        const std::string& reason = {},
        std::shared_ptr<TxCompletion> completion = {});
};

} // namespace ns3
