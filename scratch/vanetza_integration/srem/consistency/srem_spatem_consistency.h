#pragma once

#include <cstdint>
#include <unordered_map>

#include "vanetza_integration/srem/types/srem_status.h"
#include "vanetza_integration/spatem/types/spatem_message.h"

namespace ns3
{

struct SremSpatemLaneMapping
{
    std::optional<std::uint16_t> region;
    std::uint16_t intersectionId{0};

    // Explicit topology: SREM LaneID -> SPATEM SignalGroupID.
    std::unordered_map<std::uint8_t, std::uint8_t> laneToSignalGroup;
};

class SremSpatemConsistency
{
public:
    static SremSpatemConsistencyReport Evaluate(
        const SremStatusView& status,
        const ::SpatemMessage& spatem,
        const SremSpatemLaneMapping& mapping,
        std::int64_t receptionTimestampItsMs);
};

} // namespace ns3
