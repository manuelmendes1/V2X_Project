#pragma once

#include <cstdint>
#include <vector>

#include "vanetza_integration/context/packet/packet_context.h"
#include "vanetza_integration/ssem/replay/ssem_replay_context.h"
#include "vanetza_integration/ssem/types/ssem_message.h"

namespace ns3
{

class SsemRxPipeline
{
public:
    static bool Process(
        PacketContext& context,
        const std::vector<std::uint8_t>& payload,
        SsemMessage& message,
        SsemReceiveMetadata& metadata,
        SsemReplayContext& replay,
        ISsemStatusConsumer& consumer);
};

} // namespace ns3
