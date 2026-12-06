#pragma once

#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <unordered_map>
#include <unordered_set>

#include "vanetza_integration/denm/types/denm_input.h"

namespace ns3
{

struct DenmActionIdHash
{
    std::size_t operator()(
        const DenmActionId& actionId) const noexcept
    {
        const std::size_t stationHash =
            std::hash<uint32_t>{}(
                actionId.originatingStationId);

        const std::size_t sequenceHash =
            std::hash<uint16_t>{}(
                actionId.sequenceNumber);

        return stationHash ^
               (sequenceHash + 0x9e3779b9u +
                (stationHash << 6) +
                (stationHash >> 2));
    }
};

struct DenmActionIdEqual
{
    bool operator()(
        const DenmActionId& lhs,
        const DenmActionId& rhs) const noexcept
    {
        return lhs.originatingStationId ==
                   rhs.originatingStationId &&
               lhs.sequenceNumber ==
                   rhs.sequenceNumber;
    }
};

struct DenmReplayEntry
{
    DenmManagementAction lastAction =
        DenmManagementAction::NEW;

    uint64_t lastReceptionTimestamp = 0;

    // Monotonic simulation deadline for this entry. Non-terminal DENMs
    // expire quickly because a duplicate older than the freshness window
    // is rejected before replay. Terminal actions stay longer so a
    // cancellation cannot be followed by a fresh NEW with the same
    // ActionID.
    uint64_t expiresAtUs = 0;

    std::unordered_set<uint64_t> fingerprints;
    std::deque<uint64_t> fingerprintOrder;
};

struct DenmReplayContext
{
    static constexpr std::size_t kMaximumActions = 1024;
    static constexpr std::size_t kMaximumFingerprintsPerAction = 64;
    static constexpr uint64_t kEntryTtlUs = 10ULL * 1000ULL * 1000ULL;
    static constexpr uint64_t kTerminalEntryTtlUs =
        60ULL * 60ULL * 1000ULL * 1000ULL;

    std::unordered_map<
        DenmActionId,
        DenmReplayEntry,
        DenmActionIdHash,
        DenmActionIdEqual>
        database;
};

} // namespace ns3
