#include "vanetza_integration/srem/lifecycle/srem_request_manager.h"

#include <sstream>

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
        if (entry->second.state == SremRequestState::TerminalCancelled ||
            entry->second.state == SremRequestState::TerminalExpired ||
            entry->second.state == SremRequestState::TerminalRejected)
        {
            return {SremGenerationDecision::Action::Suppress,
                    std::nullopt,
                    "request_is_terminal"};
        }

        entry->second.sequence =
            static_cast<std::uint8_t>((entry->second.sequence + 1U) & 0x7FU);
        entry->second.package = package;
        entry->second.retries = 0;
        entry->second.lastSentUs = m_nowUs;

        SremMessage message;
        message.timestamp = command.timestamp;
        message.sequenceNumber = entry->second.sequence;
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
        return {SremGenerationDecision::Action::Send,
                message,
                "request_update_or_cancellation"};
    }

    std::uint8_t allocated = m_nextRequestId;
    bool found = false;
    for (std::uint16_t attempt = 0; attempt <= 256; ++attempt)
    {
        const SremRequestKey key{
            command.requestorStationId,
            package.intersection.region,
            package.intersection.id,
            allocated};
        if (m_entries.find(MakeEntryKey(key)) == m_entries.end())
        {
            found = true;
            break;
        }
        allocated = static_cast<std::uint8_t>((allocated + 1U) & 0xFFU);
    }
    if (!found)
    {
        return {SremGenerationDecision::Action::Suppress,
                std::nullopt,
                "request_id_exhausted"};
    }
    package.requestId = allocated;
    m_nextRequestId =
        static_cast<std::uint8_t>((allocated + 1U) & 0xFFU);

    Entry entry;
    entry.package = package;
    entry.sequence = 0;
    entry.createdUs = m_nowUs;
    entry.lastSentUs = m_nowUs;

    SremRequestKey key = KeyFromPackage(command.requestorStationId, package);
    m_entries[MakeEntryKey(key)] = entry;

    SremMessage message;
    message.timestamp = command.timestamp;
    message.sequenceNumber = entry.sequence;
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

    return {SremGenerationDecision::Action::Send,
            message,
            "new_priority_request"};
}

SremCorrelationResult
SremRequestManager::OnStatus(const SremStatusView& status)
{
    SremRequestKey key{
        status.requesterStationId,
        status.region,
        status.intersectionId,
        status.requestId};
    const auto entry = m_entries.find(MakeEntryKey(key));
    if (entry == m_entries.end())
    {
        return {false, false, "unknown_request"};
    }

    if (entry->second.sequence != status.requestSequence)
    {
        return {false, false, "sequence_mismatch"};
    }

    if (status.status == 1)
    {
        entry->second.state = SremRequestState::ActivePending;
        return {true, false, "processing"};
    }
    if (status.status == 2)
    {
        entry->second.state = SremRequestState::ActiveAccepted;
        return {true, false, "granted"};
    }
    if (status.status == 3)
    {
        entry->second.state = SremRequestState::TerminalRejected;
        return {true, true, "rejected"};
    }
    if (status.status == 4)
    {
        entry->second.state = SremRequestState::TerminalCancelled;
        return {true, true, "cancelled"};
    }

    return {false, false, "unknown_status"};
}

bool
SremRequestManager::Cancel(const SremRequestKey& key)
{
    const auto entry = m_entries.find(MakeEntryKey(key));
    if (entry == m_entries.end())
    {
        return false;
    }
    if (entry->second.state == SremRequestState::TerminalCancelled ||
        entry->second.state == SremRequestState::TerminalExpired)
    {
        return false;
    }

    entry->second.sequence =
        static_cast<std::uint8_t>((entry->second.sequence + 1U) & 0x7FU);
    entry->second.package.requestType =
        SremRequestType::PriorityCancellation;
    entry->second.state = SremRequestState::TerminalCancelled;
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
