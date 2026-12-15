#pragma once

#include <chrono>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include "vanetza_integration/srem/types/srem_message.h"
#include "vanetza_integration/srem/types/srem_status.h"

namespace ns3
{

struct SremRequestIntent
{
    SremIntersectionReference intersection;
    SremRequestType requestType{SremRequestType::PriorityRequest};
    SremLaneAccess inbound;
    std::optional<SremLaneAccess> outbound;
    std::optional<SremUtcTime> estimatedArrival;
    std::optional<std::uint16_t> durationMs;
};

struct SremRequestCommand
{
    std::uint32_t requestorStationId{0};
    std::uint16_t role{0};
    std::optional<std::uint16_t> vehicleType;
    std::optional<SremServiceProvider> serviceProvider;
    SremRequestIntent intent;
    SremUtcTime timestamp;
    std::optional<std::uint8_t> existingRequestId;
};

struct SremRequestKey
{
    std::uint32_t requestorStationId{0};
    std::optional<std::uint16_t> region;
    std::uint16_t intersectionId{0};
    std::uint8_t requestId{0};

    bool operator==(const SremRequestKey& other) const noexcept
    {
        return requestorStationId == other.requestorStationId &&
               region == other.region &&
               intersectionId == other.intersectionId &&
               requestId == other.requestId;
    }
};

struct SremReplayKey;

struct SremRequestKeyHash
{
    std::size_t operator()(const SremRequestKey& key) const noexcept
    {
        std::size_t hash =
            std::hash<std::uint32_t>{}(key.requestorStationId);
        hash ^= std::hash<std::uint16_t>{}(key.intersectionId) +
                0x9e3779b9U + (hash << 6U) + (hash >> 2U);
        hash ^= std::hash<std::uint8_t>{}(key.requestId) +
                0x9e3779b9U + (hash << 6U) + (hash >> 2U);
        return hash;
    }
};

enum class SremRequestState : std::uint8_t
{
    Idle,
    ActivePending,
    ActiveAccepted,
    CancellationPending,
    TerminalRejected,
    TerminalCancelled,
    TerminalExpired,
    TerminalTxFailed
};

struct SremGenerationDecision
{
    enum class Action : std::uint8_t { Send, Suppress };
    Action action{Action::Suppress};
    std::optional<SremMessage> message;
    std::string reason;
};

struct SremTransmissionAction
{
    enum class Kind : std::uint8_t
    {
        Initial,
        Update,
        Retry,
        Cancellation
    };

    SremGenerationDecision::Action action{
        SremGenerationDecision::Action::Suppress};
    Kind kind{Kind::Initial};
    std::optional<SremMessage> message;
    SremRequestKey key;
    std::uint32_t retryNumber{0};
};

using SremTimestamp = std::chrono::microseconds;

class SremRequestManager
{
public:
    explicit SremRequestManager(SremTimingPolicy policy = {});

    SremGenerationDecision Submit(const SremRequestCommand& command);

    // Start an asynchronous protocol-level PriorityCancellation.
    SremTransmissionAction RequestCancellation(
        const SremRequestKey& key,
        SremUtcTime utcNow);

    // Advance lifecycle timers and produce due retry transmissions.
    std::vector<SremTransmissionAction> Advance(
        SremTimestamp now,
        SremUtcTime utcNow);

    // Returns true when a pending transmission completion was consumed.
    // The success argument indicates the terminal TX result.
    bool OnTransmissionComplete(
        const SremRequestKey& key,
        bool success,
        SremTimestamp completedAt);

    // Confirms the exact protocol transmission reservation.
    // The sequence is the SREM sequence, not PacketContext::sequenceId.
    bool HasPendingTransmission(
        const SremRequestKey& key,
        SremTransmissionAction::Kind kind,
        std::uint8_t sequence) const;

    SremCorrelationResult OnStatus(const SremStatusView& status);
    bool Cancel(const SremRequestKey& key);
    void Tick(const SremTimestamp& now);

private:
    struct Entry
    {
        struct PendingUpdate
        {
            SremRequestPackage package;
            std::uint8_t sequence{0};
            std::uint16_t role{0};
            std::optional<std::uint16_t> vehicleType;
            std::optional<SremServiceProvider> serviceProvider;
            std::uint64_t createdUs{0};
        };

        SremRequestState state{SremRequestState::ActivePending};
        SremRequestKey key;
        std::uint16_t role{0};
        std::optional<std::uint16_t> vehicleType;
        std::optional<SremServiceProvider> serviceProvider;
        SremRequestPackage package;
        std::uint8_t sequence{0};
        std::uint32_t retries{0};
        std::uint64_t createdUs{0};
        std::uint64_t lastSentUs{0};
        std::uint64_t firstTxCompletedUs{0};
        std::uint64_t cancelledAtUs{0};
        std::uint64_t txFailedAtUs{0};
        bool transmissionPending{false};
        bool initialTransmissionCompleted{false};

        SremTransmissionAction::Kind pendingTransmissionKind{
            SremTransmissionAction::Kind::Initial};

        SremRequestState stateBeforeCancellation{
            SremRequestState::ActivePending};

        std::optional<SremRequestPackage> pendingCancellationPackage;
        std::uint8_t pendingCancellationSequence{0};
        std::optional<PendingUpdate> pendingUpdate;
    };

    SremTimingPolicy m_policy;
    std::unordered_map<std::string, Entry> m_entries;
    std::uint8_t m_nextRequestId{0};
    std::uint64_t m_nowUs{0};
};

} // namespace ns3
