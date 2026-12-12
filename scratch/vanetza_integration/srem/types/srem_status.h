#pragma once

#include <optional>
#include <vector>
#include <string>

#include "vanetza_integration/srem/types/srem_message.h"

namespace ns3
{

struct SremStatusView
{
    std::optional<std::uint16_t> region;
    std::uint16_t intersectionId{0};
    std::uint32_t requesterStationId{0};
    std::uint8_t requestId{0};
    std::uint8_t requestSequence{0};
    std::optional<std::uint16_t> role;
    SremLaneAccess inbound;
    std::optional<SremLaneAccess> outbound;
    std::uint16_t status{0};
    std::optional<SremUtcTime> timestamp;
    std::optional<std::uint16_t> durationMs;
    std::uint8_t statusSequence{0};
};

struct SremCorrelationResult
{
    bool matched{false};
    bool terminal{false};
    std::string reason;
};

struct SremSpatemConsistencyReport
{
    bool intersectionKnown{false};
    bool timingFresh{false};
    bool laneMappingKnown{false};
    std::vector<std::string> warnings;
};

} // namespace ns3
