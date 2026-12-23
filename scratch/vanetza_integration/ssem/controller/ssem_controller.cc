#include "vanetza_integration/ssem/controller/ssem_controller.h"

#include <algorithm>
#include <limits>
#include <set>
#include <sstream>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace ns3
{
namespace
{

constexpr std::uint8_t kMaximumProfileCardinality = 32;
constexpr std::uint8_t kSequenceModulus = 128;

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

std::uint64_t
NowMicroseconds(const std::chrono::microseconds& now) noexcept
{
    return now.count() <= 0
        ? 0U
        : static_cast<std::uint64_t>(now.count());
}

std::uint8_t
NextSequence(std::uint8_t sequence) noexcept
{
    return static_cast<std::uint8_t>(
        (static_cast<unsigned>(sequence) + 1U) % kSequenceModulus);
}

std::uint8_t
EffectiveLimit(std::uint8_t configured) noexcept
{
    if (configured == 0)
    {
        return kMaximumProfileCardinality;
    }
    return std::min(configured, kMaximumProfileCardinality);
}

std::string
IntersectionKeyString(
    const std::optional<std::uint16_t>& region,
    std::uint16_t intersectionId)
{
    std::string key = region ? "r" + std::to_string(*region) : "r-";
    key += ':';
    key += std::to_string(intersectionId);
    return key;
}

bool
UtcLess(const SsemUtcTime& left, const SsemUtcTime& right)
{
    if (left.minuteOfYear != right.minuteOfYear)
    {
        return left.minuteOfYear < right.minuteOfYear;
    }
    return left.dSecond < right.dSecond;
}

bool
IntersectionLess(
    const SsemIntersectionReference& left,
    const SsemIntersectionReference& right)
{
    if (left.region.has_value() != right.region.has_value())
    {
        return !left.region.has_value();
    }
    if (left.region && *left.region != *right.region)
    {
        return *left.region < *right.region;
    }
    return left.id < right.id;
}

void
AppendNumber(std::string& output, std::uint64_t value)
{
    output += std::to_string(value);
    output += ';';
}

void
AppendOptionalNumber(
    std::string& output,
    const std::optional<std::uint16_t>& value)
{
    if (value)
    {
        output += 'p';
        AppendNumber(output, *value);
    }
    else
    {
        output += "n;";
    }
}

void
AppendOptionalUtc(
    std::string& output,
    const std::optional<SsemUtcTime>& value)
{
    if (value)
    {
        output += 'p';
        AppendNumber(output, value->minuteOfYear);
        AppendNumber(output, value->dSecond);
    }
    else
    {
        output += "n;";
    }
}

std::string
PackageFingerprint(const SsemStatusPackage& package)
{
    std::string output;
    if (package.requester)
    {
        output += 'r';
        AppendNumber(output, package.requester->stationId);
        AppendNumber(output, package.requester->requestId);
        AppendNumber(output, package.requester->sequenceNumber);
        AppendOptionalNumber(output, package.requester->role);
    }
    else
    {
        output += "r-;";
    }
    output += 'i';
    AppendNumber(output, package.inbound.lane);
    if (package.outbound)
    {
        output += 'o';
        AppendNumber(output, package.outbound->lane);
    }
    else
    {
        output += "on;";
    }
    AppendOptionalUtc(output, package.estimatedArrival);
    AppendOptionalNumber(output, package.durationMs);
    output += 's';
    AppendNumber(output, static_cast<std::uint8_t>(package.status));
    return output;
}

std::string
IntersectionFingerprint(const SsemStatus& status)
{
    std::string output;
    output += status.intersection.region
        ? "r" + std::to_string(*status.intersection.region)
        : "r-";
    output += ':';
    AppendNumber(output, status.intersection.id);

    std::vector<std::string> packages;
    packages.reserve(status.packages.size());
    for (const auto& package : status.packages)
    {
        packages.push_back(PackageFingerprint(package));
    }
    std::sort(packages.begin(), packages.end());
    for (const auto& package : packages)
    {
        output += package;
        output += '|';
    }
    return output;
}

std::string
MessageFingerprint(
    std::uint32_t stationId,
    const std::vector<SsemStatus>& statuses)
{
    std::string output;
    output += 'm';
    AppendNumber(output, stationId);

    std::vector<std::string> intersections;
    intersections.reserve(statuses.size());
    for (const auto& status : statuses)
    {
        intersections.push_back(IntersectionFingerprint(status));
    }
    std::sort(intersections.begin(), intersections.end());
    for (const auto& intersection : intersections)
    {
        output += intersection;
        output += '|';
    }
    return output;
}

struct Candidate
{
    const SsemRequestRecord* record{nullptr};
    SsemResponseDecision response;
    std::string intersectionKey;
};

struct SelectedCandidate
{
    const SsemRequestRecord* record{nullptr};
    SsemResponseDecision response;
};

bool
CandidateLess(const Candidate& left, const Candidate& right)
{
    if (left.response.priorityRank != right.response.priorityRank)
    {
        return left.response.priorityRank < right.response.priorityRank;
    }

    const auto& leftEta = left.record->command.estimatedArrival;
    const auto& rightEta = right.record->command.estimatedArrival;
    if (leftEta.has_value() != rightEta.has_value())
    {
        return leftEta.has_value();
    }
    if (leftEta && UtcLess(*leftEta, *rightEta))
    {
        return true;
    }
    if (rightEta && UtcLess(*rightEta, *leftEta))
    {
        return false;
    }

    const auto& leftKey = left.record->command.key;
    const auto& rightKey = right.record->command.key;
    if (leftKey.requestId != rightKey.requestId)
    {
        return leftKey.requestId < rightKey.requestId;
    }
    if (leftKey.requesterStationId != rightKey.requesterStationId)
    {
        return leftKey.requesterStationId < rightKey.requesterStationId;
    }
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
    return left.record->command.requestSequence <
           right.record->command.requestSequence;
}

bool
ValidResponseStatus(SsemResponseStatus status) noexcept
{
    const auto value = static_cast<std::uint8_t>(status);
    return value >= 1U && value <= 7U;
}

SsemStatusPackage
BuildPackage(
    const SsemRequestRecord& record,
    const SsemResponseDecision& response)
{
    SsemStatusPackage package;
    package.requester = SsemRequester{
        record.command.key.requesterStationId,
        record.command.key.requestId,
        record.command.requestSequence,
        record.command.role};
    package.inbound = record.command.inbound;
    package.outbound = record.command.outbound;
    package.estimatedArrival = record.command.estimatedArrival;
    package.durationMs = response.durationMs;
    package.status = response.status;
    return package;
}

SsemGenerationDecision
Suppressed(const std::string& reason, std::uint32_t omitted = 0)
{
    SsemGenerationDecision decision;
    decision.action = SsemGenerationDecision::Action::Suppress;
    decision.reason = reason;
    decision.omittedResponses = omitted;
    return decision;
}

} // namespace

SsemController::SsemController(
    SsemRequestRegistry& registry,
    ISsemDecisionPolicy& policy,
    SsemTimingPolicy timing,
    std::uint32_t stationId,
    UtcClock utcClock)
    : m_registry(registry),
      m_policy(policy),
      m_timing(std::move(timing)),
      m_stationId(stationId),
      m_utcClock(std::move(utcClock))
{
}

void
SsemController::SetTrafficSnapshot(const SsemTrafficSnapshot& snapshot)
{
    m_snapshot = snapshot;
}

void
SsemController::Tick(const std::chrono::microseconds& now)
{
    const std::uint64_t nowUs = NowMicroseconds(now);
    m_registry.Tick(now);
    ExpireLocalContent(nowUs);
}

SsemGenerationDecision
SsemController::Poll(const std::chrono::microseconds& now)
{
    return Poll(now, m_snapshot);
}

SsemGenerationDecision
SsemController::Poll(
    const std::chrono::microseconds& now,
    const SsemTrafficSnapshot& snapshot)
{
    const std::uint64_t nowUs = NowMicroseconds(now);
    m_snapshot = snapshot;

    m_registry.Tick(now);
    ExpireLocalContent(nowUs);

    const std::vector<SsemRequestRecord> records = m_registry.Snapshot();
    if (records.empty())
    {
        if (m_hasActiveContent || !m_messageFingerprint.empty())
        {
            m_hasActiveContent = false;
            m_messageFingerprint.clear();
            for (auto& entry : m_intersectionStates)
            {
                entry.second.contentFingerprint.clear();
            }
            m_lastMessage.reset();
        }
        m_contentExpired = false;
        m_expiredFingerprint.clear();
        return Suppressed("empty_ssem");
    }

    const SsemPolicyDecision policyDecision =
        m_policy.Decide(snapshot, records, m_timing);

    std::unordered_map<
        SsemRequestKey,
        const SsemRequestRecord*,
        SsemRequestKeyHash>
        recordByKey;
    recordByKey.reserve(records.size());
    for (const auto& record : records)
    {
        recordByKey.emplace(record.command.key, &record);
    }

    std::vector<Candidate> candidates;
    candidates.reserve(policyDecision.responses.size());
    std::unordered_set<SsemRequestKey, SsemRequestKeyHash> seenKeys;
    for (const auto& response : policyDecision.responses)
    {
        const auto found = recordByKey.find(response.key);
        if (found == recordByKey.end() ||
            !ValidResponseStatus(response.status) ||
            !seenKeys.insert(response.key).second)
        {
            continue;
        }

        Candidate candidate;
        candidate.record = found->second;
        candidate.response = response;
        candidate.intersectionKey = IntersectionKeyString(
            response.key.region,
            response.key.intersectionId);
        candidates.push_back(candidate);
        m_registry.ApplyStatus(response.key, response.status);
    }

    if (candidates.empty())
    {
        return Suppressed("decision_empty");
    }

    std::sort(candidates.begin(), candidates.end(), CandidateLess);

    const std::uint8_t maximumResponses =
        EffectiveLimit(m_timing.maximumResponsesPerIntersection);
    const std::uint8_t maximumIntersections =
        EffectiveLimit(m_timing.maximumIntersections);

    std::map<std::string, std::vector<SelectedCandidate>> grouped;
    std::map<std::string, std::size_t> selectedPerIntersection;
    std::uint32_t selectedTotal = 0;

    for (const auto& candidate : candidates)
    {
        auto countIt = selectedPerIntersection.find(candidate.intersectionKey);
        if (countIt == selectedPerIntersection.end())
        {
            if (grouped.size() >= maximumIntersections)
            {
                continue;
            }
            selectedPerIntersection.emplace(candidate.intersectionKey, 0U);
            countIt = selectedPerIntersection.find(candidate.intersectionKey);
        }

        if (countIt->second >= maximumResponses)
        {
            continue;
        }

        ++countIt->second;
        ++selectedTotal;
        grouped[candidate.intersectionKey].push_back(
            SelectedCandidate{candidate.record, candidate.response});
    }

    const std::uint32_t omitted = static_cast<std::uint32_t>(
        candidates.size() - selectedTotal);

    std::vector<SsemStatus> statuses;
    statuses.reserve(grouped.size());
    for (const auto& [key, selected] : grouped)
    {
        if (selected.empty())
        {
            continue;
        }

        SsemStatus status;
        const auto& firstKey = selected.front().record->command.key;
        status.intersection = SsemIntersectionReference{
            firstKey.region,
            firstKey.intersectionId};
        status.packages.reserve(selected.size());
        for (const auto& entry : selected)
        {
            status.packages.push_back(
                BuildPackage(*entry.record, entry.response));
        }
        statuses.push_back(std::move(status));
    }

    std::sort(
        statuses.begin(),
        statuses.end(),
        [](const SsemStatus& left, const SsemStatus& right) {
            return IntersectionLess(
                left.intersection,
                right.intersection);
        });

    if (statuses.empty())
    {
        return Suppressed("empty_ssem", omitted);
    }

    std::vector<std::string> intersectionFingerprints;
    intersectionFingerprints.reserve(statuses.size());
    for (const auto& status : statuses)
    {
        intersectionFingerprints.push_back(IntersectionFingerprint(status));
    }
    const std::string fingerprint =
        MessageFingerprint(m_stationId, statuses);

    if (m_contentExpired && fingerprint == m_expiredFingerprint)
    {
        return Suppressed("content_expired", omitted);
    }
    if (m_contentExpired)
    {
        m_contentExpired = false;
        m_expiredFingerprint.clear();
    }

    const bool contentChanged =
        !m_hasActiveContent || m_messageFingerprint != fingerprint;

    if (contentChanged)
    {
        std::uint64_t latestChangeUs = 0;
        bool hasRecord = false;
        for (const auto& entry : candidates)
        {
            if (!hasRecord ||
                entry.record->lastChangedAtSimUs > latestChangeUs)
            {
                latestChangeUs = entry.record->lastChangedAtSimUs;
                hasRecord = true;
            }
        }

        const std::uint64_t delayUs =
            ToMicroseconds(m_timing.initialResponseDelay);
        const std::uint64_t readyUs =
            latestChangeUs > std::numeric_limits<std::uint64_t>::max() -
                    delayUs
            ? std::numeric_limits<std::uint64_t>::max()
            : latestChangeUs + delayUs;
        if (nowUs < readyUs)
        {
            return Suppressed("initial_delay_pending", omitted);
        }
    }
    else
    {
        const std::uint64_t repeatUs =
            ToMicroseconds(m_timing.repeatInterval);
        if (repeatUs == 0U || nowUs < m_lastEmissionAtSimUs ||
            nowUs - m_lastEmissionAtSimUs < repeatUs)
        {
            return Suppressed("repeat_not_due", omitted);
        }
    }

    std::vector<std::uint8_t> tentativeStatusSequences;
    tentativeStatusSequences.reserve(statuses.size());
    for (std::size_t index = 0; index < statuses.size(); ++index)
    {
        const std::string& intersectionFp =
            intersectionFingerprints[index];
        const auto found = m_intersectionStates.find(
            IntersectionKeyString(
                statuses[index].intersection.region,
                statuses[index].intersection.id));
        if (found == m_intersectionStates.end() ||
            !found->second.initialized)
        {
            tentativeStatusSequences.push_back(0U);
        }
        else if (found->second.contentFingerprint == intersectionFp)
        {
            tentativeStatusSequences.push_back(found->second.sequence);
        }
        else
        {
            tentativeStatusSequences.push_back(
                NextSequence(found->second.sequence));
        }
    }

    std::uint8_t tentativeMessageSequence = 0;
    if (!m_hasMessageSequence)
    {
        tentativeMessageSequence = 0;
    }
    else if (contentChanged)
    {
        tentativeMessageSequence = NextSequence(m_messageSequence);
    }
    else
    {
        tentativeMessageSequence = m_messageSequence;
    }

    SsemMessage message;
    message.stationId = m_stationId;
    message.timestamp = ResolveTimestamp(now, records);
    message.sequenceNumber = tentativeMessageSequence;
    for (std::size_t index = 0; index < statuses.size(); ++index)
    {
        statuses[index].sequenceNumber = tentativeStatusSequences[index];
    }
    message.statuses = statuses;

    if (!IsValidSsemMessage(message))
    {
        return Suppressed("invalid_ssem_message", omitted);
    }

    for (std::size_t index = 0; index < statuses.size(); ++index)
    {
        auto& state = m_intersectionStates[IntersectionKeyString(
            statuses[index].intersection.region,
            statuses[index].intersection.id)];
        const std::string& intersectionFp =
            intersectionFingerprints[index];
        if (!state.initialized)
        {
            state.initialized = true;
            state.sequence = tentativeStatusSequences[index];
        }
        else if (state.contentFingerprint != intersectionFp)
        {
            state.sequence = tentativeStatusSequences[index];
        }
        state.contentFingerprint = intersectionFp;
    }

    m_messageSequence = tentativeMessageSequence;
    m_hasMessageSequence = true;
    m_hasActiveContent = true;
    m_contentExpired = false;
    m_expiredFingerprint.clear();
    m_messageFingerprint = fingerprint;
    m_lastEmissionAtSimUs = nowUs;
    if (contentChanged)
    {
        m_lastContentChangeAtSimUs = nowUs;
    }
    m_lastMessage = message;

    SsemGenerationDecision decision;
    decision.action = SsemGenerationDecision::Action::Send;
    decision.message = std::move(message);
    decision.omittedResponses = omitted;
    if (omitted > 0U)
    {
        decision.reason = "response_limit_applied";
    }
    else if (contentChanged)
    {
        decision.reason = "content_changed";
    }
    else
    {
        decision.reason = "repeat";
    }
    return decision;
}

void
SsemController::ExpireLocalContent(std::uint64_t nowUs)
{
    if (!m_hasActiveContent)
    {
        return;
    }

    const std::uint64_t ttlUs = ToMicroseconds(m_timing.contentTtl);
    if (ttlUs == 0U || nowUs < m_lastContentChangeAtSimUs ||
        nowUs - m_lastContentChangeAtSimUs < ttlUs)
    {
        return;
    }

    m_hasActiveContent = false;
    m_contentExpired = true;
    m_expiredFingerprint = m_messageFingerprint;
    m_messageFingerprint.clear();
    for (auto& entry : m_intersectionStates)
    {
        entry.second.contentFingerprint.clear();
    }
    m_lastMessage.reset();
}

SsemUtcTime
SsemController::ResolveTimestamp(
    const std::chrono::microseconds& now,
    const std::vector<SsemRequestRecord>& records) const
{
    if (m_utcClock)
    {
        return m_utcClock(now);
    }

    std::optional<SsemUtcTime> latest;
    for (const auto& record : records)
    {
        const SsemUtcTime candidate = record.command.requestTimestamp;
        if (!IsValidSsemUtc(candidate))
        {
            continue;
        }
        if (!latest || UtcLess(*latest, candidate))
        {
            latest = candidate;
        }
    }
    return latest.value_or(SsemUtcTime{0, 0});
}

} // namespace ns3
