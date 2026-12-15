#pragma once

#include <cstdint>
#include <unordered_map>
#include <string>
#include <unordered_map>
#include <vector>

#include "vanetza_integration/srem/lifecycle/srem_request_manager.h"

namespace ns3
{

struct SremReplayKey
{
    std::string certificateIdHex;
    SremRequestKey request;
};

struct SremReplayEntry
{
    bool hasSequence{false};
    std::uint8_t sequence{0};
    std::uint64_t timestampUs{0};
    std::vector<std::string> fingerprints;
};

struct SremReplayKeyHash
{
    std::size_t operator()(const SremReplayKey& key) const noexcept
    {
        std::size_t hash =
            std::hash<std::string>{}(key.certificateIdHex);

        hash ^= std::hash<std::uint32_t>{}(
                    key.request.requestorStationId) +
                0x9e3779b9U + (hash << 6U) + (hash >> 2U);

        hash ^= std::hash<bool>{}(
                    key.request.region.has_value()) +
                0x9e3779b9U + (hash << 6U) + (hash >> 2U);

        if (key.request.region)
        {
            hash ^= std::hash<std::uint16_t>{}(
                        *key.request.region) +
                    0x9e3779b9U + (hash << 6U) + (hash >> 2U);
        }

        hash ^= std::hash<std::uint16_t>{}(
                    key.request.intersectionId) +
                0x9e3779b9U + (hash << 6U) + (hash >> 2U);

        hash ^= std::hash<std::uint8_t>{}(
                    key.request.requestId) +
                0x9e3779b9U + (hash << 6U) + (hash >> 2U);

        return hash;
    }
};


inline bool operator==(
    const SremReplayKey& left,
    const SremReplayKey& right) noexcept
{
    return left.certificateIdHex == right.certificateIdHex &&
           left.request == right.request;
}

struct SremReplayContext
{
    std::unordered_map<SremReplayKey, SremReplayEntry, SremReplayKeyHash> database;
};

} // namespace ns3
