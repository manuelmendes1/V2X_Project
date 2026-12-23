#pragma once

#include <cstdint>
#include <chrono>
#include <optional>
#include <string>
#include <vector>

namespace ns3
{

enum class SremRequestType : std::uint8_t
{
    PriorityRequest = 1,
    PriorityRequestUpdate = 2,
    PriorityCancellation = 3
};

struct SremUtcTime
{
    std::uint32_t minuteOfYear{0};
    std::uint16_t dSecond{0};
};

struct SremIntersectionReference
{
    std::optional<std::uint16_t> region;
    std::uint16_t id{0};
};

struct SremLaneAccess
{
    std::uint8_t lane{0};
};

struct SremRequestPackage
{
    SremIntersectionReference intersection;
    std::uint8_t requestId{0};
    SremRequestType requestType{SremRequestType::PriorityRequest};
    SremLaneAccess inbound;
    std::optional<SremLaneAccess> outbound;
    std::optional<SremUtcTime> estimatedArrival;
    std::optional<std::uint16_t> durationMs;
};

struct SremServiceProvider
{
    std::string countryCode;
    std::uint16_t identifier{0};
};

struct SremRequestor
{
    std::uint32_t stationId{0};
    std::uint16_t role{0};
    std::optional<std::uint16_t> vehicleType;
    std::optional<SremServiceProvider> serviceProvider;
    std::optional<std::string> name;
    std::optional<std::string> routeName;
};

struct SremMessage
{
    SremUtcTime timestamp;
    std::optional<std::uint8_t> sequenceNumber;
    SremRequestor requestor;
    std::optional<std::vector<SremRequestPackage>> requests;
};

struct SremReceiveMetadata
{
    std::uint64_t receivedAtSimUs{0};
    std::uint32_t senderStationId{0};
    std::uint32_t senderNodeId{0};

    // Populated by the verified SREM RX boundary so the SSEM adapter can
    // repeat security, AID, transport and certificate checks.
    bool securityVerified{false};
    std::uint16_t itsAid{0};
    std::uint16_t btpDestinationPort{0};
    std::vector<std::uint8_t> verifiedSsp;
    std::string verifiedCertificateIdHex;
};

struct SremTimingPolicy
{
    std::chrono::milliseconds retryInterval{0};
    std::uint32_t maxRetries{0};
    std::chrono::milliseconds contentTtl{0};
    std::chrono::milliseconds responseTimeout{0};
    std::chrono::milliseconds cancelHold{0};
    std::chrono::milliseconds txFailureHold{0};
    std::uint32_t maximumAgeMs{0};
    std::uint32_t maximumFutureSkewMs{0};
    std::uint32_t replayWindowMs{0};
};

inline bool IsValidSremUtc(const SremUtcTime& time) noexcept
{
    return time.minuteOfYear <= 527039U &&
           time.dSecond <= 59999U;
}

inline bool IsValidSremMessage(const SremMessage& message) noexcept
{
    if (!IsValidSremUtc(message.timestamp) ||
        !message.sequenceNumber ||
        *message.sequenceNumber > 127 ||
        message.requestor.stationId == 0 ||
        !message.requests ||
        message.requests->empty() ||
        message.requests->size() > 32)
    {
        return false;
    }

    for (const auto& request : *message.requests)
    {
        // durationMs is uint16_t, so 65535 is its representable maximum;
        // no additional range comparison is possible or needed.
        if (request.requestType < SremRequestType::PriorityRequest ||
            request.requestType > SremRequestType::PriorityCancellation)
        {
            return false;
        }
    }

    return true;
}

class ISremRequestConsumer
{
public:
    virtual ~ISremRequestConsumer() = default;
    virtual bool OnSrem(const SremMessage& message,
                        const SremReceiveMetadata& metadata) = 0;
};

} // namespace ns3
