#include "vanetza_integration/srem/security/srem_ssp_validator.h"

namespace ns3
{

SremSspVerdict
SremSspValidator::Validate(
    const std::vector<std::uint8_t>& ssp,
    const SremMessage& message)
{
    if (ssp.size() != 7)
    {
        return {false, "invalid_ssp_length"};
    }
    if (ssp[0] != 3)
    {
        return {false, "invalid_ssp_version"};
    }
    if ((ssp[1] & 0x80U) == 0)
    {
        return {false, "srem_requests_not_authorized"};
    }

    const std::uint16_t role = message.requestor.role;
    bool roleAllowed = false;
    if (role == 1)
    {
        roleAllowed = (ssp[1] & 0x40U) != 0;
    }
    else if (role == 5)
    {
        roleAllowed = (ssp[2] & 0x08U) != 0;
    }
    else if (role == 6)
    {
        roleAllowed = (ssp[2] & 0x20U) != 0;
    }
    else if (role == 7)
    {
        roleAllowed = (ssp[2] & 0x10U) != 0;
    }
    else if (role == 11)
    {
        roleAllowed = (ssp[3] & 0x40U) != 0;
    }
    else
    {
        roleAllowed = true;
    }

    if (!roleAllowed)
    {
        return {false, "requestor_role_not_authorized"};
    }

    if (message.requestor.serviceProvider)
    {
        const auto& provider = *message.requestor.serviceProvider;
        if (provider.countryCode.size() == 2)
        {
            if (provider.countryCode[0] != static_cast<char>(ssp[4]) ||
                provider.countryCode[1] != static_cast<char>(ssp[5]))
            {
                return {false, "service_provider_country_mismatch"};
            }
        }
        if (provider.identifier != 0 &&
            (provider.identifier & 0xFFFFU) !=
                static_cast<std::uint32_t>(
                    (static_cast<std::uint16_t>(ssp[5]) << 8U) |
                    static_cast<std::uint16_t>(ssp[6])))
        {
            return {false, "service_provider_identifier_mismatch"};
        }
    }

    return {true, "authorized"};
}

} // namespace ns3
