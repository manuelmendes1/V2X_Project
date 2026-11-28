#include "vanetza_integration/context/its_time/its_time_converter.h"
#include "vanetza_integration/context/its_time/its_freshness_policy.h"

#include <chrono>
#include <cstdint>
#include <iostream>
#include <limits>
#include <string>

namespace
{
bool Check(bool condition, const char* name)
{
    std::cout << (condition ? "PASS " : "FAIL ") << name << '\n';
    return condition;
}

vanetza::Clock::time_point EpochMs(std::int64_t milliseconds)
{
    return vanetza::Clock::time_point{
        std::chrono::milliseconds(milliseconds)};
}
}

int main()
{
    bool ok = true;
    ItsTimestamp timestamp{};
    std::string error;

    ok &= Check(ItsTimeConverter::Resolve(EpochMs(12345), 6789, timestamp, error) &&
                timestamp.microsecondsIts == 12351789 &&
                timestamp.millisecondsIts == 12351 &&
                timestamp.generationDeltaTime == 12351,
                "offset_epoch_and_floor_milliseconds");

    ok &= Check(ItsTimeConverter::Resolve(EpochMs(65535), 2000, timestamp, error) &&
                timestamp.millisecondsIts == 65537 &&
                timestamp.generationDeltaTime == 1,
                "gdt_wrap");

    ok &= Check(!ItsTimeConverter::Resolve(EpochMs(0), -1, timestamp, error),
                "negative_elapsed_rejected");

    constexpr std::int64_t maxTimestampMs = 4398046511103LL;
    ok &= Check(ItsTimeConverter::Resolve(EpochMs(maxTimestampMs), 0, timestamp, error),
                "max_timestamp_accepted");
    ok &= Check(!ItsTimeConverter::Resolve(EpochMs(maxTimestampMs), 1000, timestamp, error),
                "timestamp_range_overflow_rejected");
    ok &= Check(!ItsTimeConverter::Resolve(
                    vanetza::Clock::time_point{std::chrono::microseconds(
                        std::numeric_limits<std::int64_t>::max())},
                    std::numeric_limits<std::int64_t>::max(), timestamp, error),
                "int64_overflow_rejected");

    ok &= Check(ItsTimeConverter::ValidateAbsoluteFreshness(
                    1000, 2000, kCamFreshnessPolicy, error),
                "absolute_fresh_boundary_accept");
    ok &= Check(!ItsTimeConverter::ValidateAbsoluteFreshness(
                    -1, 2000, kCamFreshnessPolicy, error),
                "absolute_missing_rejected");
    ok &= Check(!ItsTimeConverter::ValidateAbsoluteFreshness(
                    999, 2000, kCamFreshnessPolicy, error),
                "absolute_stale_rejected");
    ok &= Check(!ItsTimeConverter::ValidateAbsoluteFreshness(
                    3001, 2000, kCamFreshnessPolicy, error),
                "absolute_future_rejected");

    ok &= Check(ItsTimeConverter::ValidateCamFreshness(
                    65535, 2, kCamFreshnessPolicy, error),
                "cam_wrap_accept");
    ok &= Check(!ItsTimeConverter::ValidateCamFreshness(
                    64537, 2, kCamFreshnessPolicy, error),
                "cam_stale_rejected");
    ok &= Check(!ItsTimeConverter::ValidateCamFreshness(
                    1002, 65535, kCamFreshnessPolicy, error),
                "cam_future_rejected");

    ItsUtcTimeReference utc{};
    const vanetza::Clock::time_point utcEpoch =
        vanetza::Clock::at("2007-01-01 00:00:00");
    ok &= ItsStartTimeParser::ConvertToUtc(utcEpoch, utc, error);
    ok &= Check(ItsTimeConverter::ValidateUtcFreshness(
                    utc, utcEpoch.time_since_epoch().count() / 1000,
                    kSpatemFreshnessPolicy, error),
                "utc_freshness_accept");
    auto staleUtc = utc;
    staleUtc.dSecond = staleUtc.dSecond > 1001
        ? staleUtc.dSecond - 1001 : 0;
    if (staleUtc.dSecond == 0 && utc.dSecond <= 1001)
    {
        staleUtc.minuteOfYear = (staleUtc.minuteOfYear + 527039) % 527040;
        staleUtc.dSecond = 60000 - (1001 - utc.dSecond);
    }
    ok &= Check(!ItsTimeConverter::ValidateUtcFreshness(
                    staleUtc, utcEpoch.time_since_epoch().count() / 1000,
                    kSpatemFreshnessPolicy, error),
                "utc_freshness_stale_rejected");

    vanetza::Clock::time_point newYear{};
    ok &= ItsStartTimeParser::ParseUtc("2027-01-01T00:00:00", newYear, error);
    ItsUtcTimeReference previousNonLeapYear{
        525599, 59500, 0, 2026};
    ok &= Check(ItsTimeConverter::ValidateUtcFreshness(
                    previousNonLeapYear,
                    newYear.time_since_epoch().count() / 1000,
                    kSpatemFreshnessPolicy, error),
                "utc_non_leap_year_wrap_accept");

    vanetza::Clock::time_point afterLeap{};
    ok &= ItsStartTimeParser::ParseUtc("2017-01-01T00:00:01", afterLeap, error);
    ItsUtcTimeReference leapSecondStart{
        527039, 60000, 0, 2016};
    ok &= Check(!ItsTimeConverter::ValidateUtcFreshness(
                    leapSecondStart,
                    afterLeap.time_since_epoch().count() / 1000,
                    kSpatemFreshnessPolicy, error),
                "utc_leap_second_stale_rejected");
    ItsUtcTimeReference leapSecondHalf{
        527039, 60500, 0, 2016};
    vanetza::Clock::time_point afterLeapBoundary{};
    ok &= ItsStartTimeParser::ParseUtc(
        "2017-01-01T00:00:00", afterLeapBoundary, error);
    ok &= Check(ItsTimeConverter::ValidateUtcFreshness(
                    leapSecondHalf,
                    afterLeapBoundary.time_since_epoch().count() / 1000,
                    kSpatemFreshnessPolicy, error),
                "utc_leap_second_fresh_accept");

    ItsFreshnessPolicy ambiguous{40000, 40000};
    ok &= Check(!ItsTimeConverter::ValidateCamFreshness(
                    1, 2, ambiguous, error),
                "cam_ambiguous_window_rejected");

    std::cout << (ok ? "ITS_TIME_CONVERTER=PASS\n" : "ITS_TIME_CONVERTER=FAIL\n");
    return ok ? 0 : 1;
}
