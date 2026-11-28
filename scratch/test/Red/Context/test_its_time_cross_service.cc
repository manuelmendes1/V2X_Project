#include "vanetza_integration/context/its_time/its_time_converter.h"
#include "vanetza_integration/context/its_time/its_start_time_parser.h"
#include "vanetza_integration/cpm/perception/cpm_temporal_transform.h"
#include "vanetza_integration/vam/poti/vam_poti_temporal_transform.h"
#include "vanetza_integration/sumo_adapter/sumo_traffic_light_timing_mapper.h"

#include <chrono>
#include <cstdint>
#include <iostream>
#include <string>

int main()
{
    const std::string utc = "2026-10-22T10:00:00";
    constexpr std::int64_t elapsedUs = 1234567;
    vanetza::Clock::time_point epoch{};
    std::string error;
    if (!ItsStartTimeParser::ParseUtc(utc, epoch, error))
    {
        std::cerr << error << '\n';
        return 1;
    }

    ItsTimestamp common{};
    if (!ItsTimeConverter::Resolve(epoch, elapsedUs, common, error))
    {
        std::cerr << error << '\n';
        return 1;
    }

    std::int64_t cpmMs = -1;
    if (!CpmTemporalTransform::BuildReferenceTime(
            epoch.time_since_epoch().count(), elapsedUs, cpmMs, error))
    {
        std::cerr << error << '\n';
        return 1;
    }

    std::uint16_t vamGdt = 0;
    if (!VamPotiTemporalTransform::ComputeGenerationDeltaTime(
            common.microsecondsIts, vamGdt, error))
    {
        std::cerr << error << '\n';
        return 1;
    }

    ns3::SumoSpatemTimeReference spatem{};
    if (!ns3::SumoTrafficLightTimingMapper::BuildReference(
            utc, elapsedUs, spatem, error))
    {
        std::cerr << error << '\n';
        return 1;
    }

    ItsUtcTimeReference expectedUtc{};
    if (!ItsStartTimeParser::ConvertToUtc(
            vanetza::Clock::time_point{
                std::chrono::microseconds(common.microsecondsIts)},
            expectedUtc,
            error))
    {
        std::cerr << error << '\n';
        return 1;
    }

    const bool ok = cpmMs == common.millisecondsIts &&
        vamGdt == common.generationDeltaTime &&
        spatem.minuteOfYear == expectedUtc.minuteOfYear &&
        spatem.dSecond == expectedUtc.dSecond &&
        spatem.absoluteItsTimestampUs == common.microsecondsIts;

    std::cout << (ok ? "ITS_TIME_CROSS_SERVICE=PASS\n"
                      : "ITS_TIME_CROSS_SERVICE=FAIL\n");
    return ok ? 0 : 1;
}
