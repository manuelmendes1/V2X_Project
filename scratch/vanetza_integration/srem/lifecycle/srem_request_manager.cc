#include "vanetza_integration/srem/lifecycle/srem_request_manager.h"

#include <limits>
#include <sstream>
#include <utility>

namespace ns3
{
namespace
{

std::string MakeEntryKey(const SremRequestKey& key)
{
    std::ostringstream out;
    out << key.requestorStationId << '|'
        << (key.region ? std::to_string(*key.region) : "-") << '|'
        << key.intersectionId << '|'
        << static_cast<unsigned>(key.requestId);
    return out.str();
}

SremRequestKey KeyFromPackage(
    std::uint32_t stationId,
    const SremRequestPackage& package)
{
    SremRequestKey key;
    key.requestorStationId = stationId;
    key.region = package.intersection.region;
    key.intersectionId = package.intersection.id;
    key.requestId = package.requestId;
    return key;
}

std::uint64_t
ToNonNegativeMicroseconds(const SremTimestamp& timestamp) noexcept
{
    return timestamp.count() <= 0
        ? 0U
        : static_cast<std::uint64_t>(timestamp.count());
}

std::uint64_t
ToMicroseconds(const std::chrono::milliseconds& duration) noexcept
{
    if (duration.count() <= 0)
    {
        return 0U;
    }

    const auto count = static_cast<std::uint64_t>(duration.count());
    const auto maximum = std::numeric_limits<std::uint64_t>::max();

    if (count > maximum / 1000U)
    {
        return maximum;
    }

    return count * 1000U;
}

bool
Elapsed(
    std::uint64_t nowUs,
    std::uint64_t sinceUs,
    std::uint64_t intervalUs) noexcept
{
    return nowUs >= sinceUs &&
           nowUs - sinceUs >= intervalUs;
}

} // namespace

SremRequestManager::SremRequestManager(SremTimingPolicy policy)
    : m_policy(std::move(policy))
{}

SremGenerationDecision
SremRequestManager::Submit(const SremRequestCommand& command)
{
    if (command.requestorStationId == 0)
    {
        return {SremGenerationDecision::Action::Suppress,
                std::nullopt,
                "invalid_requestor_station"};
    }

    SremRequestPackage package;
    package.intersection = command.intent.intersection;
    package.requestType = command.intent.requestType;
    package.inbound = command.intent.inbound;
    package.outbound = command.intent.outbound;
    package.estimatedArrival = command.intent.estimatedArrival;
    package.durationMs = command.intent.durationMs;

    // --------------------------------------------------------
    // Update/cancellation of an existing request.
    // Build and validate the candidate before committing state.
    // --------------------------------------------------------
    if (command.existingRequestId)
    {
        package.requestId = *command.existingRequestId;

        SremRequestKey key{
            command.requestorStationId,
            package.intersection.region,
            package.intersection.id,
            package.requestId};

        const auto entry = m_entries.find(MakeEntryKey(key));

        if (entry == m_entries.end())
        {
            return {SremGenerationDecision::Action::Suppress,
                    std::nullopt,
                    "unknown_existing_request_id"};
        }

        if (entry->second.state == SremRequestState::CancellationPending ||
            entry->second.state == SremRequestState::TerminalCancelled ||
            entry->second.state == SremRequestState::TerminalExpired ||
            entry->second.state == SremRequestState::TerminalRejected ||
            entry->second.state == SremRequestState::TerminalTxFailed)
        {
            return {SremGenerationDecision::Action::Suppress,
                    std::nullopt,
                    "request_is_terminal"};
        }

        // Completion callbacks are correlated by request key.
        // Do not replace the entry while a transmission is outstanding.
        if (entry->second.transmissionPending)
        {
            return {SremGenerationDecision::Action::Suppress,
                    std::nullopt,
                    "request_transmission_pending"};
        }

        const std::uint8_t nextSequence =
            static_cast<std::uint8_t>(
                (entry->second.sequence + 1U) & 0x7FU);

        SremMessage message{};
        message.timestamp = command.timestamp;
        message.sequenceNumber = nextSequence;
        message.requestor.stationId = command.requestorStationId;
        message.requestor.role = command.role;
        message.requestor.vehicleType = command.vehicleType;
        message.requestor.serviceProvider = command.serviceProvider;
        message.requests = std::vector<SremRequestPackage>{package};

        if (!IsValidSremMessage(message))
        {
            return {SremGenerationDecision::Action::Suppress,
                    std::nullopt,
                    "invalid_srem_message"};
        }

        // Stage the update. Keep the committed request unchanged until
        // its transmission has a successful terminal result.
        Entry::PendingUpdate pendingUpdate{};
        pendingUpdate.package = package;
        pendingUpdate.sequence = nextSequence;
        pendingUpdate.role = command.role;
        pendingUpdate.vehicleType = command.vehicleType;
        pendingUpdate.serviceProvider = command.serviceProvider;
        pendingUpdate.createdUs = m_nowUs;

        entry->second.pendingUpdate = std::move(pendingUpdate);
        entry->second.transmissionPending = true;
        entry->second.pendingTransmissionKind =
            SremTransmissionAction::Kind::Update;

        return {SremGenerationDecision::Action::Send,
                message,
                "request_update_or_cancellation"};
    }

    // --------------------------------------------------------
    // New request: locate a free ID or a cancelled ID whose hold expired.
    // The old entry is retained as a sequence tombstone until reuse.
    std::uint8_t allocated = m_nextRequestId;
    bool found = false;

    const std::uint64_t cancelHoldUs =
        ToMicroseconds(m_policy.cancelHold);
    const std::uint64_t txFailureHoldUs =
        ToMicroseconds(m_policy.txFailureHold);

    auto reusableEntry = m_entries.end();

    for (std::uint16_t attempt = 0; attempt < 256; ++attempt)
    {
        const SremRequestKey candidateKey{
            command.requestorStationId,
            package.intersection.region,
            package.intersection.id,
            allocated};

        const auto candidate =
            m_entries.find(MakeEntryKey(candidateKey));

        if (candidate == m_entries.end())
        {
            reusableEntry = m_entries.end();
            found = true;
            break;
        }

        const bool cancelledHoldExpired =
            candidate->second.state == SremRequestState::TerminalCancelled &&
            !candidate->second.transmissionPending &&
            Elapsed(
                m_nowUs,
                candidate->second.cancelledAtUs,
                cancelHoldUs);

        const bool failedInitialHoldExpired =
            candidate->second.state == SremRequestState::TerminalTxFailed &&
            !candidate->second.transmissionPending &&
            Elapsed(
                m_nowUs,
                candidate->second.txFailedAtUs,
                txFailureHoldUs);

        if (cancelledHoldExpired || failedInitialHoldExpired)
        {
            reusableEntry = candidate;
            found = true;
            break;
        }

        allocated =
            static_cast<std::uint8_t>((allocated + 1U) & 0xFFU);
    }

    if (!found)
    {
        return {SremGenerationDecision::Action::Suppress,
                std::nullopt,
                "request_id_exhausted"};
    }

    package.requestId = allocated;

    // A reused ID continues from the sequence of its terminal
    // tombstone. This makes responses to the old request stale.
    const std::uint8_t initialSequence =
        reusableEntry == m_entries.end()
            ? static_cast<std::uint8_t>(0)
            : static_cast<std::uint8_t>(
                (reusableEntry->second.sequence + 1U) & 0x7FU);

    SremMessage message{};
    message.timestamp = command.timestamp;
    message.sequenceNumber = initialSequence;
    message.requestor.stationId = command.requestorStationId;
    message.requestor.role = command.role;
    message.requestor.vehicleType = command.vehicleType;
    message.requestor.serviceProvider = command.serviceProvider;
    message.requests = std::vector<SremRequestPackage>{package};

    if (!IsValidSremMessage(message))
    {
        return {SremGenerationDecision::Action::Suppress,
                std::nullopt,
                "invalid_srem_message"};
    }

    Entry entry{};
    entry.key = KeyFromPackage(command.requestorStationId, package);
    entry.role = command.role;
    entry.vehicleType = command.vehicleType;
    entry.serviceProvider = command.serviceProvider;
    entry.package = package;
    entry.sequence = initialSequence;
    entry.createdUs = m_nowUs;
    entry.lastSentUs = 0;
    entry.firstTxCompletedUs = 0;
    entry.cancelledAtUs = 0;
    entry.txFailedAtUs = 0;
    entry.transmissionPending = true;
    entry.initialTransmissionCompleted = false;
    entry.pendingTransmissionKind =
        SremTransmissionAction::Kind::Initial;

    if (reusableEntry == m_entries.end())
    {
        const auto insertion =
            m_entries.emplace(MakeEntryKey(entry.key), entry);

        if (!insertion.second)
        {
            return {SremGenerationDecision::Action::Suppress,
                    std::nullopt,
                    "request_state_insert_failed"};
        }
    }
    else
    {
        // Preserve the key slot, but replace its terminal tombstone only
        // after candidate message validation has succeeded.
        reusableEntry->second = entry;
    }

    // Consume the allocator only after validation and state installation.
    m_nextRequestId =
        static_cast<std::uint8_t>((allocated + 1U) & 0xFFU);

    return {SremGenerationDecision::Action::Send,
            message,
            "new_priority_request"};

}

SremTransmissionAction
SremRequestManager::RequestCancellation(
    const SremRequestKey& key,
    SremUtcTime utcNow)
{
    SremTransmissionAction rejected{};
    rejected.action = SremGenerationDecision::Action::Suppress;
    rejected.kind = SremTransmissionAction::Kind::Cancellation;
    rejected.key = key;

    if (!IsValidSremUtc(utcNow))
    {
        return rejected;
    }

    const auto entry = m_entries.find(MakeEntryKey(key));

    if (entry == m_entries.end())
    {
        return rejected;
    }

    Entry& request = entry->second;

    if (request.transmissionPending ||
        !request.initialTransmissionCompleted ||
        (request.state != SremRequestState::ActivePending &&
         request.state != SremRequestState::ActiveAccepted))
    {
        return rejected;
    }

    SremRequestPackage cancellationPackage = request.package;
    cancellationPackage.requestType =
        SremRequestType::PriorityCancellation;

    const std::uint8_t cancellationSequence =
        static_cast<std::uint8_t>((request.sequence + 1U) & 0x7FU);

    SremMessage message{};
    message.timestamp = utcNow;
    message.sequenceNumber = cancellationSequence;
    message.requestor.stationId = key.requestorStationId;
    message.requestor.role = request.role;
    message.requestor.vehicleType = request.vehicleType;
    message.requestor.serviceProvider = request.serviceProvider;
    message.requests =
        std::vector<SremRequestPackage>{cancellationPackage};

    if (!IsValidSremMessage(message))
    {
        return rejected;
    }

    SremTransmissionAction action{};
    action.action = SremGenerationDecision::Action::Send;
    action.kind = SremTransmissionAction::Kind::Cancellation;
    action.message = std::move(message);
    action.key = key;

    // Keep the committed request unchanged until terminal TX success.
    request.stateBeforeCancellation = request.state;
    request.pendingCancellationPackage = cancellationPackage;
    request.pendingCancellationSequence = cancellationSequence;
    request.state = SremRequestState::CancellationPending;
    request.transmissionPending = true;
    request.pendingTransmissionKind =
        SremTransmissionAction::Kind::Cancellation;

    return action;
}

std::vector<SremTransmissionAction>
SremRequestManager::Advance(
    SremTimestamp now,
    SremUtcTime utcNow)
{
    // Keep the existing content-TTL policy authoritative.
    Tick(now);

    std::vector<SremTransmissionAction> actions;
    const std::uint64_t nowUs = ToNonNegativeMicroseconds(now);

    if (!IsValidSremUtc(utcNow))
    {
        return actions;
    }

    const std::uint64_t retryIntervalUs =
        ToMicroseconds(m_policy.retryInterval);

    const std::uint64_t responseTimeoutUs =
        ToMicroseconds(m_policy.responseTimeout);

    for (auto& item : m_entries)
    {
        Entry& entry = item.second;

        if (entry.state != SremRequestState::ActivePending)
        {
            continue;
        }

        // Do not schedule another transmission while one is outstanding.
        if (entry.transmissionPending)
        {
            continue;
        }

        // A response timer only exists after a successful initial TX.
        if (!entry.initialTransmissionCompleted)
        {
            continue;
        }

        // Response timeout takes precedence over retry at the boundary.
        if (responseTimeoutUs > 0U &&
            Elapsed(
                nowUs,
                entry.firstTxCompletedUs,
                responseTimeoutUs))
        {
            entry.state = SremRequestState::TerminalExpired;
            continue;
        }

        if (retryIntervalUs == 0U ||
            m_policy.maxRetries == 0U ||
            entry.retries >= m_policy.maxRetries)
        {
            continue;
        }

        if (!Elapsed(nowUs, entry.lastSentUs, retryIntervalUs))
        {
            continue;
        }

        SremMessage retryMessage{};
        retryMessage.timestamp = utcNow;
        retryMessage.sequenceNumber = entry.sequence;
        retryMessage.requestor.stationId =
            entry.key.requestorStationId;
        retryMessage.requestor.role = entry.role;
        retryMessage.requestor.vehicleType = entry.vehicleType;
        retryMessage.requestor.serviceProvider = entry.serviceProvider;
        retryMessage.requests =
            std::vector<SremRequestPackage>{entry.package};

        // An invalid timestamp or message must not consume a retry.
        if (!IsValidSremMessage(retryMessage))
        {
            continue;
        }

        SremTransmissionAction action{};
        action.action = SremGenerationDecision::Action::Send;
        action.kind = SremTransmissionAction::Kind::Retry;
        action.message = std::move(retryMessage);
        action.key = entry.key;
        action.retryNumber = entry.retries + 1U;

        actions.push_back(std::move(action));

        // Reserve the attempt immediately. This prevents duplicate
        // emission if Advance() is called again before TX completion.
        entry.transmissionPending = true;
        entry.pendingTransmissionKind =
            SremTransmissionAction::Kind::Retry;
        ++entry.retries;
    }

    return actions;
}

bool
SremRequestManager::OnTransmissionComplete(
    const SremRequestKey& key,
    bool success,
    SremTimestamp completedAt)
{
    const auto entry = m_entries.find(MakeEntryKey(key));

    if (entry == m_entries.end() ||
        !entry->second.transmissionPending)
    {
        return false;
    }

    Entry& request = entry->second;
    const auto completedKind = request.pendingTransmissionKind;

    // Validate the cancellation transaction before consuming its callback.
    if (completedKind == SremTransmissionAction::Kind::Cancellation &&
        !request.pendingCancellationPackage)
    {
        return false;
    }

    if (completedKind == SremTransmissionAction::Kind::Update &&
        !request.pendingUpdate)
    {
        return false;
    }

    const std::uint64_t completedUs =
        ToNonNegativeMicroseconds(completedAt);

    if (completedUs > m_nowUs)
    {
        m_nowUs = completedUs;
    }

    request.transmissionPending = false;
    request.pendingTransmissionKind =
        SremTransmissionAction::Kind::Initial;

    if (completedKind == SremTransmissionAction::Kind::Cancellation)
    {
        if (success)
        {
            request.package = *request.pendingCancellationPackage;
            request.sequence = request.pendingCancellationSequence;
            request.state = SremRequestState::TerminalCancelled;
            request.lastSentUs = completedUs;
            request.cancelledAtUs = completedUs;
        }
        else
        {
            // The committed package and sequence were never changed.
            request.state = request.stateBeforeCancellation;
        }

        request.pendingCancellationPackage.reset();
        request.pendingCancellationSequence = 0;
        return true;
    }

    if (completedKind == SremTransmissionAction::Kind::Update)
    {
        const Entry::PendingUpdate pendingUpdate =
            std::move(*request.pendingUpdate);

        request.pendingUpdate.reset();

        if (success)
        {
            request.package = pendingUpdate.package;
            request.sequence = pendingUpdate.sequence;
            request.role = pendingUpdate.role;
            request.vehicleType = pendingUpdate.vehicleType;
            request.serviceProvider = pendingUpdate.serviceProvider;
            request.createdUs = pendingUpdate.createdUs;
            request.retries = 0;
            request.initialTransmissionCompleted = true;
            request.state = SremRequestState::ActivePending;
            request.firstTxCompletedUs = completedUs;
            request.lastSentUs = completedUs;
        }

        // Failure discards the candidate and preserves the committed request.
        return true;
    }

    if (!success)
    {
        if (completedKind == SremTransmissionAction::Kind::Initial &&
            !request.initialTransmissionCompleted)
        {
            request.state = SremRequestState::TerminalTxFailed;
            request.txFailedAtUs = completedUs;
        }
        else if (request.initialTransmissionCompleted)
        {
            request.lastSentUs = completedUs;
        }

        return true;
    }

    if (!request.initialTransmissionCompleted)
    {
        request.initialTransmissionCompleted = true;
        request.firstTxCompletedUs = completedUs;
    }

    request.lastSentUs = completedUs;
    return true;
}

bool
SremRequestManager::HasPendingTransmission(
    const SremRequestKey& key,
    SremTransmissionAction::Kind kind,
    std::uint8_t sequence) const
{
    const auto entry = m_entries.find(MakeEntryKey(key));

    if (entry == m_entries.end() ||
        !entry->second.transmissionPending ||
        entry->second.pendingTransmissionKind != kind)
    {
        return false;
    }

    const Entry& request = entry->second;

    switch (kind)
    {
    case SremTransmissionAction::Kind::Initial:
    case SremTransmissionAction::Kind::Retry:
        return request.sequence == sequence;

    case SremTransmissionAction::Kind::Update:
        return request.pendingUpdate.has_value() &&
               request.pendingUpdate->sequence == sequence;

    case SremTransmissionAction::Kind::Cancellation:
        return request.pendingCancellationPackage.has_value() &&
               request.pendingCancellationSequence == sequence;
    }

    return false;
}


SremCorrelationResult
SremRequestManager::OnStatus(const SremStatusView& status)
{
    const SremRequestKey key{
        status.requesterStationId,
        status.region,
        status.intersectionId,
        status.requestId};

    const auto entry = m_entries.find(MakeEntryKey(key));
    if (entry == m_entries.end())
    {
        return {false, false, "unknown_request"};
    }

    if (entry->second.state == SremRequestState::CancellationPending)
    {
        return {false, false, "request_cancellation_pending"};
    }

    if (entry->second.state == SremRequestState::TerminalCancelled ||
        entry->second.state == SremRequestState::TerminalExpired ||
        entry->second.state == SremRequestState::TerminalRejected ||
        entry->second.state == SremRequestState::TerminalTxFailed)
    {
        return {false, false, "request_is_terminal"};
    }

    const Entry& request = entry->second;

    // A sequência identifica a versão exata do pedido SREM.
    if (request.sequence != status.requestSequence)
    {
        return {false, false, "sequence_mismatch"};
    }

    // Role é obrigatório no perfil correlacionável.
    if (!status.role.has_value())
    {
        return {false, false, "role_missing"};
    }
    if (*status.role != request.role)
    {
        return {false, false, "role_mismatch"};
    }

    if (status.inbound.lane != request.package.inbound.lane)
    {
        return {false, false, "inbound_lane_mismatch"};
    }

    const bool outboundPresenceMatches =
        status.outbound.has_value() ==
        request.package.outbound.has_value();

    const bool outboundValueMatches =
        !status.outbound.has_value() ||
        status.outbound->lane == request.package.outbound->lane;

    if (!outboundPresenceMatches || !outboundValueMatches)
    {
        return {false, false, "outbound_lane_mismatch"};
    }

    if (status.durationMs.has_value() &&
        request.package.durationMs.has_value() &&
        *status.durationMs > *request.package.durationMs)
    {
        return {false, false, "response_duration_exceeds_requested"};
    }

    switch (status.status)
    {
        case 1: // requested
            entry->second.state = SremRequestState::ActivePending;
            return {true, false, "requested"};

        case 2: // processing
            entry->second.state = SremRequestState::ActivePending;
            return {true, false, "processing"};

        case 3: // watchOtherTraffic
            entry->second.state = SremRequestState::ActivePending;
            return {true, false, "watch_other_traffic"};

        case 4: // granted
            entry->second.state = SremRequestState::ActiveAccepted;
            return {true, false, "granted"};

        case 5: // rejected
            entry->second.state = SremRequestState::TerminalRejected;
            return {true, true, "rejected"};

        case 6: // maxPresence
            entry->second.state = SremRequestState::TerminalRejected;
            return {true, true, "max_presence"};

        case 7: // reserviceLocked
            entry->second.state = SremRequestState::TerminalRejected;
            return {true, true, "reservice_locked"};

        case 0:
            return {false, false, "unknown_status"};

        default:
            return {false, false, "unsupported_ssem_status"};
    }
}

bool
SremRequestManager::Cancel(const SremRequestKey& key)
{
    const auto entry = m_entries.find(MakeEntryKey(key));
    if (entry == m_entries.end())
    {
        return false;
    }
    if (entry->second.state == SremRequestState::CancellationPending ||
        entry->second.transmissionPending ||
        entry->second.state == SremRequestState::TerminalCancelled ||
        entry->second.state == SremRequestState::TerminalExpired ||
        entry->second.state == SremRequestState::TerminalRejected ||
        entry->second.state == SremRequestState::TerminalTxFailed)
    {
        return false;
    }

    entry->second.sequence =
        static_cast<std::uint8_t>((entry->second.sequence + 1U) & 0x7FU);
    entry->second.package.requestType =
        SremRequestType::PriorityCancellation;
    entry->second.state = SremRequestState::TerminalCancelled;
    entry->second.cancelledAtUs = m_nowUs;
    entry->second.retries = 0;
    return true;
}

void
SremRequestManager::Tick(const SremTimestamp& now)
{
    m_nowUs =
        static_cast<std::uint64_t>(
            now.count() < 0 ? 0 : now.count());

    if (m_policy.contentTtl.count() <= 0)
    {
        return;
    }

    const std::uint64_t ttlUs =
        static_cast<std::uint64_t>(m_policy.contentTtl.count()) * 1000U;

    for (auto& item : m_entries)
    {
        auto& entry = item.second;
        if (entry.state == SremRequestState::ActivePending ||
            entry.state == SremRequestState::ActiveAccepted)
        {
            if (m_nowUs >= entry.createdUs &&
                m_nowUs - entry.createdUs >= ttlUs)
            {
                entry.state = SremRequestState::TerminalExpired;
            }
        }
    }
}

} // namespace ns3
