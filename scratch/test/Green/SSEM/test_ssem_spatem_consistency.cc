#include "vanetza_integration/ssem/consistency/ssem_spatem_consistency.h"
#include "vanetza_integration/context/its_time/its_start_time_parser.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <optional>
#include <string>
#include <vector>

using ClockTimePoint = vanetza::Clock::time_point;

namespace
{

unsigned passed = 0;
unsigned failed = 0;

void Check(const char* name, bool condition)
{
    std::cout << (condition ? "PASS " : "FAIL ")
              << name << '\n';

    if (condition)
    {
        ++passed;
    }
    else
    {
        ++failed;
    }
}

bool HasWarning(
    const ns3::SsemConsistencyReport& report,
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

ns3::SsemUtcTime MakeUtc(const ClockTimePoint& point)
{
    ItsUtcTimeReference reference{};
    std::string error;

    if (!ItsStartTimeParser::ConvertToUtc(
            point, reference, error))
    {
        std::cerr << "SSEM_TIMESTAMP_ERROR=" << error << '\n';
        return {};
    }

    return ns3::SsemUtcTime{
        reference.minuteOfYear,
        reference.dSecond};
}

ns3::SremMessage MakeRequest()
{
    ns3::SremMessage request{};
    request.timestamp = {10000, 30000};
    request.sequenceNumber = 5;
    request.requestor.stationId = 4711;
    request.requestor.role = 10;

    ns3::SremRequestPackage package{};
    package.intersection.region = 1;
    package.intersection.id = 42;
    package.requestId = 7;
    package.requestType = ns3::SremRequestType::PriorityRequest;
    package.inbound.lane = 2;
    package.outbound = ns3::SremLaneAccess{10};
    package.durationMs = 8000;

    request.requests = std::vector<ns3::SremRequestPackage>{package};
    return request;
}

ns3::SsemMessage MakeResponse(
    const ns3::SremMessage& request,
    const ns3::SremRequestPackage& requestPackage,
    const ClockTimePoint& timestamp,
    ns3::SsemResponseStatus status = ns3::SsemResponseStatus::Granted)
{
    ns3::SsemMessage response{};
    response.stationId = 9002;
    response.timestamp = MakeUtc(timestamp);
    response.sequenceNumber = 1;

    ns3::SsemRequester requester{};
    requester.stationId = request.requestor.stationId;
    requester.requestId = requestPackage.requestId;
    requester.sequenceNumber =
        static_cast<std::uint8_t>(*request.sequenceNumber);
    requester.role = request.requestor.role;

    ns3::SsemStatusPackage package{};
    package.requester = requester;
    package.inbound.lane = requestPackage.inbound.lane;
    if (requestPackage.outbound)
    {
        package.outbound =
            ns3::SsemLaneAccess{requestPackage.outbound->lane};
    }
    package.durationMs = 5000;
    package.status = status;

    ns3::SsemStatus ssemStatus{};
    ssemStatus.sequenceNumber = 1;
    ssemStatus.intersection.region =
        requestPackage.intersection.region;
    ssemStatus.intersection.id = requestPackage.intersection.id;
    ssemStatus.packages.push_back(package);
    response.statuses.push_back(ssemStatus);
    return response;
}

::SpatemIntersection MakeIntersection(
    std::uint16_t region,
    std::uint16_t intersectionId,
    std::uint8_t revision,
    const ClockTimePoint* timestamp,
    const std::vector<std::uint8_t>& signalGroups,
    ::SpatemMovementPhaseState phaseState =
        ::SpatemMovementPhaseState::PROTECTED_MOVEMENT_ALLOWED)
{
    ::SpatemIntersection intersection{};
    intersection.region = region;
    intersection.intersectionId = intersectionId;
    intersection.revision = revision;

    if (timestamp != nullptr)
    {
        const auto utc = MakeUtc(*timestamp);
        intersection.minuteOfYear = utc.minuteOfYear;
        intersection.dSecond = utc.dSecond;
    }

    for (const auto signalGroup : signalGroups)
    {
        ::SpatemMovement movement{};
        movement.signalGroup = signalGroup;

        ::SpatemMovementEvent event{};
        event.phaseState = phaseState;
        movement.events.push_back(event);
        intersection.movements.push_back(movement);
    }

    return intersection;
}

::SpatemMessage MakeSpatem(
    const ClockTimePoint* timestamp,
    std::uint8_t revision = 7,
    const std::vector<std::uint8_t>& signalGroups = {17, 23},
    ::SpatemMovementPhaseState phaseState =
        ::SpatemMovementPhaseState::PROTECTED_MOVEMENT_ALLOWED)
{
    ::SpatemMessage message{};
    message.stationId = 9001;

    message.intersections.push_back(
        MakeIntersection(
            1, 42, revision, timestamp, signalGroups, phaseState));

    // Same intersection ID in another region: must not match.
    message.intersections.push_back(
        MakeIntersection(2, 42, revision, timestamp, {99}));

    return message;
}

ns3::SsemMapProfile MakeMap()
{
    ns3::SsemMapProfile map{};
    map.region = 1;
    map.intersectionId = 42;
    map.revision = 7;

    // Deliberately non-identity topology: lane -> signal group.
    map.laneToSignalGroup.emplace(2, 17);
    map.laneToSignalGroup.emplace(10, 23);
    return map;
}

ns3::SsemConsistencyReport Evaluate(
    const ns3::SremMessage& request,
    const ns3::SsemMessage& response,
    const ::SpatemMessage& spatem,
    const ns3::SsemMapProfile& map,
    const TimeFixture& time)
{
    return ns3::SsemSpatemConsistency::Evaluate(
        request,
        request.requests->front(),
        response,
        spatem,
        map,
        time.receptionMs);
}

void TestValidConsistency(const TimeFixture& time)
{
    const auto request = MakeRequest();
    const auto response = MakeResponse(
        request, request.requests->front(), time.reception);
    const auto spatem = MakeSpatem(&time.reception);
    const auto map = MakeMap();

    const auto report = Evaluate(request, response, spatem, map, time);

    Check(
        "SPATEM_VALID_EXPLICIT_NON_IDENTITY_MAPPING",
        report.intersectionKnown &&
        report.timingFresh &&
        report.laneMappingKnown &&
        report.mapRevisionConsistent &&
        report.warnings.empty());
}

void TestIntersectionIdentity(const TimeFixture& time)
{
    const auto request = MakeRequest();

    {
        auto response = MakeResponse(
            request, request.requests->front(), time.reception);
        response.statuses[0].intersection.id = 43;
        const auto report = Evaluate(
            request, response, MakeSpatem(&time.reception), MakeMap(), time);
        Check(
            "SSEM_INTERSECTION_MISMATCH_DIAGNOSED",
            !report.intersectionKnown &&
            HasWarning(report, "ssem_intersection_mismatch"));
    }

    {
        auto response = MakeResponse(
            request, request.requests->front(), time.reception);
        response.statuses[0].intersection.region = 2;
        const auto report = Evaluate(
            request, response, MakeSpatem(&time.reception), MakeMap(), time);
        Check(
            "SSEM_REGION_MISMATCH_DIAGNOSED",
            !report.intersectionKnown &&
            HasWarning(report, "ssem_intersection_mismatch"));
    }

    {
        auto spatem = MakeSpatem(&time.reception);
        spatem.intersections.erase(spatem.intersections.begin());
        const auto report = Evaluate(
            request,
            MakeResponse(
                request, request.requests->front(), time.reception),
            spatem,
            MakeMap(),
            time);
        Check(
            "SPATEM_INTERSECTION_NOT_FOUND_DIAGNOSED",
            !report.intersectionKnown &&
            !report.timingFresh &&
            !report.laneMappingKnown &&
            HasWarning(report, "spatem_intersection_not_found"));
    }

    {
        auto spatem = MakeSpatem(&time.reception);
        spatem.intersections.push_back(spatem.intersections.front());
        const auto report = Evaluate(
            request,
            MakeResponse(
                request, request.requests->front(), time.reception),
            spatem,
            MakeMap(),
            time);
        Check(
            "SPATEM_INTERSECTION_AMBIGUOUS_DIAGNOSED",
            !report.intersectionKnown &&
            !report.timingFresh &&
            HasWarning(report, "spatem_intersection_ambiguous"));
    }

    {
        auto map = MakeMap();
        map.intersectionId = 43;
        const auto report = Evaluate(
            request,
            MakeResponse(
                request, request.requests->front(), time.reception),
            MakeSpatem(&time.reception),
            map,
            time);
        Check(
            "MAP_INTERSECTION_MISMATCH_DIAGNOSED",
            !report.intersectionKnown &&
            !report.laneMappingKnown &&
            !report.mapRevisionConsistent &&
            HasWarning(report, "map_intersection_mismatch"));
    }
}

void TestTiming(const TimeFixture& time)
{
    const auto request = MakeRequest();

    {
        const auto stale = time.reception - std::chrono::milliseconds(6000);
        const auto report = Evaluate(
            request,
            MakeResponse(request, request.requests->front(), stale),
            MakeSpatem(&time.reception),
            MakeMap(),
            time);
        Check(
            "STALE_SSEM_TIMESTAMP_REJECTED",
            report.intersectionKnown &&
            !report.timingFresh &&
            report.laneMappingKnown &&
            HasWarning(report, "ssem_timing_stale"));
    }

    {
        const auto future = time.reception + std::chrono::milliseconds(2000);
        const auto report = Evaluate(
            request,
            MakeResponse(request, request.requests->front(), future),
            MakeSpatem(&time.reception),
            MakeMap(),
            time);
        Check(
            "FUTURE_SSEM_TIMESTAMP_REJECTED",
            !report.timingFresh &&
            HasWarning(report, "ssem_timing_future"));
    }

    {
        auto response = MakeResponse(
            request, request.requests->front(), time.reception);
        response.timestamp.dSecond = 60000;
        const auto report = Evaluate(
            request,
            response,
            MakeSpatem(&time.reception),
            MakeMap(),
            time);
        Check(
            "INVALID_SSEM_TIMESTAMP_REJECTED",
            !report.timingFresh &&
            HasWarning(report, "ssem_timing_invalid"));
    }

    {
        const auto stale = time.reception - std::chrono::milliseconds(2000);
        const auto report = Evaluate(
            request,
            MakeResponse(
                request, request.requests->front(), time.reception),
            MakeSpatem(&stale),
            MakeMap(),
            time);
        Check(
            "STALE_SPATEM_TIMESTAMP_REJECTED",
            report.intersectionKnown &&
            !report.timingFresh &&
            report.laneMappingKnown &&
            HasWarning(report, "spatem_timing_stale"));
    }

    {
        const auto future = time.reception + std::chrono::milliseconds(2000);
        const auto report = Evaluate(
            request,
            MakeResponse(
                request, request.requests->front(), time.reception),
            MakeSpatem(&future),
            MakeMap(),
            time);
        Check(
            "FUTURE_SPATEM_TIMESTAMP_REJECTED",
            !report.timingFresh &&
            HasWarning(report, "spatem_timing_future"));
    }

    {
        auto spatem = MakeSpatem(&time.reception);
        spatem.intersections.front().minuteOfYear.reset();
        spatem.intersections.front().dSecond.reset();
        const auto report = Evaluate(
            request,
            MakeResponse(
                request, request.requests->front(), time.reception),
            spatem,
            MakeMap(),
            time);
        Check(
            "MISSING_SPATEM_TIMESTAMP_DIAGNOSED",
            !report.timingFresh &&
            HasWarning(report, "spatem_timestamp_missing"));
    }
}

void TestMapRevision(const TimeFixture& time)
{
    const auto request = MakeRequest();

    {
        auto map = MakeMap();
        map.revision = 8;
        const auto report = Evaluate(
            request,
            MakeResponse(
                request, request.requests->front(), time.reception),
            MakeSpatem(&time.reception),
            map,
            time);
        Check(
            "MAP_REVISION_MISMATCH_DIAGNOSED",
            report.intersectionKnown &&
            report.timingFresh &&
            report.laneMappingKnown &&
            !report.mapRevisionConsistent &&
            HasWarning(report, "map_revision_mismatch"));
    }

    {
        auto map = MakeMap();
        map.revision.reset();
        const auto report = Evaluate(
            request,
            MakeResponse(
                request, request.requests->front(), time.reception),
            MakeSpatem(&time.reception),
            map,
            time);
        Check(
            "MISSING_MAP_REVISION_DIAGNOSED",
            report.intersectionKnown &&
            !report.mapRevisionConsistent &&
            HasWarning(report, "map_revision_missing"));
    }
}

void TestLaneMapping(const TimeFixture& time)
{
    const auto request = MakeRequest();

    {
        auto map = MakeMap();
        map.laneToSignalGroup.erase(2);
        const auto report = Evaluate(
            request,
            MakeResponse(
                request, request.requests->front(), time.reception),
            MakeSpatem(&time.reception),
            map,
            time);
        Check(
            "INBOUND_LANE_WITHOUT_MAPPING_REJECTED",
            !report.laneMappingKnown &&
            HasWarning(report, "inbound_lane_mapping_unknown"));
    }

    {
        auto map = MakeMap();
        map.laneToSignalGroup.erase(10);
        const auto report = Evaluate(
            request,
            MakeResponse(
                request, request.requests->front(), time.reception),
            MakeSpatem(&time.reception),
            map,
            time);
        Check(
            "OUTBOUND_LANE_WITHOUT_MAPPING_REJECTED",
            !report.laneMappingKnown &&
            HasWarning(report, "outbound_lane_mapping_unknown"));
    }

    {
        auto map = MakeMap();
        map.laneToSignalGroup[2] = 99;
        const auto report = Evaluate(
            request,
            MakeResponse(
                request, request.requests->front(), time.reception),
            MakeSpatem(&time.reception),
            map,
            time);
        Check(
            "MAPPED_SIGNAL_GROUP_MUST_EXIST_IN_SPATEM",
            report.intersectionKnown &&
            !report.laneMappingKnown &&
            HasWarning(report, "inbound_signal_group_not_in_spatem"));
    }

    {
        auto map = MakeMap();
        map.laneToSignalGroup.clear();
        const auto report = Evaluate(
            request,
            MakeResponse(
                request, request.requests->front(), time.reception),
            MakeSpatem(&time.reception, 7, {2, 23}),
            map,
            time);
        Check(
            "LANE_ID_IS_NOT_USED_AS_SIGNAL_GROUP",
            !report.laneMappingKnown &&
            HasWarning(report, "inbound_lane_mapping_unknown"));
    }

    {
        auto map = MakeMap();
        map.laneToSignalGroup[2] = 2;
        const auto report = Evaluate(
            request,
            MakeResponse(
                request, request.requests->front(), time.reception),
            MakeSpatem(&time.reception, 7, {2, 23}),
            map,
            time);
        Check(
            "IDENTITY_LANE_SIGNAL_GROUP_MAPPING_REJECTED",
            !report.laneMappingKnown &&
            HasWarning(report, "lane_id_equals_signal_group"));
    }

    {
        auto requestWithoutOutbound = request;
        requestWithoutOutbound.requests->front().outbound.reset();
        auto response = MakeResponse(
            requestWithoutOutbound,
            requestWithoutOutbound.requests->front(),
            time.reception);
        response.statuses[0].packages[0].outbound.reset();

        auto map = MakeMap();
        map.laneToSignalGroup.erase(10);
        const auto report = Evaluate(
            requestWithoutOutbound,
            response,
            MakeSpatem(&time.reception),
            map,
            time);
        Check(
            "INBOUND_ONLY_REQUEST_ACCEPTED_WITH_VALID_MAPPING",
            report.intersectionKnown &&
            report.timingFresh &&
            report.laneMappingKnown &&
            report.mapRevisionConsistent);
    }
}

void TestControlSemanticsAndResponseIdentity(const TimeFixture& time)
{
    const auto request = MakeRequest();

    {
        // SPATEM reports STOP_AND_REMAIN while the SSEM says granted. The
        // diagnostic checks topology only and never turns granted into green.
        const auto response = MakeResponse(
            request,
            request.requests->front(),
            time.reception,
            ns3::SsemResponseStatus::Granted);
        const auto spatem = MakeSpatem(
            &time.reception,
            7,
            {17, 23},
            ::SpatemMovementPhaseState::STOP_AND_REMAIN);
        const auto report = Evaluate(request, response, spatem, MakeMap(), time);

        Check(
            "GRANTED_STATUS_IS_NOT_INTERPRETED_AS_GREEN_SIGNAL",
            report.intersectionKnown &&
            report.timingFresh &&
            report.laneMappingKnown &&
            report.mapRevisionConsistent &&
            report.warnings.empty());
    }

    {
        auto response = MakeResponse(
            request, request.requests->front(), time.reception);
        response.statuses[0].packages[0].requester->requestId = 8;
        const auto report = Evaluate(
            request, response, MakeSpatem(&time.reception), MakeMap(), time);
        Check(
            "SSEM_RESPONSE_FOR_OTHER_REQUEST_NOT_FOUND",
            !report.intersectionKnown &&
            !report.laneMappingKnown &&
            HasWarning(report, "ssem_response_not_found"));
    }

    {
        auto response = MakeResponse(
            request, request.requests->front(), time.reception);
        response.statuses.push_back(response.statuses.front());
        const auto report = Evaluate(
            request, response, MakeSpatem(&time.reception), MakeMap(), time);
        Check(
            "AMBIGUOUS_SSEM_RESPONSE_DIAGNOSED",
            !report.intersectionKnown &&
            HasWarning(report, "ssem_response_ambiguous"));
    }
}

} // namespace

int main()
{
    TimeFixture time{};

    if (!MakeTimeFixture(time))
    {
        std::cout << "SSEM_SPATEM_CONSISTENCY=FAIL\n";
        return 2;
    }

    TestValidConsistency(time);
    TestIntersectionIdentity(time);
    TestTiming(time);
    TestMapRevision(time);
    TestLaneMapping(time);
    TestControlSemanticsAndResponseIdentity(time);

    std::cout << "SSEM_SPATEM_CONSISTENCY_CASES="
              << passed + failed << '\n';
    std::cout << "SSEM_SPATEM_CONSISTENCY_PASSED=" << passed << '\n';
    std::cout << "SSEM_SPATEM_CONSISTENCY_FAILED=" << failed << '\n';
    std::cout << "SSEM_SPATEM_CONSISTENCY="
              << (failed == 0 ? "PASS" : "FAIL") << '\n';

    return failed == 0 ? 0 : 1;
}
