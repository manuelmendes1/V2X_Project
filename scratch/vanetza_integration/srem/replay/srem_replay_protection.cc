#include "vanetza_integration/srem/replay/srem_replay_protection.h"

namespace ns3
{
namespace
{

std::uint64_t
SremSemanticFingerprint(const SremMessage& message)
{
    std::uint64_t fingerprint = 14695981039346656037ULL;
    fingerprint ^= message.requestor.stationId;
    fingerprint *= 1099511628211ULL;
    fingerprint ^= message.requestor.role;
    fingerprint *= 1099511628211ULL;
    if (message.requests)
    {
        for (const auto& request : *message.requests)
        {
            fingerprint ^= request.requestId;
            fingerprint *= 1099511628211ULL;
            fingerprint ^= static_cast<std::uint8_t>(request.requestType);
            fingerprint *= 1099511628211ULL;
            fingerprint ^= request.intersection.id;
            fingerprint *= 1099511628211ULL;
            fingerprint ^= request.inbound.lane;
            fingerprint *= 1099511628211ULL;
            if (request.durationMs)
            {
                fingerprint ^= *request.durationMs;
                fingerprint *= 1099511628211ULL;
            }
        }
    }
    return fingerprint;
}

} // namespace

SremReplayDecision
SremReplayProtection::Process(
    PacketContext& context,
    const SremMessage& message,
    SremReplayContext& replay,
    const std::string& certificateIdHex)
{
    if (!IsValidSremMessage(message) ||
        message.requests->size() != 1)
    {
        return SremReplayDecision::Invalid;
    }

    const auto& request = message.requests->front();
    SremReplayKey key;
    key.certificateIdHex = certificateIdHex;
    key.request.requestorStationId = message.requestor.stationId;
    key.request.region = request.intersection.region;
    key.request.intersectionId = request.intersection.id;
    key.request.requestId = request.requestId;

    const std::uint8_t sequence = *message.sequenceNumber;
    const std::uint64_t fingerprint =
        SremSemanticFingerprint(message);
    auto existing = replay.database.find(key);
    if (existing == replay.database.end())
    {
        replay.database.emplace(
            key,
            SremReplayEntry{true,
                            sequence,
                            context.timestamp,
                            {fingerprint}});
        return SremReplayDecision::Accepted;
    }

    if (existing->second.sequence == sequence)
    {
        if (!existing->second.fingerprints.empty() &&
            existing->second.fingerprints.back() != fingerprint)
        {
            return SremReplayDecision::Conflict;
        }
        return SremReplayDecision::Duplicate;
    }

    const int distance =
        (static_cast<int>(sequence) -
         static_cast<int>(existing->second.sequence) + 128) % 128;
    if (distance <= 0 || distance >= 64)
    {
        return SremReplayDecision::OutOfOrder;
    }

    existing->second.sequence = sequence;
    existing->second.timestampUs = context.timestamp;
    existing->second.fingerprints.clear();
    existing->second.fingerprints.push_back(fingerprint);
    return SremReplayDecision::Accepted;
}

} // namespace ns3
