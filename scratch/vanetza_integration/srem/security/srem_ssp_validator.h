#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "vanetza_integration/srem/types/srem_message.h"

namespace ns3
{

struct SremSspVerdict
{
    bool allowed{false};
    std::string reason;
};

class SremSspValidator
{
public:
    static SremSspVerdict Validate(
        const std::vector<std::uint8_t>& ssp,
        const SremMessage& message);
};

} // namespace ns3
