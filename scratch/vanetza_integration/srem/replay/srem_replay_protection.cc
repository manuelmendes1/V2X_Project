#include "vanetza_integration/srem/replay/srem_replay_protection.h"

#include <string>
#include <unordered_set>
#include <vector>

namespace ns3
{
namespace
{

void
AppendUnsigned(
    std::string& output,
    std::uint64_t value,
    unsigned width)
{
    // Canonical little-endian representation, independent of host ABI.
    for (unsigned index = 0; index < width; ++index)
    {
        output.push_back(static_cast<char>(
            (value >> (index * 8U)) & 0xFFU));
    }
}

void
AppendString(std::string& output, const std::string& value)
{
    AppendUnsigned(
        output,
        static_cast<std::uint64_t>(value.size()),
        8);

    output.append(value.data(), value.size());
}

template <typename T, typename AppendValue>
void
AppendOptional(
    std::string& output,
    const std::optional<T>& value,
    AppendValue appendValue)
{
    output.push_back(value.has_value() ? '\x01' : '\x00');

    if (value)
    {
        appendValue(output, *value);
    }
}

// This is a canonical semantic representation, stored and compared
// directly. It is not a lossy 64-bit hash.
std::string
SremSemanticFingerprint(
    const SremMessage& message,
    const SremRequestPackage& request)
{
    std::string fingerprint;

    constexpr char domain[] = "SREM-RX-REPLAY";
    fingerprint.append(domain, sizeof(domain) - 1);
    AppendUnsigned(fingerprint, 1, 1); // Representation version.

    // Message generation timestamp.
    AppendUnsigned(fingerprint, message.timestamp.minuteOfYear, 4);
    AppendUnsigned(fingerprint, message.timestamp.dSecond, 2);

    // Requestor identity and semantic metadata.
    AppendUnsigned(fingerprint, message.requestor.stationId, 4);
    AppendUnsigned(fingerprint, message.requestor.role, 2);

    AppendOptional(
        fingerprint,
        message.requestor.vehicleType,
        [](std::string& output, std::uint16_t value) {
            AppendUnsigned(output, value, 2);
        });

    AppendOptional(
        fingerprint,
        message.requestor.serviceProvider,
        [](std::string& output, const SremServiceProvider& provider) {
            AppendString(output, provider.countryCode);
            AppendUnsigned(output, provider.identifier, 2);
        });

    AppendOptional(
        fingerprint,
        message.requestor.name,
        [](std::string& output, const std::string& value) {
            AppendString(output, value);
        });

    AppendOptional(
        fingerprint,
        message.requestor.routeName,
        [](std::string& output, const std::string& value) {
            AppendString(output, value);
        });

    // Individual request package.
    AppendOptional(
        fingerprint,
        request.intersection.region,
        [](std::string& output, std::uint16_t value) {
            AppendUnsigned(output, value, 2);
        });

    AppendUnsigned(fingerprint, request.intersection.id, 2);
    AppendUnsigned(fingerprint, request.requestId, 1);
    AppendUnsigned(
        fingerprint,
        static_cast<std::uint8_t>(request.requestType),
        1);
    AppendUnsigned(fingerprint, request.inbound.lane, 1);

    AppendOptional(
        fingerprint,
        request.outbound,
        [](std::string& output, const SremLaneAccess& lane) {
            AppendUnsigned(output, lane.lane, 1);
        });

    AppendOptional(
        fingerprint,
        request.estimatedArrival,
        [](std::string& output, const SremUtcTime& arrival) {
            AppendUnsigned(output, arrival.minuteOfYear, 4);
            AppendUnsigned(output, arrival.dSecond, 2);
        });

    AppendOptional(
        fingerprint,
        request.durationMs,
        [](std::string& output, std::uint16_t duration) {
            AppendUnsigned(output, duration, 2);
        });

    return fingerprint;
}

struct ReplayCandidate
{
    SremReplayKey key;
    std::string fingerprint;
};

SremReplayKey
MakeReplayKey(
    const SremRequestPackage& request,
    std::uint32_t requestorStationId,
    const std::string& certificateIdHex)
{
    SremReplayKey key;
    key.certificateIdHex = certificateIdHex;
    key.request.requestorStationId = requestorStationId;
    key.request.region = request.intersection.region;
    key.request.intersectionId = request.intersection.id;
    key.request.requestId = request.requestId;
    return key;
}

} // namespace

SremReplayDecision
SremReplayProtection::Process(
    PacketContext& context,
    const SremMessage& message,
    SremReplayContext& replay,
    const std::string& certificateIdHex)
{
    if (!IsValidSremMessage(message))
    {
        return SremReplayDecision::Invalid;
    }

    const std::uint8_t sequence = *message.sequenceNumber;

    // Phase 1: construct all candidates and reject repeated identities
    // inside this message before inspecting or mutating replay state.
    std::vector<ReplayCandidate> candidates;
    candidates.reserve(message.requests->size());

    std::unordered_set<SremReplayKey, SremReplayKeyHash> identities;
    identities.reserve(message.requests->size());

    for (const auto& request : *message.requests)
    {
        ReplayCandidate candidate;
        candidate.key = MakeReplayKey(
            request,
            message.requestor.stationId,
            certificateIdHex);
        candidate.fingerprint =
            SremSemanticFingerprint(message, request);

        if (!identities.emplace(candidate.key).second)
        {
            return SremReplayDecision::Invalid;
        }

        candidates.push_back(std::move(candidate));
    }

    // Phase 2: evaluate every candidate without changing replay state.
    bool hasDuplicate = false;
    bool hasConflict = false;
    bool hasOutOfOrder = false;

    for (const auto& candidate : candidates)
    {
        const auto existing = replay.database.find(candidate.key);

        if (existing == replay.database.end() ||
            !existing->second.hasSequence)
        {
            continue;
        }

        const auto& entry = existing->second;

        if (entry.sequence == sequence)
        {
            if (!entry.fingerprints.empty() &&
                entry.fingerprints.back() != candidate.fingerprint)
            {
                hasConflict = true;
            }
            else
            {
                hasDuplicate = true;
            }

            continue;
        }

        const int distance =
            (static_cast<int>(sequence) -
             static_cast<int>(entry.sequence) + 128) % 128;

        if (distance <= 0 || distance >= 64)
        {
            hasOutOfOrder = true;
        }
    }

    // Deterministic rejection priority. All rejection paths are read-only.
    if (hasConflict)
    {
        return SremReplayDecision::Conflict;
    }

    if (hasOutOfOrder)
    {
        return SremReplayDecision::OutOfOrder;
    }

    if (hasDuplicate)
    {
        return SremReplayDecision::Duplicate;
    }

    // Phase 3: every request is admissible. Commit the complete list.
    for (const auto& candidate : candidates)
    {
        auto existing = replay.database.find(candidate.key);

        if (existing == replay.database.end())
        {
            replay.database.emplace(
                candidate.key,
                SremReplayEntry{
                    true,
                    sequence,
                    context.timestamp,
                    {candidate.fingerprint}});
            continue;
        }

        auto& entry = existing->second;
        entry.hasSequence = true;
        entry.sequence = sequence;
        entry.timestampUs = context.timestamp;
        entry.fingerprints.assign(1, candidate.fingerprint);
    }

    return SremReplayDecision::Accepted;
}

} // namespace ns3
