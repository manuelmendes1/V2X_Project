#include "vanetza_integration/vam/poti/vam_poti_temporal_transform.h"

#include "vanetza_integration/context/its_time/its_time_converter.h"
#include "vanetza_integration/vam/poti/vam_poti_validation.h"

#include <chrono>
#include <cstdint>
#include <limits>

bool VamPotiTemporalTransform::ComputeGenerationDeltaTime(
    std::int64_t positionTimestampItsUs,
    std::uint16_t& outputGenerationDeltaTime,
    std::string& error)
{
    error.clear();

    if (positionTimestampItsUs < 0)
    {
        error = "Position timestamp must be non-negative";
        return false;
    }

    ItsTimestamp resolved{};
    if (!ItsTimeConverter::Resolve(
            vanetza::Clock::time_point{},
            positionTimestampItsUs,
            resolved,
            error))
    {
        return false;
    }

    outputGenerationDeltaTime = resolved.generationDeltaTime;
    return true;
}

bool VamPotiTemporalTransform::BuildReference(
    std::int64_t itsStartClockUs,
    const VamPotiSample& sample,
    VamPotiTimeReference& output,
    std::string& error)
{
    error.clear();

    const auto reject = [&error](const char* reason) {
        error = reason;
        return false;
    };

    if (itsStartClockUs < 0)
    {
        return reject("ITS start clock must be non-negative");
    }

    if (!VamPotiValidation::Validate(sample, error))
    {
        return false;
    }

    const std::uint64_t ageUs =
        *sample.generationTimeSimulationUs -
        *sample.positionTimeSimulationUs;

    // TS 103 300-3 V2.3.1: strictly less than 32,767 ms.
    constexpr std::uint64_t maxPositionAgeUs = 32767000;

    if (ageUs >= maxPositionAgeUs)
    {
        return reject("position age must be strictly below 32767 ms");
    }

    const auto maxClock =
        std::numeric_limits<std::int64_t>::max();

    if (*sample.positionTimeSimulationUs >
            static_cast<std::uint64_t>(maxClock) ||
        *sample.generationTimeSimulationUs >
            static_cast<std::uint64_t>(maxClock))
    {
        return reject("ITS timestamp addition exceeds int64 range");
    }

    const auto epoch = vanetza::Clock::time_point{
        std::chrono::microseconds(itsStartClockUs)};
    ItsTimestamp position{};
    ItsTimestamp generation{};
    if (!ItsTimeConverter::Resolve(
            epoch,
            static_cast<std::int64_t>(*sample.positionTimeSimulationUs),
            position,
            error) ||
        !ItsTimeConverter::Resolve(
            epoch,
            static_cast<std::int64_t>(*sample.generationTimeSimulationUs),
            generation,
            error))
    {
        return false;
    }

    VamPotiTimeReference candidate;
    candidate.positionTimestampItsUs = position.microsecondsIts;
    candidate.generationTimestampItsUs = generation.microsecondsIts;
    candidate.positionAgeUs = static_cast<std::int64_t>(ageUs);

    // Commit output only after every validation has succeeded.
    output = candidate;
    return true;
}
