#pragma once

#include <chrono>
#include <cstdint>

namespace ns3
{

// Timing and cardinality parameters are injected explicitly. Production
// defaults are not defined before the G-12.2-TIMING/G-12.2-LIMITS decisions.
struct SsemTimingPolicy
{
    std::chrono::milliseconds initialResponseDelay{0};
    std::chrono::milliseconds repeatInterval{0};
    std::chrono::milliseconds requestTtl{0};
    std::chrono::milliseconds contentTtl{0};
    std::chrono::milliseconds decisionTimeout{0};
    std::chrono::milliseconds grantDuration{0};
    std::uint32_t maximumAgeMs{0};
    std::uint32_t maximumFutureSkewMs{0};
    std::uint32_t replayWindowMs{0};
    std::uint8_t maximumIntersections{0};
    std::uint8_t maximumResponsesPerIntersection{0};
};

// Explicit fixture policy for tests and the synthetic profile. Production
// defaults remain a separate G-12.2-TIMING decision.
inline SsemTimingPolicy
MakeSsemFixtureTimingPolicy() noexcept
{
    SsemTimingPolicy policy;
    policy.initialResponseDelay = std::chrono::milliseconds(50);
    policy.repeatInterval = std::chrono::milliseconds(1000);
    policy.requestTtl = std::chrono::milliseconds(10000);
    policy.contentTtl = std::chrono::milliseconds(15000);
    policy.decisionTimeout = std::chrono::milliseconds(200);
    policy.grantDuration = std::chrono::milliseconds(8000);
    policy.maximumAgeMs = 5000;
    policy.maximumFutureSkewMs = 1000;
    policy.replayWindowMs = 10000;
    policy.maximumIntersections = 32;
    policy.maximumResponsesPerIntersection = 32;
    return policy;
}

} // namespace ns3
