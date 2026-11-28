#pragma once

#include <cstdint>
#include <string>

#include "vanetza/common/clock.hpp"
#include "vanetza_integration/context/its_time/its_start_time_parser.h"

struct ItsTimestamp
{
    std::int64_t microsecondsIts = -1;
    std::int64_t millisecondsIts = -1;
    std::uint16_t generationDeltaTime = 0;
};

struct ItsFreshnessPolicy
{
    std::uint32_t maximumAgeMs = 0;
    std::uint32_t maximumFutureSkewMs = 0;
    bool Valid() const noexcept;
};

class ItsTimeConverter final
{
public:
    static bool Resolve(
        const vanetza::Clock::time_point& epoch,
        std::int64_t elapsedUs,
        ItsTimestamp& output,
        std::string& error);

    static bool ValidateAbsoluteFreshness(
        std::int64_t messageTimestampItsMs,
        std::int64_t receptionTimestampItsMs,
        const ItsFreshnessPolicy& policy,
        std::string& error);

    static bool ValidateCamFreshness(
        std::uint16_t generationDeltaTime,
        std::int64_t receptionTimestampItsMs,
        const ItsFreshnessPolicy& policy,
        std::string& error);

    static bool ValidateUtcFreshness(
        const ItsUtcTimeReference& message,
        std::int64_t receptionTimestampItsMs,
        const ItsFreshnessPolicy& policy,
        std::string& error);
};
