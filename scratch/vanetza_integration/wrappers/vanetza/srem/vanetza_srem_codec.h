#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "vanetza_integration/srem/types/srem_message.h"

namespace ns3
{

struct SremCodecResult
{
    bool success{false};
    std::vector<std::uint8_t> bytes;
    std::optional<SremMessage> message;
    std::string error;
};

class VanetzaSremCodec
{
public:
    static SremCodecResult Encode(const SremMessage& message);
    static SremCodecResult Decode(const std::vector<std::uint8_t>& bytes);
};

} // namespace ns3
