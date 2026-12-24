#include "vanetza_integration/ssem/security/ssem_ssp_validator.h"

namespace ns3
{

SsemSspVerdict
SsemSspValidator::Validate(
    const std::vector<std::uint8_t>& ssp)
{
    if (ssp.empty())
    {
        return {false, "missing_ssem_ssp"};
    }
    if (ssp.size() != 1)
    {
        return {false, "invalid_ssem_ssp_length"};
    }
    if (ssp[0] != 0x01U)
    {
        return {false, "invalid_ssem_ssp_version"};
    }

    // TS 103 301 Table 22: one octet, version 1, no further fields.
    return {true, "authorized"};
}

} // namespace ns3
