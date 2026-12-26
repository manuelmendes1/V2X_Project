#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "vanetza_integration/ssem/types/ssem_message.h"

namespace ns3
{

enum class SsemRequestAction : std::uint8_t
{
    New,
    Update,
    Cancellation
};

struct SsemRequestKey
{
    std::optional<std::uint16_t> region;
    std::uint16_t intersectionId{0};
    std::uint32_t requesterStationId{0};
    std::uint8_t requestId{0};

    bool operator==(const SsemRequestKey& other) const noexcept
    {
        return region == other.region &&
               intersectionId == other.intersectionId &&
               requesterStationId == other.requesterStationId &&
               requestId == other.requestId;
    }

    bool operator!=(const SsemRequestKey& other) const noexcept
    {
        return !(*this == other);
    }
};

struct SsemRequestKeyHash
{
    std::size_t operator()(const SsemRequestKey& key) const noexcept
    {
        std::size_t hash =
            std::hash<std::uint32_t>{}(key.requesterStationId);
        hash ^= std::hash<std::uint16_t>{}(key.intersectionId) +
                0x9e3779b9U + (hash << 6U) + (hash >> 2U);
        hash ^= std::hash<std::uint8_t>{}(key.requestId) +
                0x9e3779b9U + (hash << 6U) + (hash >> 2U);
        const std::size_t regionHash = key.region
            ? std::hash<std::uint16_t>{}(*key.region) + 1U
            : 0U;
        hash ^= regionHash + 0x9e3779b9U + (hash << 6U) + (hash >> 2U);
        return hash;
    }
};

struct SsemRequestCommand
{
    SsemRequestKey key;
    SsemRequestAction action{SsemRequestAction::New};
    std::uint8_t requestSequence{0};
    std::uint16_t role{0};
    SsemLaneAccess inbound;
    std::optional<SsemLaneAccess> outbound;
    std::optional<SsemUtcTime> estimatedArrival;
    std::optional<std::uint16_t> requestedDurationMs;
    SsemUtcTime requestTimestamp;
    std::string requesterCertificateIdHex;
};

struct SsemRequestRecord
{
    SsemRequestCommand command;
    SsemResponseStatus status{SsemResponseStatus::Unknown};
    std::uint64_t lastChangedAtSimUs{0};
    std::uint64_t lastSeenAtSimUs{0};
};

struct SsemRegistryVerdict
{
    bool accepted{false};
    bool changed{false};
    std::string reason;
};

struct SsemResponseDecision
{
    SsemRequestKey key;
    SsemResponseStatus status{SsemResponseStatus::Unknown};
    std::optional<std::uint16_t> durationMs;
    std::optional<SsemUtcTime> responseTime;
    // Lower rank is served first when the active response set exceeds the
    // configured profile limits. Ties are resolved by ETA, requestId and
    // requesterStationId.
    std::uint8_t priorityRank{0};
};

struct SsemMovementSnapshot
{
    std::uint8_t signalGroup{0};
    std::uint16_t movementState{0};
};

struct SsemTrafficSnapshot
{
    SsemIntersectionReference intersection;
    std::optional<std::uint8_t> mapRevision;
    SsemUtcTime observedAt;
    std::vector<SsemMovementSnapshot> movements;
};

struct SsemPolicyDecision
{
    std::vector<SsemResponseDecision> responses;
    std::string reason;
};

struct SsemGenerationDecision
{
    enum class Action : std::uint8_t
    {
        Send,
        Suppress
    };

    Action action{Action::Suppress};
    std::optional<SsemMessage> message;
    std::string reason;
    std::uint32_t omittedResponses{0};
};

} // namespace ns3
