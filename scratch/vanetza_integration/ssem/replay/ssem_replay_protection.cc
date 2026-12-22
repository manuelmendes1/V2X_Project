#include "vanetza_integration/ssem/replay/ssem_replay_protection.h"

#include <algorithm>
#include <cstdint>
#include <string>
#include <tuple>
#include <unordered_set>
#include <utility>
#include <vector>

namespace ns3
{
namespace
{

using Fingerprint = std::vector<std::uint64_t>;

// Canonical semantic representations, not lossy 64-bit hashes. Each word
// is a tagged/ordered semantic token; optional fields carry explicit
// presence markers.
constexpr std::uint64_t kMessageDomain = 0x5353454D4D534731ULL; // SSEMMSG1
constexpr std::uint64_t kIntersectionDomain = 0x5353454D494E5431ULL; // SSEMINT1
constexpr std::uint64_t kFingerprintVersion = 1ULL;

void
AppendOptional(
    Fingerprint& output,
    bool present,
    std::uint64_t value)
{
    output.push_back(present ? 1ULL : 0ULL);
    if (present)
    {
        output.push_back(value);
    }
}

void
AppendPackage(
    Fingerprint& output,
    const SsemStatusPackage& package)
{
    const bool hasRequester = package.requester.has_value();
    output.push_back(hasRequester ? 1ULL : 0ULL);

    if (hasRequester)
    {
        const auto& requester = *package.requester;
        output.push_back(requester.stationId);
        output.push_back(requester.requestId);
        output.push_back(requester.sequenceNumber);
        AppendOptional(
            output,
            requester.role.has_value(),
            requester.role ? *requester.role : 0ULL);
    }

    output.push_back(package.inbound.lane);
    AppendOptional(
        output,
        package.outbound.has_value(),
        package.outbound ? package.outbound->lane : 0ULL);
    AppendOptional(
        output,
        package.estimatedArrival.has_value(),
        package.estimatedArrival ? package.estimatedArrival->minuteOfYear : 0ULL);
    if (package.estimatedArrival)
    {
        output.push_back(package.estimatedArrival->dSecond);
    }
    AppendOptional(
        output,
        package.durationMs.has_value(),
        package.durationMs ? *package.durationMs : 0ULL);
    output.push_back(
        static_cast<std::uint8_t>(package.status));
}

void
AppendStatusContent(
    Fingerprint& output,
    const SsemStatus& status)
{
    AppendOptional(
        output,
        status.intersection.region.has_value(),
        status.intersection.region
            ? *status.intersection.region
            : 0ULL);
    output.push_back(status.intersection.id);
    output.push_back(status.packages.size());
    for (const auto& package : status.packages)
    {
        AppendPackage(output, package);
    }
}

Fingerprint
BuildIntersectionFingerprint(const SsemStatus& status)
{
    Fingerprint output;
    output.reserve(8U + status.packages.size() * 16U);
    output.push_back(kIntersectionDomain);
    output.push_back(kFingerprintVersion);
    AppendStatusContent(output, status);
    return output;
}

Fingerprint
BuildMessageFingerprint(const SsemMessage& message)
{
    struct StatusTokens
    {
        bool hasRegion{false};
        std::uint16_t region{0};
        std::uint16_t id{0};
        Fingerprint tokens;
    };

    std::vector<StatusTokens> statuses;
    statuses.reserve(message.statuses.size());

    for (const auto& status : message.statuses)
    {
        StatusTokens entry;
        entry.hasRegion = status.intersection.region.has_value();
        entry.region =
            status.intersection.region
                ? *status.intersection.region
                : 0;
        entry.id = status.intersection.id;

        // The message-level fingerprint includes each intersection sequence
        // because it is semantic message content, but excludes the message
        // generation timestamp and the message-level sequence number.
        entry.tokens.push_back(status.sequenceNumber);
        AppendStatusContent(entry.tokens, status);
        statuses.push_back(std::move(entry));
    }

    std::sort(
        statuses.begin(),
        statuses.end(),
        [](const StatusTokens& left, const StatusTokens& right)
        {
            return std::tie(
                       left.hasRegion,
                       left.region,
                       left.id) <
                   std::tie(
                       right.hasRegion,
                       right.region,
                       right.id);
        });

    Fingerprint output;
    output.push_back(kMessageDomain);
    output.push_back(kFingerprintVersion);
    output.push_back(message.stationId);
    output.push_back(statuses.size());
    for (const auto& entry : statuses)
    {
        output.insert(
            output.end(),
            entry.tokens.begin(),
            entry.tokens.end());
    }
    return output;
}

struct IntersectionCandidate
{
    SsemReplayKey key;
    std::uint8_t sequence{0};
    Fingerprint fingerprint;
};

void
EvaluateEntry(
    const SsemReplayEntry& entry,
    std::uint8_t sequence,
    const Fingerprint& fingerprint,
    bool& hasDuplicate,
    bool& hasConflict,
    bool& hasOutOfOrder)
{
    if (!entry.hasSequence)
    {
        return;
    }

    if (entry.sequence == sequence)
    {
        if (!entry.fingerprints.empty() &&
            entry.fingerprints != fingerprint)
        {
            hasConflict = true;
        }
        else
        {
            hasDuplicate = true;
        }
        return;
    }

    const int distance =
        (static_cast<int>(sequence) -
         static_cast<int>(entry.sequence) + 128) %
        128;

    if (distance <= 0 || distance >= 64)
    {
        hasOutOfOrder = true;
    }
}

} // namespace

SsemReplayDecision
SsemReplayProtection::Process(
    const PacketContext& context,
    const SsemMessage& message,
    SsemReplayContext& replay,
    const std::string& certificateIdHex)
{
    if (!IsValidSsemMessage(message))
    {
        return SsemReplayDecision::Invalid;
    }

    const std::string certificate =
        !certificateIdHex.empty()
            ? certificateIdHex
            : (!context.verifiedCertificateIdHex.empty()
                   ? context.verifiedCertificateIdHex
                   : "unknown");

    const std::uint8_t messageSequence = *message.sequenceNumber;

    SsemMessageReplayKey messageKey;
    messageKey.certificateIdHex = certificate;
    messageKey.senderStationId = message.stationId;

    // Phase 1: construct every candidate and reject repeated intersection
    // identities inside the same message before touching replay state.
    std::vector<IntersectionCandidate> candidates;
    candidates.reserve(message.statuses.size());

    std::unordered_set<SsemReplayKey, SsemReplayKeyHash> identities;
    identities.reserve(message.statuses.size());

    for (const auto& status : message.statuses)
    {
        IntersectionCandidate candidate;
        candidate.key.certificateIdHex = certificate;
        candidate.key.senderStationId = message.stationId;
        candidate.key.region = status.intersection.region;
        candidate.key.intersectionId = status.intersection.id;
        candidate.sequence = status.sequenceNumber;
        candidate.fingerprint =
            BuildIntersectionFingerprint(status);

        if (!identities.emplace(candidate.key).second)
        {
            return SsemReplayDecision::Invalid;
        }

        candidates.push_back(std::move(candidate));
    }

    const Fingerprint messageFingerprint =
        BuildMessageFingerprint(message);

    // Phase 2: evaluate every candidate read-only.
    bool hasDuplicate = false;
    bool hasConflict = false;
    bool hasOutOfOrder = false;

    const auto existingMessage =
        replay.messages.find(messageKey);
    if (existingMessage != replay.messages.end())
    {
        EvaluateEntry(
            existingMessage->second,
            messageSequence,
            messageFingerprint,
            hasDuplicate,
            hasConflict,
            hasOutOfOrder);
    }

    for (const auto& candidate : candidates)
    {
        const auto existing =
            replay.intersections.find(candidate.key);
        if (existing == replay.intersections.end())
        {
            continue;
        }

        EvaluateEntry(
            existing->second,
            candidate.sequence,
            candidate.fingerprint,
            hasDuplicate,
            hasConflict,
            hasOutOfOrder);
    }

    // Deterministic rejection priority. Every rejection path is read-only.
    if (hasConflict)
    {
        return SsemReplayDecision::Conflict;
    }
    if (hasOutOfOrder)
    {
        return SsemReplayDecision::OutOfOrder;
    }
    if (hasDuplicate)
    {
        return SsemReplayDecision::Duplicate;
    }

    // Phase 3: every candidate is admissible. Commit atomically.
    auto& messageEntry = replay.messages[messageKey];
    messageEntry.hasSequence = true;
    messageEntry.sequence = messageSequence;
    messageEntry.fingerprints = messageFingerprint;

    for (auto& candidate : candidates)
    {
        auto& entry = replay.intersections[candidate.key];
        entry.hasSequence = true;
        entry.sequence = candidate.sequence;
        entry.fingerprints = std::move(candidate.fingerprint);
    }

    return SsemReplayDecision::Accepted;
}

} // namespace ns3
