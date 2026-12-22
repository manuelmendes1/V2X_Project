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

// Wire/schema validation used by the UPER codec. It preserves the ASN.1
// distinction between absent and zero-valued optional fields and extensible
// PrioritizationResponseStatus values; production policy is enforced by
// SsemSemanticValidationError/IsValidSsemMessage at the RX boundary.
inline bool IsValidSsemWireMessage(const SsemMessage& message) noexcept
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
        if (status.sequenceNumber > 127 ||
            status.packages.empty() ||
            status.packages.size() > 32)
        {
            return false;
        }

        for (const auto& package : status.packages)
        {
            if (package.requester &&
                package.requester->sequenceNumber > 127)
            {
                return false;
            }
        }
    }

    return true;
}

// Production semantic validation. Returns nullptr when the message satisfies
// the initial production profile, or a stable rejection reason otherwise.
inline const char* SsemSemanticValidationError(
    const SsemMessage& message) noexcept
{
    if (!IsValidSsemUtc(message.timestamp))
    {
        return "invalid_ssem_timestamp";
    }
    if (message.stationId == 0)
    {
        return "ssem_station_id_zero";
    }
    if (!message.sequenceNumber)
    {
        return "missing_ssem_sequence_number";
    }
    if (*message.sequenceNumber > 127)
    {
        return "ssem_sequence_out_of_range";
    }
    if (message.statuses.empty() || message.statuses.size() > 32)
    {
        return "invalid_ssem_status_list";
    }

    for (const auto& status : message.statuses)
    {
        if (status.sequenceNumber > 127)
        {
            return "ssem_status_sequence_out_of_range";
        }
        if (status.packages.empty() || status.packages.size() > 32)
        {
            return "invalid_ssem_status_package_list";
        }

        for (const auto& package : status.packages)
        {
            if (!package.requester.has_value())
            {
                return "missing_ssem_requester";
            }
            if (package.requester->stationId == 0)
            {
                return "invalid_ssem_requester_station_id";
            }
            if (package.requester->sequenceNumber > 127)
            {
                return "ssem_requester_sequence_out_of_range";
            }
            if (package.estimatedArrival &&
                !IsValidSsemUtc(*package.estimatedArrival))
            {
                return "invalid_ssem_estimated_arrival";
            }

            const std::uint8_t statusValue =
                static_cast<std::uint8_t>(package.status);
            if (statusValue == 0)
            {
                return "unknown_ssem_status";
            }
            if (statusValue > 7)
            {
                return "unsupported_ssem_status";
            }
        }
    }

    return nullptr;
}

inline bool IsValidSsemMessage(const SsemMessage& message) noexcept
{
    return SsemSemanticValidationError(message) == nullptr;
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

} // namespace ns3
