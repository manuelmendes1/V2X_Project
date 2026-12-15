#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "vanetza_integration/ssem/types/ssem_message.h"

namespace ns3
{

struct SsemCodecResult
{
    bool success{false};
    std::vector<std::uint8_t> bytes;
    std::optional<SsemMessage> message;
    std::string error;
};

class VanetzaSsemCodec
{
public:
    static SsemCodecResult Encode(const SsemMessage& message);
    static SsemCodecResult Decode(const std::vector<std::uint8_t>& bytes);
};

} // namespace ns3
