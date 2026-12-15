#include "vanetza_integration/srem/consistency/srem_spatem_consistency.h"
#include "vanetza_integration/context/its_time/its_start_time_parser.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <string>
#include <vector>

using ClockTimePoint = vanetza::Clock::time_point;

namespace
{

bool Check(bool condition, const char* label)
{
    std::cout << (condition ? "PASS " : "FAIL ")
              << label << '\n';
    return condition;
}

bool HasWarning(
    const ns3::SremSpatemConsistencyReport& report,
    const std::string& warning)
{
    return std::find(
        report.warnings.begin(),
        report.warnings.end(),
        warning) != report.warnings.end();
}

struct TimeFixture
{
    ClockTimePoint reception;
    std::int64_t receptionMs{0};
};

bool MakeTimeFixture(TimeFixture& fixture)
{
    ItsUtcTimeReference reference{};
    reference.year = 2026;
    reference.minuteOfYear = 10000;
    reference.dSecond = 30000;
    reference.timeMark = 0;

    std::string error;

    if (!ItsStartTimeParser::ConvertToIts(
            reference, fixture.reception, error))
    {
        std::cerr << "TIME_FIXTURE_ERROR=" << error << '\n';
        return false;
    }

    fixture.receptionMs =
        std::chrono::duration_cast<std::chrono::milliseconds>(
            fixture.reception.time_since_epoch())
            .count();

    return fixture.receptionMs >= 0;
}

bool SetTimestamp(
    ::SpatemIntersection& intersection,
    const ClockTimePoint& point)
{
    ItsUtcTimeReference reference{};
    std::string error;

    if (!ItsStartTimeParser::ConvertToUtc(
            point, reference, error))
    {
        std::cerr << "SPATEM_TIMESTAMP_ERROR=" << error << '\n';
        return false;
    }

    intersection.minuteOfYear = reference.minuteOfYear;
    intersection.dSecond = reference.dSecond;
    return true;
}

::SpatemIntersection MakeIntersection(
    std::uint16_t region,
    std::uint16_t intersectionId,
    const ClockTimePoint* timestamp,
    const std::vector<std::uint8_t>& signalGroups)
{
    ::SpatemIntersection intersection{};
    intersection.region = region;
    intersection.intersectionId = intersectionId;

    if (timestamp != nullptr)
    {
        SetTimestamp(intersection, *timestamp);
    }

    for (const auto signalGroup : signalGroups)
    {
        ::SpatemMovement movement{};
        movement.signalGroup = signalGroup;

        ::SpatemMovementEvent event{};
        event.phaseState =
            ::SpatemMovementPhaseState::PROTECTED_MOVEMENT_ALLOWED;

        movement.events.push_back(event);
        intersection.movements.push_back(movement);
    }

    return intersection;
}

::SpatemMessage MakeSpatem(
    const ClockTimePoint* timestamp)
{
    ::SpatemMessage message{};
    message.stationId = 9001;

    // Requested intersection.
    message.intersections.push_back(
        MakeIntersection(1, 42, timestamp, {17, 23}));

    // Same intersection ID in another region: must not match.
    message.intersections.push_back(
        MakeIntersection(2, 42, timestamp, {99}));

    return message;
}

ns3::SremStatusView MakeStatus()
{
    ns3::SremStatusView status{};
    status.region = 1;
    status.intersectionId = 42;
    status.requesterStationId = 4711;
    status.requestId = 7;
    status.requestSequence = 5;
    status.role = 10;
    status.inbound = {2};
    status.outbound = ns3::SremLaneAccess{10};
    status.durationMs = 8000;
    return status;
}

ns3::SremSpatemLaneMapping MakeMapping()
{
    ns3::SremSpatemLaneMapping mapping{};
    mapping.region = 1;
    mapping.intersectionId = 42;

    // Deliberately non-identity mapping.
    mapping.laneToSignalGroup.emplace(2, 17);
    mapping.laneToSignalGroup.emplace(10, 23);

    return mapping;
}

bool TestValidExplicitNonIdentityMapping(
    const TimeFixture& time)
{
    auto status = MakeStatus();
    auto spatem = MakeSpatem(&time.reception);
    auto mapping = MakeMapping();

    const auto report = ns3::SremSpatemConsistency::Evaluate(
        status, spatem, mapping, time.receptionMs);

    return Check(
        report.intersectionKnown &&
        report.timingFresh &&
        report.laneMappingKnown &&
        report.warnings.empty(),
        "VALID_INTERSECTION_FRESHNESS_AND_NON_IDENTITY_MAPPING");
}

bool TestRegionIsPartOfIntersectionIdentity(
    const TimeFixture& time)
{
    auto status = MakeStatus();
    auto spatem = MakeSpatem(&time.reception);

    // Remove the requested region; same ID in region 2 is not sufficient.
    spatem.intersections.erase(spatem.intersections.begin());

    auto mapping = MakeMapping();

    const auto report = ns3::SremSpatemConsistency::Evaluate(
        status, spatem, mapping, time.receptionMs);

    return Check(
        !report.intersectionKnown &&
        HasWarning(report, "spatem_intersection_not_found"),
        "INTERSECTION_REGION_MISMATCH_REJECTED");
}

bool TestAmbiguousIntersection(
    const TimeFixture& time)
{
    auto status = MakeStatus();
    auto spatem = MakeSpatem(&time.reception);

    spatem.intersections.push_back(spatem.intersections.front());

    auto mapping = MakeMapping();

    const auto report = ns3::SremSpatemConsistency::Evaluate(
        status, spatem, mapping, time.receptionMs);

    return Check(
        !report.intersectionKnown &&
        HasWarning(report, "spatem_intersection_ambiguous"),
        "AMBIGUOUS_INTERSECTION_REJECTED");
}

bool TestMissingTimestamp(const TimeFixture& time)
{
    auto status = MakeStatus();
    auto spatem = MakeSpatem(&time.reception);

    spatem.intersections.front().minuteOfYear.reset();
    spatem.intersections.front().dSecond.reset();

    auto mapping = MakeMapping();

    const auto report = ns3::SremSpatemConsistency::Evaluate(
        status, spatem, mapping, time.receptionMs);

    return Check(
        report.intersectionKnown &&
        !report.timingFresh &&
        HasWarning(report, "spatem_timestamp_missing"),
        "MISSING_SPATEM_TIMESTAMP_REPORTED");
}

bool TestStaleTimestamp(const TimeFixture& time)
{
    auto status = MakeStatus();

    const auto staleTime =
        time.reception - std::chrono::milliseconds(2000);

    auto spatem = MakeSpatem(&staleTime);
    auto mapping = MakeMapping();

    const auto report = ns3::SremSpatemConsistency::Evaluate(
        status, spatem, mapping, time.receptionMs);

    return Check(
        report.intersectionKnown &&
        !report.timingFresh &&
        HasWarning(report, "spatem_timing_stale"),
        "STALE_SPATEM_TIMESTAMP_REJECTED");
}

bool TestFutureTimestamp(const TimeFixture& time)
{
    auto status = MakeStatus();

    const auto futureTime =
        time.reception + std::chrono::milliseconds(2000);

    auto spatem = MakeSpatem(&futureTime);
    auto mapping = MakeMapping();

    const auto report = ns3::SremSpatemConsistency::Evaluate(
        status, spatem, mapping, time.receptionMs);

    return Check(
        report.intersectionKnown &&
        !report.timingFresh &&
        HasWarning(report, "spatem_timing_future"),
        "FUTURE_SPATEM_TIMESTAMP_REJECTED");
}

bool TestMappingIntersectionMismatch(const TimeFixture& time)
{
    auto status = MakeStatus();
    auto spatem = MakeSpatem(&time.reception);
    auto mapping = MakeMapping();

    mapping.intersectionId = 43;

    const auto report = ns3::SremSpatemConsistency::Evaluate(
        status, spatem, mapping, time.receptionMs);

    return Check(
        report.intersectionKnown &&
        report.timingFresh &&
        !report.laneMappingKnown &&
        HasWarning(report, "lane_mapping_intersection_mismatch"),
        "TOPOLOGY_MAP_FOR_OTHER_INTERSECTION_REJECTED");
}

bool TestInboundLaneUnknown(const TimeFixture& time)
{
    auto status = MakeStatus();
    auto spatem = MakeSpatem(&time.reception);
    auto mapping = MakeMapping();

    mapping.laneToSignalGroup.erase(2);

    const auto report = ns3::SremSpatemConsistency::Evaluate(
        status, spatem, mapping, time.receptionMs);

    return Check(
        !report.laneMappingKnown &&
        HasWarning(report, "inbound_lane_mapping_unknown"),
        "INBOUND_LANE_WITHOUT_MAPPING_REJECTED");
}

bool TestOutboundLaneUnknown(const TimeFixture& time)
{
    auto status = MakeStatus();
    auto spatem = MakeSpatem(&time.reception);
    auto mapping = MakeMapping();

    mapping.laneToSignalGroup.erase(10);

    const auto report = ns3::SremSpatemConsistency::Evaluate(
        status, spatem, mapping, time.receptionMs);

    return Check(
        !report.laneMappingKnown &&
        HasWarning(report, "outbound_lane_mapping_unknown"),
        "OUTBOUND_LANE_WITHOUT_MAPPING_REJECTED");
}

bool TestSignalGroupMissing(const TimeFixture& time)
{
    auto status = MakeStatus();
    auto spatem = MakeSpatem(&time.reception);
    auto mapping = MakeMapping();

    // Lane 2 exists in the map, but the resolved signal group does not
    // exist in the requested SPATEM intersection.
    mapping.laneToSignalGroup[2] = 99;

    const auto report = ns3::SremSpatemConsistency::Evaluate(
        status, spatem, mapping, time.receptionMs);

    return Check(
        !report.laneMappingKnown &&
        HasWarning(report, "inbound_signal_group_not_in_spatem"),
        "MAPPED_SIGNAL_GROUP_MUST_EXIST_IN_SPATEM");
}

bool TestInboundOnlyRequest(const TimeFixture& time)
{
    auto status = MakeStatus();
    status.outbound.reset();

    auto spatem = MakeSpatem(&time.reception);
    auto mapping = MakeMapping();
    mapping.laneToSignalGroup.erase(10);

    const auto report = ns3::SremSpatemConsistency::Evaluate(
        status, spatem, mapping, time.receptionMs);

    return Check(
        report.intersectionKnown &&
        report.timingFresh &&
        report.laneMappingKnown,
        "INBOUND_ONLY_REQUEST_ACCEPTED_WITH_VALID_MAPPING");
}

} // namespace

int main()
{
    TimeFixture time{};

    if (!MakeTimeFixture(time))
    {
        std::cout << "SREM_SPATEM_CONSISTENCY=FAIL\n";
        return 2;
    }

    bool passed = true;

    passed = TestValidExplicitNonIdentityMapping(time) && passed;
    passed = TestRegionIsPartOfIntersectionIdentity(time) && passed;
    passed = TestAmbiguousIntersection(time) && passed;
    passed = TestMissingTimestamp(time) && passed;
    passed = TestStaleTimestamp(time) && passed;
    passed = TestFutureTimestamp(time) && passed;
    passed = TestMappingIntersectionMismatch(time) && passed;
    passed = TestInboundLaneUnknown(time) && passed;
    passed = TestOutboundLaneUnknown(time) && passed;
    passed = TestSignalGroupMissing(time) && passed;
    passed = TestInboundOnlyRequest(time) && passed;

    std::cout << (passed
        ? "SREM_SPATEM_CONSISTENCY=PASS\n"
        : "SREM_SPATEM_CONSISTENCY=FAIL\n");

    return passed ? 0 : 1;
}
