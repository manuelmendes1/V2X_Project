#pragma once

#include "vanetza_integration/srem/types/srem_message.h"

namespace ns3
{

inline SremTimingPolicy
MakeSremFixtureTimingPolicy() noexcept
{
    SremTimingPolicy policy;
    policy.retryInterval = std::chrono::milliseconds(500);
    policy.maxRetries = 3;
    policy.contentTtl = std::chrono::milliseconds(30000);
    policy.responseTimeout = std::chrono::milliseconds(5000);
    policy.cancelHold = std::chrono::milliseconds(2000);
    policy.maximumAgeMs = 5000;
    policy.maximumFutureSkewMs = 1000;
    policy.replayWindowMs = 10000;
    return policy;
}

} // namespace ns3
