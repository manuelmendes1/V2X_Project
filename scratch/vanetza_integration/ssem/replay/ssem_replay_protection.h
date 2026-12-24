#pragma once

#include <string>

#include "vanetza_integration/context/packet/packet_context.h"
#include "vanetza_integration/ssem/replay/ssem_replay_context.h"
#include "vanetza_integration/ssem/types/ssem_message.h"

namespace ns3
{

enum class SsemReplayDecision
{
    Accepted,
    Duplicate,
    Conflict,
    OutOfOrder,
    Invalid
};

class SsemReplayProtection
{
public:
    static SsemReplayDecision Process(
        const PacketContext& context,
        const SsemMessage& message,
        SsemReplayContext& replay,
        const std::string& certificateIdHex = {});
};

} // namespace ns3
