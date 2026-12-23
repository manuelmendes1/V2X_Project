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

} // namespace ns3
