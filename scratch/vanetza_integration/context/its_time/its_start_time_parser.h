#pragma once

#include "vanetza/common/clock.hpp"

#include <string>

class ItsStartTimeParser
{
public:
    static bool ParseUtc(
        const std::string& input,
        vanetza::Clock::time_point& output,
        std::string& error);
};
