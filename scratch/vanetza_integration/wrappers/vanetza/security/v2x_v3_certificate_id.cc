#include "v2x_v3_certificate_id.h"

#include <cstddef>

namespace
{
constexpr char kHexDigits[] = "0123456789abcdef";

int HexValue(char character)
{
    if (character >= '0' && character <= '9')
    {
        return character - '0';
    }
    if (character >= 'a' && character <= 'f')
    {
        return character - 'a' + 10;
    }
    return -1;
}
}

std::string
V2xV3CertificateId::ToHex(
    const vanetza::security::HashedId8& certificateId)
{
    std::string output(certificateId.size() * 2, '0');

    for (std::size_t index = 0; index < certificateId.size(); ++index)
    {
        output[index * 2] = kHexDigits[certificateId[index] >> 4];
        output[index * 2 + 1] = kHexDigits[certificateId[index] & 0x0fU];
    }

    return output;
}

bool
V2xV3CertificateId::FromHex(
    const std::string& value,
    vanetza::security::HashedId8& output)
{
    if (value.size() != output.size() * 2)
    {
        return false;
    }

    vanetza::security::HashedId8 candidate{};
    for (std::size_t index = 0; index < candidate.size(); ++index)
    {
        const int high = HexValue(value[index * 2]);
        const int low = HexValue(value[index * 2 + 1]);
        if (high < 0 || low < 0)
        {
            return false;
        }
        candidate[index] = static_cast<std::uint8_t>((high << 4) | low);
    }

    output = candidate;
    return true;
}
