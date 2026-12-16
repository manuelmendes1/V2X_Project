#pragma once

#include <cstdint>
#include <optional>
#include <vector>

namespace ns3
{

enum class SsemResponseStatus : std::uint8_t
{
    Unknown = 0,
    Requested = 1,
    Processing = 2,
    WatchOtherTraffic = 3,
    Granted = 4,
    Rejected = 5,
    MaxPresence = 6,
    ReserviceLocked = 7
};

struct SsemUtcTime
{
    std::uint32_t minuteOfYear{0};
    std::uint16_t dSecond{0};
};

struct SsemIntersectionReference
{
    std::optional<std::uint16_t> region;
    std::uint16_t id{0};
};

struct SsemLaneAccess
{
    std::uint8_t lane{0};
};

struct SsemRequester
{
    std::uint32_t stationId{0};
    std::uint8_t requestId{0};
    std::uint8_t sequenceNumber{0};
    std::optional<std::uint16_t> role;
};

struct SsemStatusPackage
{
    std::optional<SsemRequester> requester;
    SsemLaneAccess inbound;
    std::optional<SsemLaneAccess> outbound;
    std::optional<SsemUtcTime> estimatedArrival;
    std::optional<std::uint16_t> durationMs;
    SsemResponseStatus status{SsemResponseStatus::Unknown};
};

struct SsemStatus
{
    std::uint8_t sequenceNumber{0};
    SsemIntersectionReference intersection;
    std::vector<SsemStatusPackage> packages;
};

struct SsemMessage
{
    std::uint32_t stationId{0};
    SsemUtcTime timestamp;
    std::optional<std::uint8_t> sequenceNumber;
    std::vector<SsemStatus> statuses;
};

inline bool IsValidSsemUtc(const SsemUtcTime& time) noexcept
{
    return time.minuteOfYear <= 527039U && time.dSecond <= 59999U;
}

struct SsemReceiveMetadata
{
    std::uint64_t receivedAtSimUs{0};
    std::uint32_t senderStationId{0};
    std::uint32_t senderNodeId{0};
    std::uint16_t itsAid{637};
    std::uint16_t btpDestinationPort{2008};
};

class ISsemStatusConsumer
{
public:
    virtual ~ISsemStatusConsumer() = default;
    virtual bool OnSsem(
        const SsemMessage& message,
        const SsemReceiveMetadata& metadata) = 0;
};

inline bool IsValidSsemMessage(const SsemMessage& message) noexcept
{
    if (!IsValidSsemUtc(message.timestamp) ||
        message.stationId == 0 ||
        !message.sequenceNumber ||
        *message.sequenceNumber > 127 ||
        message.statuses.empty() ||
        message.statuses.size() > 32)
    {
        return false;
    }

    for (const auto& status : message.statuses)
    {
        if (status.packages.empty() || status.packages.size() > 32)
        {
            return false;
        }
        for (const auto& package : status.packages)
        {
            if (package.durationMs && *package.durationMs > 65535)
            {
                return false;
            }
        }
    }

    return true;
}

} // namespace ns3
