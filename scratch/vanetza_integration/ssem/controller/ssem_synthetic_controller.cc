#include "vanetza_integration/ssem/controller/ssem_synthetic_controller.h"

#include <algorithm>
#include <limits>
#include <utility>
#include <vector>

namespace ns3
{
namespace
{

bool
RecordLess(
    const SsemRequestRecord& left,
    const SsemRequestRecord& right)
{
    const auto& leftKey = left.command.key;
    const auto& rightKey = right.command.key;
    if (leftKey.region.has_value() != rightKey.region.has_value())
    {
        return !leftKey.region.has_value();
    }
    if (leftKey.region && *leftKey.region != *rightKey.region)
    {
        return *leftKey.region < *rightKey.region;
    }
    if (leftKey.intersectionId != rightKey.intersectionId)
    {
        return leftKey.intersectionId < rightKey.intersectionId;
    }
    if (leftKey.requestId != rightKey.requestId)
    {
        return leftKey.requestId < rightKey.requestId;
    }
    return leftKey.requesterStationId < rightKey.requesterStationId;
}

bool
IsValidDirectiveStatus(SsemResponseStatus status) noexcept
{
    const auto value = static_cast<std::uint8_t>(status);
    return value >= 1U && value <= 7U;
}

} // namespace

SsemSyntheticScenario
SsemSyntheticController::FixtureScenario()
{
    return SsemSyntheticScenario{};
}

SsemSyntheticController::SsemSyntheticController(
    SsemSyntheticScenario scenario)
    : m_scenario(std::move(scenario))
{
}

void
SsemSyntheticController::SetDirective(
    const SsemRequestKey& key,
    SsemResponseStatus status,
    std::optional<std::uint16_t> durationMs)
{
    if (!IsValidDirectiveStatus(status))
    {
        // `unknown` is an RX negative case and is never an admissible
        // pseudo-cancelled or unset controller decision.
        m_directives.erase(key);
        return;
    }

    m_directives[key] = Directive{status, durationMs};
}

void
SsemSyntheticController::ClearDirective(const SsemRequestKey& key)
{
    m_directives.erase(key);
}

void
SsemSyntheticController::ClearDirectives()
{
    m_directives.clear();
}

bool
SsemSyntheticController::AllowedRole(std::uint16_t role) const
{
    return role == m_scenario.publicTransportRole ||
           role == m_scenario.ambulanceRole;
}

std::uint8_t
SsemSyntheticController::RolePriorityRank(std::uint16_t role) const
{
    if (role == m_scenario.ambulanceRole)
    {
        return 0;
    }
    if (role == m_scenario.publicTransportRole)
    {
        return 1;
    }
    return 2;
}

std::uint16_t
SsemSyntheticController::GrantedDuration(
    const SsemRequestRecord& record,
    const Directive* directive,
    const SsemTimingPolicy& timing) const
{
    if (directive && directive->durationMs)
    {
        return *directive->durationMs;
    }

    std::uint32_t duration = m_scenario.durationMs;
    if (record.command.requestedDurationMs)
    {
        duration = std::min<std::uint32_t>(
            duration,
            *record.command.requestedDurationMs);
    }
    if (timing.grantDuration.count() > 0)
    {
        const auto configured =
            static_cast<std::uint64_t>(timing.grantDuration.count());
        duration = static_cast<std::uint32_t>(
            std::min<std::uint64_t>(duration, configured));
    }
    return static_cast<std::uint16_t>(duration);
}

SsemPolicyDecision
SsemSyntheticController::Decide(
    const SsemTrafficSnapshot&,
    const std::vector<SsemRequestRecord>& requests,
    const SsemTimingPolicy& timing)
{
    SsemPolicyDecision decision;
    decision.reason = "synthetic_policy";

    std::vector<const SsemRequestRecord*> ordered;
    ordered.reserve(requests.size());
    for (const auto& record : requests)
    {
        ordered.push_back(&record);
    }
    std::sort(
        ordered.begin(),
        ordered.end(),
        [](const SsemRequestRecord* left, const SsemRequestRecord* right) {
            return RecordLess(*left, *right);
        });

    struct Entry
    {
        const SsemRequestRecord* record{nullptr};
        SsemResponseStatus status{SsemResponseStatus::Processing};
        bool terminal{false};
        const Directive* directive{nullptr};
    };

    std::vector<Entry> entries;
    entries.reserve(ordered.size());

    for (const auto* record : ordered)
    {
        Entry entry;
        entry.record = record;

        const auto directiveIt =
            m_directives.find(record->command.key);
        if (directiveIt != m_directives.end() &&
            IsValidDirectiveStatus(directiveIt->second.status))
        {
            entry.directive = &directiveIt->second;
        }

        if (!AllowedRole(record->command.role))
        {
            entry.status = SsemResponseStatus::Rejected;
            entry.terminal = true;
        }
        else if (entry.directive != nullptr)
        {
            entry.status = entry.directive->status;
            const auto value = static_cast<std::uint8_t>(entry.status);
            entry.terminal = value == 5U || value == 6U || value == 7U;
        }
        else
        {
            switch (record->status)
            {
                case SsemResponseStatus::Rejected:
                case SsemResponseStatus::MaxPresence:
                case SsemResponseStatus::ReserviceLocked:
                    // Terminal for the current request version.
                    entry.status = record->status;
                    entry.terminal = true;
                    break;
                case SsemResponseStatus::Granted:
                    // A grant is only valid while an explicit directive is
                    // active; losing the directive revokes it without ever
                    // auto-promoting processing.
                    entry.status = SsemResponseStatus::Processing;
                    break;
                case SsemResponseStatus::WatchOtherTraffic:
                case SsemResponseStatus::Requested:
                case SsemResponseStatus::Processing:
                case SsemResponseStatus::Unknown:
                default:
                    entry.status = SsemResponseStatus::Processing;
                    break;
            }
        }

        entries.push_back(entry);
    }

    // Deterministic competition pass: active emergency traffic outranks
    // public transport; lower-priority pending/granted requests watch other
    // traffic while a higher-priority request is active.
    for (auto& entry : entries)
    {
        if (entry.terminal ||
            entry.status == SsemResponseStatus::Rejected ||
            entry.status == SsemResponseStatus::MaxPresence ||
            entry.status == SsemResponseStatus::ReserviceLocked)
        {
            continue;
        }

        const std::uint8_t ownRank =
            RolePriorityRank(entry.record->command.role);
        bool higherPriorityActive = false;
        for (const auto& other : entries)
        {
            if (&other == &entry ||
                other.status == SsemResponseStatus::Rejected ||
                other.status == SsemResponseStatus::MaxPresence ||
                other.status == SsemResponseStatus::ReserviceLocked)
            {
                continue;
            }
            if (RolePriorityRank(other.record->command.role) < ownRank)
            {
                higherPriorityActive = true;
                break;
            }
        }

        if (higherPriorityActive &&
            (entry.status == SsemResponseStatus::Processing ||
             entry.status == SsemResponseStatus::Granted ||
             entry.status == SsemResponseStatus::Requested ||
             entry.status == SsemResponseStatus::WatchOtherTraffic))
        {
            entry.status = SsemResponseStatus::WatchOtherTraffic;
        }
    }

    decision.responses.reserve(entries.size());
    for (const auto& entry : entries)
    {
        SsemResponseDecision response;
        response.key = entry.record->command.key;
        response.status = entry.status;
        response.priorityRank =
            RolePriorityRank(entry.record->command.role);
        if (entry.status == SsemResponseStatus::Granted)
        {
            response.durationMs = GrantedDuration(
                *entry.record,
                entry.directive,
                timing);
        }
        decision.responses.push_back(response);
    }

    return decision;
}

} // namespace ns3
