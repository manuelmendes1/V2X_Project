#pragma once

#include "vanetza_integration/context/packet/packet_context.h"
#include "vanetza_integration/srem/types/srem_message.h"
#include "vanetza_integration/srem/replay/srem_replay_context.h"

namespace ns3
{

enum class SremReplayDecision
{
    Accepted,
    Duplicate,
    Conflict,
    OutOfOrder,
    Invalid
};

class SremReplayProtection
{
public:
    static SremReplayDecision Process(
        PacketContext& context,
        const SremMessage& message,
        SremReplayContext& replay,
        const std::string& certificateIdHex = "unknown");
};

} // namespace ns3
