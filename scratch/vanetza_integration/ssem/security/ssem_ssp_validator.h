#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace ns3
{

struct SsemSspVerdict
{
    bool allowed{false};
    std::string reason;
};

class SsemSspValidator
{
public:
    static SsemSspVerdict Validate(
        const std::vector<std::uint8_t>& ssp);
};

} // namespace ns3
