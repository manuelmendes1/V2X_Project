#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace ns3
{

struct SsemReplayKey
{
    std::string certificateIdHex;
    std::uint32_t senderStationId{0};
    std::optional<std::uint16_t> region;
    std::uint16_t intersectionId{0};
};

inline bool operator==(
    const SsemReplayKey& left,
    const SsemReplayKey& right) noexcept
{
    return left.certificateIdHex == right.certificateIdHex &&
           left.senderStationId == right.senderStationId &&
           left.region == right.region &&
           left.intersectionId == right.intersectionId;
}

struct SsemReplayKeyHash
{
    std::size_t operator()(const SsemReplayKey& key) const noexcept
    {
        std::size_t hash =
            std::hash<std::string>{}(key.certificateIdHex);

        hash ^= std::hash<std::uint32_t>{}(key.senderStationId) +
                0x9e3779b9U + (hash << 6U) + (hash >> 2U);

        hash ^= std::hash<bool>{}(key.region.has_value()) +
                0x9e3779b9U + (hash << 6U) + (hash >> 2U);

        if (key.region)
        {
            hash ^= std::hash<std::uint16_t>{}(*key.region) +
                    0x9e3779b9U + (hash << 6U) + (hash >> 2U);
        }

        hash ^= std::hash<std::uint16_t>{}(key.intersectionId) +
                0x9e3779b9U + (hash << 6U) + (hash >> 2U);
        return hash;
    }
};

struct SsemMessageReplayKey
{
    std::string certificateIdHex;
    std::uint32_t senderStationId{0};
};

inline bool operator==(
    const SsemMessageReplayKey& left,
    const SsemMessageReplayKey& right) noexcept
{
    return left.certificateIdHex == right.certificateIdHex &&
           left.senderStationId == right.senderStationId;
}

struct SsemMessageReplayKeyHash
{
    std::size_t operator()(
        const SsemMessageReplayKey& key) const noexcept
    {
        std::size_t hash =
            std::hash<std::string>{}(key.certificateIdHex);

        hash ^= std::hash<std::uint32_t>{}(key.senderStationId) +
                0x9e3779b9U + (hash << 6U) + (hash >> 2U);
        return hash;
    }
};

struct SsemReplayEntry
{
    bool hasSequence{false};
    std::uint8_t sequence{0};
    std::vector<std::uint64_t> fingerprints;
};

struct SsemReplayContext
{
    std::unordered_map<SsemMessageReplayKey,
                       SsemReplayEntry,
                       SsemMessageReplayKeyHash> messages;
    std::unordered_map<SsemReplayKey,
                       SsemReplayEntry,
                       SsemReplayKeyHash> intersections;
};

} // namespace ns3
