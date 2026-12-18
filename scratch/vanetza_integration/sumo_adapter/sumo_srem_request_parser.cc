#include "vanetza_integration/sumo_adapter/sumo_srem_request_parser.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <limits>
#include <string_view>
#include <system_error>

namespace ns3
{
namespace
{

bool ParseUnsigned(std::string_view text, std::uint64_t maximum,
                   std::uint64_t& output)
{
    if (text.empty())
    {
        return false;
    }

    std::uint64_t value = 0;
    const auto result = std::from_chars(
        text.data(), text.data() + text.size(), value);

    if (result.ec != std::errc{} ||
        result.ptr != text.data() + text.size() ||
        value > maximum)
    {
        return false;
    }

    output = value;
    return true;
}

} // namespace

std::unique_ptr<SumoSremRequestDatagram>
SumoSremRequestParser::Parse(const std::string& message)
{
    // prefix + eight fields => eight delimiters, no trailing comma.
    if (std::count(message.begin(), message.end(), ',') != 8)
    {
        return nullptr;
    }

    std::array<std::string_view, 9> fields{};
    std::size_t offset = 0;
    for (std::size_t index = 0; index < 8; ++index)
    {
        const auto comma = message.find(',', offset);
        if (comma == std::string::npos)
        {
            return nullptr;
        }
        fields[index] = std::string_view(message).substr(
            offset, comma - offset);
        offset = comma + 1;
    }
    fields[8] = std::string_view(message).substr(offset);

    if (fields[0] != "SUMO_SREM_REQUEST" ||
        fields[1].empty() ||
        fields[2].empty())
    {
        return nullptr;
    }

    auto result = std::make_unique<SumoSremRequestDatagram>();

    std::uint64_t value = 0;
    if (!ParseUnsigned(
            fields[1],
            std::numeric_limits<std::uint64_t>::max(),
            value))
    {
        return nullptr;
    }
    result->timestampUs = value;

    const std::string tlsId(fields[2]);
    if (tlsId.empty() ||
        std::any_of(tlsId.begin(), tlsId.end(), [](char character)
                    {
                        return character == ',' || character == '\r' ||
                               character == '\n' || character == '\0';
                    }))
    {
        return nullptr;
    }
    result->tlsId = tlsId;

    if (!ParseUnsigned(fields[3], 255U, value))
    {
        return nullptr;
    }
    result->linkIndex = static_cast<std::uint32_t>(value);

    if (!ParseUnsigned(fields[4], 65535U, value) || value == 0)
    {
        return nullptr;
    }
    result->role = static_cast<std::uint16_t>(value);

    if (!ParseUnsigned(fields[5], 3U, value) || value == 0)
    {
        return nullptr;
    }
    result->requestType = static_cast<std::uint8_t>(value);

    if (!fields[6].empty() || !fields[7].empty())
    {
        if (fields[6].empty() || fields[7].empty())
        {
            return nullptr;
        }
        std::uint64_t minute = 0;
        std::uint64_t second = 0;
        if (!ParseUnsigned(fields[6], 527039U, minute) ||
            !ParseUnsigned(fields[7], 59999U, second))
        {
            return nullptr;
        }
        result->etaMinute = static_cast<std::uint32_t>(minute);
        result->etaSecond = static_cast<std::uint16_t>(second);
    }

    if (!fields[8].empty())
    {
        if (!ParseUnsigned(fields[8], 65535U, value))
        {
            return nullptr;
        }
        result->durationMs = static_cast<std::uint16_t>(value);
    }

    return result;
}

} // namespace ns3
