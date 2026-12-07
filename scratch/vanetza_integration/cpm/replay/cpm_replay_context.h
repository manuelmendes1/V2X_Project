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

struct CpmReplayEntry
{
    std::string key;
    std::int64_t receivedAtUnixMs = 0;
};

// Bounded exact-payload duplicate detection for the initial CPM RX baseline.
// This is not a replacement for the secured replay policy in Etapa 10.10.
struct CpmReplayContext
{
    static constexpr std::size_t kMaximumFingerprints = 1024;
    static constexpr std::int64_t kEntryTtlMs = 5000;

    std::unordered_set<std::string> fingerprints;
    std::deque<CpmReplayEntry> insertionOrder;

    void PruneExpired(std::int64_t nowUnixMs)
    {
        while (!insertionOrder.empty() &&
               insertionOrder.front().receivedAtUnixMs +
                       kEntryTtlMs <=
                   nowUnixMs)
        {
            fingerprints.erase(
                insertionOrder.front().key);
            insertionOrder.pop_front();
        }
    }

    bool AcceptIfNew(
        std::uint32_t stationId,
        const std::vector<std::uint8_t>& payload,
        std::int64_t receivedAtUnixMs)
    {
        if (payload.empty())
        {
            return false;
        }

        PruneExpired(receivedAtUnixMs);

        std::string key(sizeof(stationId), '\0');
        std::memcpy(key.data(), &stationId, sizeof(stationId));
        key.append(
            reinterpret_cast<const char*>(payload.data()),
            payload.size());

        if (fingerprints.find(key) != fingerprints.end())
        {
            return false;
        }

        if (insertionOrder.size() >= kMaximumFingerprints)
        {
            fingerprints.erase(
                insertionOrder.front().key);
            insertionOrder.pop_front();
        }

        fingerprints.insert(key);
        insertionOrder.push_back(
            CpmReplayEntry{
                std::move(key),
                receivedAtUnixMs});
        return true;
    }
};

} // namespace ns3
