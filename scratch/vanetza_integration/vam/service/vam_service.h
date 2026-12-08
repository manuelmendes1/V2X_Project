#pragma once

#include <cstdint>
#include <memory>

#include "vanetza_integration/context/packet/packet_context.h"
#include "vanetza_integration/context/tx_bridge/tx_completion.h"
#include "vanetza_integration/vam/transport/vam_transport_gateway.h"
#include "vanetza_integration/vam/types/vam_input.h"

namespace ns3
{

class VamService
{
public:
    // Encodes and submits one VAM generation.
    //
    // When completion is provided the transport owns the terminal result:
    // Submit() transfers exactly-once completion responsibility to the access
    // layer, which reports Success or Failure through the supplied handle.
    static bool Send(
        const std::shared_ptr<PacketContext>& context,
        const vanetza_integration::vam::VamInput& input,
        bool includeLowFrequencyContainer,
        const VamTransportGateway& gateway,
        uint8_t trafficClass,
        std::shared_ptr<TxCompletion> completion = {});
};

} // namespace ns3
