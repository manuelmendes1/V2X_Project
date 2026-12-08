#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <deque>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

namespace ns3
{

enum class VamReplayDecision
{
    Accepted,
    Duplicate,
    CapacityExceeded,
    InvalidPayload
};

struct VamReplayEntry
{
    std::string key;
    std::uint64_t receivedAtMonotonicUs = 0;
};

// Bounded exact-payload duplicate detection for the initial VAM RX baseline.
// VAM has no sequence number, so the neutral application bytes are the
// authoritative replay key together with the originating station.
struct VamReplayContext
{
    static constexpr std::size_t kMaximumFingerprints = 1024;
    static constexpr std::uint64_t kEntryTtlUs = 5'000'000;

    std::unordered_set<std::string> fingerprints;
    std::deque<VamReplayEntry> insertionOrder;

    void PruneExpired(std::uint64_t nowMonotonicUs)
    {
        while (!insertionOrder.empty())
        {
            const std::uint64_t receivedAtMonotonicUs =
                insertionOrder.front().receivedAtMonotonicUs;

            // A monotonic clock must not move backwards. If a caller supplies
            // an older timestamp, retain entries rather than expiring them.
            if (nowMonotonicUs < receivedAtMonotonicUs ||
                nowMonotonicUs - receivedAtMonotonicUs < kEntryTtlUs)
            {
                break;
            }

            fingerprints.erase(insertionOrder.front().key);
            insertionOrder.pop_front();
        }
    }

    VamReplayDecision AcceptIfNew(
        std::uint32_t stationId,
        const std::vector<std::uint8_t>& payload,
        std::uint64_t receivedAtMonotonicUs)
    {
        if (payload.empty())
        {
            return VamReplayDecision::InvalidPayload;
        }

        PruneExpired(receivedAtMonotonicUs);

        std::string key(sizeof(stationId), '\0');
        std::memcpy(key.data(), &stationId, sizeof(stationId));
        key.append(
            reinterpret_cast<const char*>(payload.data()),
            payload.size());

        if (fingerprints.find(key) != fingerprints.end())
        {
            return VamReplayDecision::Duplicate;
        }

        // Never evict a live fingerprint: doing so would make a replay
        // acceptable before its TTL expires. Saturation is fail-closed.
        if (insertionOrder.size() >= kMaximumFingerprints)
        {
            return VamReplayDecision::CapacityExceeded;
        }

        fingerprints.insert(key);
        insertionOrder.push_back(
            VamReplayEntry{
                std::move(key),
                receivedAtMonotonicUs});
        return VamReplayDecision::Accepted;
    }
};

} // namespace ns3
