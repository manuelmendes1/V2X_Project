#include "vanetza_integration/ssem/registry/ssem_request_registry.h"

#include <algorithm>
#include <limits>
#include <utility>

namespace ns3
{
namespace
{

bool SameUtc(const SsemUtcTime& left, const SsemUtcTime& right)
{
    return left.minuteOfYear == right.minuteOfYear &&
           left.dSecond == right.dSecond;
}

bool SameLane(
    const std::optional<SsemLaneAccess>& left,
    const std::optional<SsemLaneAccess>& right)
{
    if (left.has_value() != right.has_value())
    {
        return false;
    }
    return !left.has_value() || left->lane == right->lane;
}

bool SameOptionalUtc(
    const std::optional<SsemUtcTime>& left,
    const std::optional<SsemUtcTime>& right)
{
    if (left.has_value() != right.has_value())
    {
        return false;
    }
    return !left.has_value() || SameUtc(*left, *right);
}

bool ValidUtc(const SsemUtcTime& time)
{
    return IsValidSsemUtc(time);
}

bool ValidateCommand(const SsemRequestCommand& command)
{
    if (command.key.requesterStationId == 0 ||
        command.requestSequence > 127U ||
        !ValidUtc(command.requestTimestamp))
    {
        return false;
    }

    if (command.estimatedArrival &&
        !ValidUtc(*command.estimatedArrival))
    {
        return false;
    }

    return true;
}

bool SameContent(
    const SsemRequestCommand& left,
    const SsemRequestCommand& right)
{
    // requestTimestamp changes on SREM retries, so it is not part of the
    // semantic content that defines a duplicate or a conflict.
    return left.key == right.key &&
           left.action == right.action &&
           left.requestSequence == right.requestSequence &&
           left.role == right.role &&
           left.inbound.lane == right.inbound.lane &&
           SameLane(left.outbound, right.outbound) &&
           SameOptionalUtc(left.estimatedArrival, right.estimatedArrival) &&
           left.requestedDurationMs == right.requestedDurationMs &&
           left.requesterCertificateIdHex ==
               right.requesterCertificateIdHex;
}

enum class SequenceOrder
{
    Same,
    Newer,
    Older,
    Ambiguous
};

SequenceOrder CompareSequence(std::uint8_t candidate, std::uint8_t current)
{
    const int delta =
        (static_cast<int>(candidate) - static_cast<int>(current) + 128) % 128;

    if (delta == 0)
    {
        return SequenceOrder::Same;
    }
    if (delta < 64)
    {
        return SequenceOrder::Newer;
    }
    if (delta > 64)
    {
        return SequenceOrder::Older;
    }
    return SequenceOrder::Ambiguous;
}

bool RecordKeyLess(
    const SsemRequestRecord& left,
    const SsemRequestRecord& right)
{
    if (left.command.key.region != right.command.key.region)
    {
        return left.command.key.region < right.command.key.region;
    }
    if (left.command.key.intersectionId !=
        right.command.key.intersectionId)
    {
        return left.command.key.intersectionId <
               right.command.key.intersectionId;
    }
    if (left.command.key.requesterStationId !=
        right.command.key.requesterStationId)
    {
        return left.command.key.requesterStationId <
               right.command.key.requesterStationId;
    }
    return left.command.key.requestId < right.command.key.requestId;
}

std::uint64_t ToMicroseconds(
    const std::chrono::milliseconds& duration) noexcept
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

} // namespace

SsemRequestRegistry::SsemRequestRegistry(SsemTimingPolicy policy)
    : m_policy(std::move(policy))
{
}

void
SsemRequestRegistry::ExpireAt(std::uint64_t nowUs)
{
    const std::uint64_t ttlUs = ToMicroseconds(m_policy.requestTtl);

    if (ttlUs == 0U)
    {
        return;
    }

    m_records.erase(
        std::remove_if(
            m_records.begin(),
            m_records.end(),
            [nowUs, ttlUs](const SsemRequestRecord& record) {
                return nowUs >= record.lastSeenAtSimUs &&
                       nowUs - record.lastSeenAtSimUs >= ttlUs;
            }),
        m_records.end());
}

SsemRegistryVerdict
SsemRequestRegistry::Upsert(
    const SsemRequestCommand& command,
    const SsemReceiveMetadata& metadata)
{
    if (metadata.senderStationId != 0 &&
        metadata.senderStationId != command.key.requesterStationId)
    {
        return {false, false, "srem_requestor_station_mismatch"};
    }

    if (!ValidateCommand(command))
    {
        return {false, false, "invalid_request_command"};
    }

    const std::uint64_t nowUs = metadata.receivedAtSimUs;
    ExpireAt(nowUs);

    const auto found = std::find_if(
        m_records.begin(),
        m_records.end(),
        [&command](const SsemRequestRecord& record) {
            return record.command.key == command.key;
        });

    if (found == m_records.end())
    {
        if (command.action != SsemRequestAction::New)
        {
            return {false, false, "unknown_request"};
        }

        SsemRequestRecord record{};
        record.command = command;
        record.status = SsemResponseStatus::Requested;
        record.lastChangedAtSimUs = nowUs;
        record.lastSeenAtSimUs = nowUs;

        const auto insertion = std::lower_bound(
            m_records.begin(),
            m_records.end(),
            record,
            RecordKeyLess);
        m_records.insert(insertion, record);
        return {true, true, "new_request"};
    }

    SsemRequestRecord& record = *found;
    const SequenceOrder order =
        CompareSequence(command.requestSequence,
                        record.command.requestSequence);

    if (command.action == SsemRequestAction::New)
    {
        if (order == SequenceOrder::Same)
        {
            if (!SameContent(command, record.command))
            {
                return {false, false, "srem_sequence_conflict"};
            }
            record.lastSeenAtSimUs = nowUs;
            return {true, false, "duplicate_request"};
        }
        if (order == SequenceOrder::Newer)
        {
            return {false, false, "request_key_in_use"};
        }
        if (order == SequenceOrder::Older)
        {
            return {false, false, "stale_request_sequence"};
        }
        return {false, false, "srem_sequence_conflict"};
    }

    if (command.action == SsemRequestAction::Update)
    {
        if (order == SequenceOrder::Same)
        {
            if (!SameContent(command, record.command))
            {
                return {false, false, "srem_sequence_conflict"};
            }
            record.lastSeenAtSimUs = nowUs;
            return {true, false, "duplicate_request"};
        }
        if (order == SequenceOrder::Newer)
        {
            record.command = command;
            record.status = SsemResponseStatus::Requested;
            record.lastChangedAtSimUs = nowUs;
            record.lastSeenAtSimUs = nowUs;
            return {true, true, "request_updated"};
        }
        if (order == SequenceOrder::Older)
        {
            return {false, false, "stale_request_sequence"};
        }
        return {false, false, "srem_sequence_conflict"};
    }

    // Cancellation removes the active key without inventing a cancelled SSEM
    // status. Only a newer sequence is allowed to cancel the current version.
    if (order == SequenceOrder::Newer)
    {
        m_records.erase(found);
        return {true, true, "request_cancelled"};
    }
    if (order == SequenceOrder::Older)
    {
        return {false, false, "stale_request_sequence"};
    }
    return {false, false, "srem_sequence_conflict"};
}

std::vector<SsemRequestRecord>
SsemRequestRegistry::Snapshot() const
{
    return m_records;
}

bool
SsemRequestRegistry::ApplyStatus(
    const SsemRequestKey& key,
    SsemResponseStatus status)
{
    const auto found = std::find_if(
        m_records.begin(),
        m_records.end(),
        [&key](const SsemRequestRecord& record) {
            return record.command.key == key;
        });

    if (found == m_records.end())
    {
        return false;
    }

    found->status = status;
    return true;
}

void
SsemRequestRegistry::Tick(const std::chrono::microseconds& now)
{
    const std::uint64_t nowUs = now.count() <= 0
        ? 0U
        : static_cast<std::uint64_t>(now.count());
    ExpireAt(nowUs);
}

} // namespace ns3
