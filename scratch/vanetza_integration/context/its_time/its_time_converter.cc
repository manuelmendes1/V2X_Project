#include "vanetza_integration/context/its_time/its_time_converter.h"

#include <chrono>
#include <limits>

namespace
{
constexpr std::int64_t kMicrosecondsPerMillisecond = 1000;
constexpr std::int64_t kMaxTimestampItsMs = 4398046511103LL;
constexpr std::int64_t kGenerationDeltaModulus = 65536;
constexpr std::int64_t kCamAmbiguityLimit = 32768;

bool Reject(std::string& error, const char* reason)
{
    error = reason;
    return false;
}

bool ValidTimestamp(std::int64_t value)
{
    return value >= 0 && value <= kMaxTimestampItsMs;
}

std::int64_t WrapDifference(std::int64_t value, std::int64_t modulus)
{
    value %= modulus;
    if (value < 0)
    {
        value += modulus;
    }
    return value;
}
}

bool ItsFreshnessPolicy::Valid() const noexcept
{
    return maximumAgeMs > 0;
}

bool ItsTimeConverter::Resolve(
    const vanetza::Clock::time_point& epoch,
    std::int64_t elapsedUs,
    ItsTimestamp& output,
    std::string& error)
{
    output = {};
    const auto epochUs = epoch.time_since_epoch().count();

    if (epochUs < 0)
    {
        return Reject(error, "ITS epoch precedes the ITS epoch");
    }
    if (elapsedUs < 0)
    {
        return Reject(error, "Elapsed simulation time must be non-negative");
    }
    if (elapsedUs > std::numeric_limits<std::int64_t>::max() - epochUs)
    {
        return Reject(error, "Absolute ITS time overflows int64 microseconds");
    }

    const auto absoluteUs = epochUs + elapsedUs;
    const auto absoluteMs = absoluteUs / kMicrosecondsPerMillisecond;
    if (!ValidTimestamp(absoluteMs))
    {
        return Reject(error, "Absolute ITS time is outside the TimestampIts range");
    }

    output.microsecondsIts = absoluteUs;
    output.millisecondsIts = absoluteMs;
    output.generationDeltaTime =
        static_cast<std::uint16_t>(absoluteMs % kGenerationDeltaModulus);
    error.clear();
    return true;
}

bool ItsTimeConverter::ValidateAbsoluteFreshness(
    std::int64_t messageTimestampItsMs,
    std::int64_t receptionTimestampItsMs,
    const ItsFreshnessPolicy& policy,
    std::string& error)
{
    if (!policy.Valid() || !ValidTimestamp(messageTimestampItsMs) ||
        !ValidTimestamp(receptionTimestampItsMs))
    {
        return Reject(error, "Invalid absolute freshness input or policy");
    }

    const auto ageMs = receptionTimestampItsMs - messageTimestampItsMs;
    if (ageMs > static_cast<std::int64_t>(policy.maximumAgeMs))
    {
        return Reject(error, "Message is stale");
    }
    if (ageMs < -static_cast<std::int64_t>(policy.maximumFutureSkewMs))
    {
        return Reject(error, "Message is in the future");
    }

    error.clear();
    return true;
}

bool ItsTimeConverter::ValidateCamFreshness(
    std::uint16_t generationDeltaTime,
    std::int64_t receptionTimestampItsMs,
    const ItsFreshnessPolicy& policy,
    std::string& error)
{
    if (!policy.Valid() || !ValidTimestamp(receptionTimestampItsMs) ||
        static_cast<std::int64_t>(policy.maximumAgeMs) +
                static_cast<std::int64_t>(policy.maximumFutureSkewMs) >=
            kCamAmbiguityLimit)
    {
        return Reject(error, "Invalid or ambiguous CAM freshness policy");
    }

    const auto receptionDelta =
        static_cast<std::int64_t>(receptionTimestampItsMs % kGenerationDeltaModulus);
    const auto wrapped = WrapDifference(
        static_cast<std::int64_t>(generationDeltaTime) - receptionDelta +
            kCamAmbiguityLimit,
        kGenerationDeltaModulus);
    const auto difference = wrapped - kCamAmbiguityLimit;

    if (difference < -static_cast<std::int64_t>(policy.maximumAgeMs))
    {
        return Reject(error, "CAM message is stale");
    }
    if (difference > static_cast<std::int64_t>(policy.maximumFutureSkewMs))
    {
        return Reject(error, "CAM message is in the future");
    }

    error.clear();
    return true;
}

bool ItsTimeConverter::ValidateUtcFreshness(
    const ItsUtcTimeReference& message,
    std::int64_t receptionTimestampItsMs,
    const ItsFreshnessPolicy& policy,
    std::string& error)
{
    if (!policy.Valid() || !ValidTimestamp(receptionTimestampItsMs))
    {
        return Reject(error, "Invalid UTC freshness input or policy");
    }

    ItsUtcTimeReference reception{};
    if (!ItsStartTimeParser::ConvertToUtc(
            vanetza::Clock::time_point{
                std::chrono::milliseconds(receptionTimestampItsMs)},
            reception,
            error))
    {
        return false;
    }

    if (message.minuteOfYear >= 527040 || message.dSecond > 60999)
    {
        return Reject(error, "SPATEM UTC reference is outside its valid range");
    }

    bool foundCandidate = false;
    std::int64_t closestMessageMs = -1;
    std::int64_t closestDistance = std::numeric_limits<std::int64_t>::max();

    for (std::uint32_t year = reception.year - 1U;
         year <= reception.year + 1U;
         ++year)
    {
        if (year < 2004 || year > 9999)
        {
            continue;
        }

        ItsUtcTimeReference candidate = message;
        candidate.year = static_cast<std::uint16_t>(year);
        vanetza::Clock::time_point candidateIts{};
        if (!ItsStartTimeParser::ConvertToIts(candidate, candidateIts, error))
        {
            continue;
        }

        const auto candidateMs = candidateIts.time_since_epoch().count() / 1000;
        if (!ValidTimestamp(candidateMs))
        {
            continue;
        }

        const auto distance = candidateMs > receptionTimestampItsMs
            ? candidateMs - receptionTimestampItsMs
            : receptionTimestampItsMs - candidateMs;
        if (!foundCandidate || distance < closestDistance)
        {
            foundCandidate = true;
            closestMessageMs = candidateMs;
            closestDistance = distance;
        }
    }

    if (!foundCandidate)
    {
        return Reject(error, "SPATEM UTC reference cannot be resolved to ITS");
    }

    const auto ageMs = receptionTimestampItsMs - closestMessageMs;
    if (ageMs > static_cast<std::int64_t>(policy.maximumAgeMs))
    {
        return Reject(error, "SPATEM message is stale");
    }
    if (ageMs < -static_cast<std::int64_t>(policy.maximumFutureSkewMs))
    {
        return Reject(error, "SPATEM message is in the future");
    }

    error.clear();
    return true;
}
