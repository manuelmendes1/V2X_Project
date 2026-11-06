#include "vanetza_integration/context/its_time/its_start_time_parser.h"

#include <chrono>
#include <cstdint>
#include <iostream>
#include <string>

namespace
{

bool
Check(bool condition, const char* label)
{
    std::cout << (condition ? "PASS " : "FAIL ")
              << label << '\n';
    return condition;
}

bool
CheckParse(
    const std::string& input,
    std::int64_t expectedUs,
    const char* label)
{
    vanetza::Clock::time_point output{};
    std::string error;

    const bool ok =
        ItsStartTimeParser::ParseUtc(input, output, error);

    return Check(
        ok &&
        output.time_since_epoch().count() == expectedUs &&
        error.empty(),
        label);
}

bool
CheckReject(
    const std::string& input,
    const char* label)
{
    constexpr std::int64_t sentinel = 123456789LL;

    vanetza::Clock::time_point output{
        std::chrono::microseconds(sentinel)
    };

    std::string error;

    const bool ok =
        ItsStartTimeParser::ParseUtc(input, output, error);

    return Check(
        !ok &&
        !error.empty() &&
        output.time_since_epoch().count() == sentinel,
        label);
}

} // namespace

int
main()
{
    bool allPassed = true;

    constexpr std::int64_t knownItsStartUs =
        719748000000000LL;

    allPassed &= CheckParse(
        "2004-01-01T00:00:00",
        0,
        "its_epoch_iso_t");

    allPassed &= CheckParse(
        "2004-01-01 00:00:00",
        0,
        "its_epoch_space");

    allPassed &= CheckParse(
        "2026-10-22T10:00:00",
        knownItsStartUs,
        "known_utc_iso_t");

    allPassed &= CheckParse(
        "2026-10-22 10:00:00",
        knownItsStartUs,
        "known_utc_space");

    allPassed &= CheckReject("", "reject_empty");
    allPassed &= CheckReject(
        "2026-10-22T10:00:00Z",
        "reject_utc_suffix");
    allPassed &= CheckReject(
        "2026-10-22T10:00:00+01:00",
        "reject_positive_offset");
    allPassed &= CheckReject(
        "2026-10-22T10:00:00-05:00",
        "reject_negative_offset");
    allPassed &= CheckReject(
        "2026-10-22T10:00:00.123",
        "reject_fractional_seconds");
    allPassed &= CheckReject(
        "2026-02-30T10:00:00",
        "reject_invalid_calendar_date");
    allPassed &= CheckReject(
        "2026-10-22T25:00:00",
        "reject_invalid_hour");
    allPassed &= CheckReject(
        "2026-10-22T10:60:00",
        "reject_invalid_minute");
    allPassed &= CheckReject(
        "2026-10-22T10:00:60",
        "reject_invalid_second");
    allPassed &= CheckReject(
        "2026-10-22T10:00:00junk",
        "reject_trailing_data");
    allPassed &= CheckReject(
        "2003-12-31T23:59:59",
        "reject_before_its_epoch");

    std::cout
        << (allPassed
            ? "ITS_START_TIME_PARSER_CONTRACT=PASS\n"
            : "ITS_START_TIME_PARSER_CONTRACT=FAIL\n");

    return allPassed ? 0 : 1;
}
