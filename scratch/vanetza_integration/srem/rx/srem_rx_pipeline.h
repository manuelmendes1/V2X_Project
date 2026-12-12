#pragma once

#include <vector>

#include "vanetza_integration/context/packet/packet_context.h"
#include "vanetza_integration/srem/replay/srem_replay_context.h"
#include "vanetza_integration/srem/types/srem_message.h"

namespace ns3
{

class SremRxPipeline
{
public:
    static bool Process(
        PacketContext& context,
        const std::vector<std::uint8_t>& payload,
        SremMessage& message,
        SremReceiveMetadata& metadata,
        SremReplayContext& replay,
        ISremRequestConsumer& consumer);
};

} // namespace ns3
