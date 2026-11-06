#include "vanetza_integration/context/its_time/its_start_time_parser.h"

#include <cstddef>
#include <exception>
#include <string>

namespace
{

bool
HasStrictDateTimeFormat(const std::string& value)
{
    if (value.size() != 19)
    {
        return false;
    }

    constexpr std::size_t separators[] = {
        4, 7, 10, 13, 16
    };

    for (std::size_t i = 0; i < value.size(); ++i)
    {
        bool isSeparator = false;

        for (const auto separator : separators)
        {
            if (i == separator)
            {
                isSeparator = true;
                break;
            }
        }

        if (isSeparator)
        {
            const char expected =
                (i == 10) ? ' ' : (i == 13 || i == 16) ? ':' : '-';

            if (value[i] != expected &&
                !(i == 10 && value[i] == 'T'))
            {
                return false;
            }
        }
        else if (value[i] < '0' || value[i] > '9')
        {
            return false;
        }
    }

    const auto parseTwoDigits =
        [&value](std::size_t position) -> int
        {
            return (value[position] - '0') * 10
                + (value[position + 1] - '0');
        };

    const int hour = parseTwoDigits(11);
    const int minute = parseTwoDigits(14);
    const int second = parseTwoDigits(17);

    if (hour > 23 || minute > 59 || second > 59)
    {
        return false;
    }

    return true;
}

} // namespace

bool
ItsStartTimeParser::ParseUtc(
    const std::string& input,
    vanetza::Clock::time_point& output,
    std::string& error)
{
    if (!HasStrictDateTimeFormat(input))
    {
        error = "ITS start time must use YYYY-MM-DDTHH:MM:SS "
                "or YYYY-MM-DD HH:MM:SS";
        return false;
    }

    std::string normalized = input;
    if (normalized[10] == 'T')
    {
        normalized[10] = ' ';
    }

    try
    {
        const auto parsed = vanetza::Clock::at(normalized);

        if (parsed.time_since_epoch().count() < 0)
        {
            error = "ITS start time cannot precede the ITS epoch";
            return false;
        }

        output = parsed;
        error.clear();
        return true;
    }
    catch (const std::exception&)
    {
        error = "Invalid ITS start time: " + input;
        return false;
    }
    catch (...)
    {
        error = "Unable to parse ITS start time: " + input;
        return false;
    }
}
