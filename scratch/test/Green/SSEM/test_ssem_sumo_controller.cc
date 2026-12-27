#include <algorithm>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

#include "vanetza_integration/context/its_time/its_start_time_parser.h"
#include "vanetza_integration/ssem/consistency/ssem_spatem_consistency.h"
#include "vanetza_integration/ssem/controller/ssem_controller.h"
#include "vanetza_integration/ssem/controller/ssem_sumo_controller.h"
#include "vanetza_integration/ssem/registry/ssem_request_registry.h"
#include "vanetza_integration/ssem/source/ssem_sumo_profile.h"
#include "vanetza_integration/ssem/types/ssem_message.h"
#include "vanetza_integration/ssem/types/ssem_request.h"
#include "vanetza_integration/spatem/types/spatem_message.h"

using ClockTimePoint = vanetza::Clock::time_point;

namespace
{

using namespace ns3;

unsigned passed = 0;
unsigned failed = 0;

bool Check(const char* name, bool condition)
{
    std::cout << (condition ? "PASS " : "FAIL ") << name << '\n';
    if (condition)
    {
        ++passed;
    }
    else
    {
        ++failed;
    }
    return condition;
}

bool HasWarning(
    const SsemConsistencyReport& report,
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

SsemUtcTime MakeUtc(const ClockTimePoint& point)
{
    ItsUtcTimeReference reference{};
    std::string error;
    if (!ItsStartTimeParser::ConvertToUtc(point, reference, error))
    {
        std::cerr << "SSEM_TIMESTAMP_ERROR=" << error << '\n';
        return {};
    }
    return SsemUtcTime{reference.minuteOfYear, reference.dSecond};
}

std::chrono::microseconds AtMs(std::int64_t milliseconds)
{
    return std::chrono::milliseconds(milliseconds);
}

std::uint64_t UsAtMs(std::int64_t milliseconds)
{
    return static_cast<std::uint64_t>(
        milliseconds > 0 ? milliseconds * 1000 : 0);
}

SsemUtcTime TestClock(const std::chrono::microseconds& now)
{
    const std::int64_t ms = now.count() / 1000;
    return SsemUtcTime{
        10000,
        static_cast<std::uint16_t>(30000 + (ms % 25000))};
}

SsemRequestCommand MakeCommand(
    std::uint32_t stationId,
    std::uint8_t requestId,
    std::uint8_t sequence,
    std::uint16_t role,
    std::uint8_t inboundLane = 2,
    std::optional<std::uint8_t> outboundLane = 10,
    std::uint16_t requestedDurationMs = 8000)
{
    SsemRequestCommand command{};
    command.key.region = 1;
    command.key.intersectionId = 42;
    command.key.requesterStationId = stationId;
    command.key.requestId = requestId;
    command.action = SsemRequestAction::New;
    command.requestSequence = sequence;
    command.role = role;
    command.inbound.lane = inboundLane;
    if (outboundLane)
    {
        command.outbound = SsemLaneAccess{*outboundLane};
    }
    command.estimatedArrival = SsemUtcTime{10010, 5000};
    command.requestedDurationMs = requestedDurationMs;
    command.requestTimestamp = SsemUtcTime{10000, 30000};
    command.requesterCertificateIdHex =
        "cert-" + std::to_string(stationId);
    return command;
}

SsemReceiveMetadata MakeMetadata(std::int64_t receivedAtMs)
{
    SsemReceiveMetadata metadata{};
    metadata.receivedAtSimUs = UsAtMs(receivedAtMs);
    metadata.senderStationId = 4711;
    metadata.senderNodeId = 3;
    return metadata;
}

std::vector<SsemRequestRecord> MakeRecords(const SsemRequestCommand& command)
{
    SsemRequestRecord record{};
    record.command = command;
    record.status = SsemResponseStatus::Unknown;
    return std::vector<SsemRequestRecord>{record};
}

SsemTrafficSnapshot MakeSnapshot(
    const TimeFixture& time,
    const ClockTimePoint& observedAt,
    std::optional<std::uint8_t> revision = 7,
    std::uint16_t intersectionId = 42,
    std::optional<std::uint16_t> region = 1,
    std::uint16_t inboundState = 6,
    std::uint16_t outboundState = 6)
{
    (void)time;
    (void)outboundState;
    SsemTrafficSnapshot snapshot{};
    snapshot.intersection = SsemIntersectionReference{region, intersectionId};
    snapshot.mapRevision = revision;
    snapshot.observedAt = MakeUtc(observedAt);
    snapshot.movements.push_back(SsemMovementSnapshot{2, inboundState});
    return snapshot;
}

SremMessage MakeRequestMessage()
{
    SremMessage request{};
    request.timestamp = {10000, 30000};
    request.sequenceNumber = 5;
    request.requestor.stationId = 4711;
    request.requestor.role = 10;

    SremRequestPackage package{};
    package.intersection.region = 1;
    package.intersection.id = 42;
    package.requestId = 7;
    package.requestType = SremRequestType::PriorityRequest;
    package.inbound.lane = 2;
    package.outbound = SremLaneAccess{10};
    package.durationMs = 8000;

    request.requests = std::vector<SremRequestPackage>{package};
    return request;
}

SsemMessage MakeResponse(
    const SremMessage& request,
    const SremRequestPackage& requestPackage,
    const ClockTimePoint& timestamp)
{
    SsemMessage response{};
    response.stationId = 9002;
    response.timestamp = MakeUtc(timestamp);
    response.sequenceNumber = 1;

    SsemRequester requester{};
    requester.stationId = request.requestor.stationId;
    requester.requestId = requestPackage.requestId;
    requester.sequenceNumber =
        static_cast<std::uint8_t>(*request.sequenceNumber);
    requester.role = request.requestor.role;

    SsemStatusPackage package{};
    package.requester = requester;
    package.inbound.lane = requestPackage.inbound.lane;
    package.outbound = SsemLaneAccess{requestPackage.outbound->lane};
    package.durationMs = 5000;
    package.status = SsemResponseStatus::Granted;

    SsemStatus status{};
    status.sequenceNumber = 1;
    status.intersection.region = requestPackage.intersection.region;
    status.intersection.id = requestPackage.intersection.id;
    status.packages.push_back(package);
    response.statuses.push_back(status);
    return response;
}

SpatemMessage MakeSpatem(
    const TimeFixture& time,
    const ClockTimePoint& timestamp,
    std::uint8_t revision = 7)
{
    (void)time;
    SpatemMessage message{};
    message.stationId = 9001;

    SpatemIntersection intersection{};
    intersection.region = 1;
    intersection.intersectionId = 42;
    intersection.revision = revision;
    const auto utc = MakeUtc(timestamp);
    intersection.minuteOfYear = utc.minuteOfYear;
    intersection.dSecond = utc.dSecond;

    for (const std::uint8_t signalGroup : {2U})
    {
        SpatemMovement movement{};
        movement.signalGroup = signalGroup;
        SpatemMovementEvent event{};
        event.phaseState = SpatemMovementPhaseState::PROTECTED_MOVEMENT_ALLOWED;
        movement.events.push_back(event);
        intersection.movements.push_back(movement);
    }

    message.intersections.push_back(intersection);
    return message;
}

bool LoadFixtureProfile(SsemSumoProfile& profile)
{
    std::string error;
    if (!SsemSumoProfile::LoadFromFile(
            "scratch/test/fixtures/SSEM/ssem_sumo_scenario.json",
            profile,
            error))
    {
        std::cerr << "PROFILE_LOAD_ERROR=" << error << '\n';
        return false;
    }
    return true;
}

void TestProfileAndMapping()
{
    SsemSumoProfile profile;
    if (!Check("profile_fixture_loads", LoadFixtureProfile(profile)))
    {
        return;
    }

    Check(
        "profile_identity_and_roles",
        profile.profileKind == "sumo_read_only" &&
            profile.HasRole(5) && profile.HasRole(10) &&
            !profile.HasRole(99) &&
            profile.RolePriorityRank(5) < profile.RolePriorityRank(10) &&
            profile.serviceWindow.Contains(0) &&
            profile.serviceWindow.Contains(8000) &&
            !profile.serviceWindow.Contains(8001));

    const auto* tls = profile.FindTrafficLight("tls_1");
    Check(
        "profile_tls_maps_to_intersection_42",
        tls != nullptr && tls->region.has_value() && *tls->region == 1 &&
            tls->intersectionId == 42 && tls->revision.has_value() &&
            *tls->revision == 7);

    SsemSumoController controller(profile);
    SsemSumoLinkResolution resolution;
    std::string error;
    const bool resolved =
        controller.ResolveLink("tls_1", 2, resolution, error);
    Check(
        "profile_link_index_2_maps_lanes_2_10",
        resolved && error.empty() && resolution.region.has_value() &&
            *resolution.region == 1 && resolution.intersectionId == 42 &&
            resolution.revision.has_value() && *resolution.revision == 7 &&
            resolution.linkIndex == 2 && resolution.inboundLane == 2 &&
            resolution.outboundLane.has_value() &&
            *resolution.outboundLane == 10 &&
            resolution.inboundSignalGroup == 2);
    Check(
        "movement_group_matches_spatem_link_index",
        resolution.linkIndex == resolution.inboundSignalGroup);

    std::ostringstream roles;
    roles << '[';
    for (std::uint16_t role = 0; role <= 256; ++role)
    {
        if (role != 0)
        {
            roles << ',';
        }
        roles << role;
    }
    roles << ']';
    const auto largeRoleProfile =
        std::string(R"({
            "profile_version": 2,
            "profile_kind": "sumo_read_only",
            "roles": )") + roles.str() + R"(,
            "service_window_ms": {"start": 0, "end": 8000},
            "traffic_lights": {
                "tls_1": {
                    "region": 1,
                    "intersection_id": 42,
                    "links": {"2": {"inbound_lane": 2}},
                    "lanes": {
                        "2": {
                            "movement": "inbound"
                        }
                    }
                }
            }
        })";
    SsemSumoProfile largeProfile;
    const bool loadedLargeProfile = SsemSumoProfile::LoadFromJson(
        largeRoleProfile, largeProfile, error);
    Check(
        "large_role_profile_loads",
        loadedLargeProfile && largeProfile.HasRole(256));
    Check(
        "large_role_priority_rank_saturates",
        loadedLargeProfile && largeProfile.RolePriorityRank(256) == 255);
}

void TestProfileValidationFailures()
{
    SsemSumoProfile profile;
    std::string error;

    Check(
        "profile_rejects_malformed_json",
        !SsemSumoProfile::LoadFromJson("{", profile, error));

    const std::string invalidVersion = R"({
        "profile_version": 1,
        "profile_kind": "sumo_read_only",
        "roles": [5, 10],
        "service_window_ms": {"start": 0, "end": 8000},
        "traffic_lights": {
            "tls_1": {
                "region": 1,
                "intersection_id": 42,
                "links": {"2": {"inbound_lane": 2}},
                "lanes": {"2": {"movement": "inbound"}}
            }
        }
    })";
    Check(
        "profile_rejects_unsupported_version",
        !SsemSumoProfile::LoadFromJson(
            invalidVersion, profile, error));

    const std::string laneEqualsSignalGroupIsValid = R"({
        "profile_version": 2,
        "profile_kind": "sumo_read_only",
        "roles": [10],
        "service_window_ms": {"start": 0, "end": 8000},
        "traffic_lights": {
            "tls_1": {
                "region": 1,
                "intersection_id": 42,
                "links": {"2": {"inbound_lane": 2}},
                "lanes": {"2": {"movement": "inbound"}}
            }
        }
    })";
    Check(
        "lane_id_equal_to_emitted_signal_group_is_valid",
        SsemSumoProfile::LoadFromJson(
            laneEqualsSignalGroupIsValid, profile, error));

    const std::string unmappedLinkLane = R"({
        "profile_version": 2,
        "profile_kind": "sumo_read_only",
        "roles": [10],
        "service_window_ms": {"start": 0, "end": 8000},
        "traffic_lights": {
            "tls_1": {
                "region": 1,
                "intersection_id": 42,
                "links": {"2": {"inbound_lane": 4}},
                "lanes": {"2": {"movement": "inbound"}}
            }
        }
    })";
    Check(
        "profile_rejects_link_to_unmapped_lane",
        !SsemSumoProfile::LoadFromJson(
            unmappedLinkLane, profile, error) &&
            error == "link_inbound_lane_unmapped");

    const std::string duplicateLanePair = R"({
        "profile_version": 2,
        "profile_kind": "sumo_read_only",
        "roles": [10],
        "service_window_ms": {"start": 0, "end": 8000},
        "traffic_lights": {
            "tls_1": {
                "region": 1,
                "intersection_id": 42,
                "links": {
                    "2": {"inbound_lane": 2, "outbound_lane": 10},
                    "3": {"inbound_lane": 2, "outbound_lane": 10}
                },
                "lanes": {
                    "2": {"movement": "inbound"},
                    "10": {"movement": "outbound"}
                }
            }
        }
    })";
    Check(
        "profile_rejects_ambiguous_lane_pair",
        !SsemSumoProfile::LoadFromJson(
            duplicateLanePair, profile, error) &&
            error == "duplicate_lane_pair");

    const std::string laneSignalGroup = R"({
        "profile_version": 2,
        "profile_kind": "sumo_read_only",
        "roles": [10],
        "service_window_ms": {"start": 0, "end": 8000},
        "traffic_lights": {
            "tls_1": {
                "region": 1,
                "intersection_id": 42,
                "links": {"2": {"inbound_lane": 2}},
                "lanes": {"2": {"signal_group": 2}}
            }
        }
    })";
    Check(
        "profile_rejects_signal_group_on_lane",
        !SsemSumoProfile::LoadFromJson(
            laneSignalGroup, profile, error) &&
            error == "lane_signal_group_unsupported");

    SsemSumoProfile valid;
    if (!Check("profile_valid_reload", LoadFixtureProfile(valid)))
    {
        return;
    }
    SsemSumoController controller(valid);
    SsemSumoLinkResolution resolution;

    Check(
        "unknown_tls_rejected",
        !controller.ResolveLink(
            "tls_unknown", 2, resolution, error) &&
            error == "sumo_tls_unknown");

    Check(
        "unknown_link_rejected",
        !controller.ResolveLink("tls_1", 9, resolution, error) &&
            error == "sumo_link_unmapped");

    SsemSumoProfile withoutOutboundLane = valid;
    withoutOutboundLane.trafficLights["tls_1"].lanes.erase(10);
    SsemSumoController partialController(withoutOutboundLane);
    Check(
        "lane_without_map_rejected",
        !partialController.ResolveLink(
            "tls_1", 2, resolution, error) &&
            error == "sumo_lane_unmapped");
    SsemMapProfile map;
    Check(
        "build_map_profile_rejects_unmapped_lane",
        !partialController.BuildMapProfile("tls_1", map, error) &&
            error == "sumo_lane_unmapped");

    SsemMapProfile builtMap;
    Check(
        "build_map_profile_uses_link_pair_to_signal_group",
        controller.BuildMapProfile("tls_1", builtMap, error) &&
            builtMap.region.has_value() && *builtMap.region == 1 &&
            builtMap.intersectionId == 42 &&
            builtMap.revision.has_value() && *builtMap.revision == 7 &&
            builtMap.movements.size() == 1 &&
            builtMap.movements[0].inboundLane == 2 &&
            builtMap.movements[0].outboundLane == std::uint8_t{10} &&
            builtMap.movements[0].signalGroup == 2);
}

void TestSpatemConsistency(const TimeFixture& time)
{
    SsemSumoProfile profile;
    if (!Check("consistency_profile_loads", LoadFixtureProfile(profile)))
    {
        return;
    }
    SsemSumoController controller(profile);
    const auto request = MakeRequestMessage();
    const auto response = MakeResponse(
        request, request.requests->front(), time.reception);

    {
        const auto spatem = MakeSpatem(time, time.reception, 7);
        const auto report = controller.EvaluateConsistency(
            request,
            request.requests->front(),
            response,
            spatem,
            "tls_1",
            time.receptionMs);
        Check(
            "spatem_map_fresh_consistency_valid",
            report.intersectionKnown && report.timingFresh &&
                report.laneMappingKnown &&
                report.mapRevisionConsistent && report.warnings.empty());
    }

    {
        const auto stale = time.reception - std::chrono::milliseconds(2000);
        const auto spatem = MakeSpatem(time, stale, 7);
        const auto report = controller.EvaluateConsistency(
            request,
            request.requests->front(),
            response,
            spatem,
            "tls_1",
            time.receptionMs);
        Check(
            "stale_spatem_diagnosed_and_not_fresh",
            report.intersectionKnown && !report.timingFresh &&
                HasWarning(report, "spatem_timing_stale"));
    }

    {
        const auto spatem = MakeSpatem(time, time.reception, 8);
        const auto report = controller.EvaluateConsistency(
            request,
            request.requests->front(),
            response,
            spatem,
            "tls_1",
            time.receptionMs);
        Check(
            "divergent_map_revision_diagnosed",
            report.intersectionKnown && !report.mapRevisionConsistent &&
                HasWarning(report, "map_revision_mismatch"));
    }

    {
        const auto spatem = MakeSpatem(time, time.reception, 7);
        const auto report = controller.EvaluateConsistency(
            request,
            request.requests->front(),
            response,
            spatem,
            "tls_unknown",
            time.receptionMs);
        Check(
            "consistency_unknown_tls_blocks_mapping",
            !report.intersectionKnown && !report.timingFresh &&
                !report.laneMappingKnown &&
                !report.mapRevisionConsistent &&
                HasWarning(report, "sumo_tls_unknown"));
    }
}

void TestDecisions(const TimeFixture& time)
{
    SsemSumoProfile profile;
    if (!Check("decision_profile_loads", LoadFixtureProfile(profile)))
    {
        return;
    }

    const auto timing = MakeSsemFixtureTimingPolicy();
    const auto command = MakeCommand(4711, 7, 5, 10);
    const auto records = MakeRecords(command);
    const auto freshSnapshot = MakeSnapshot(time, time.reception);

    {
        SsemSumoController controller(profile);
        controller.SetObservationClock(time.receptionMs, 1000);
        const auto decision =
            controller.Decide(freshSnapshot, records, timing);
        Check(
            "fresh_mapped_snapshot_grants_duration",
            decision.reason == "sumo_policy_ok" &&
                decision.responses.size() == 1 &&
                decision.responses[0].status ==
                    SsemResponseStatus::Granted &&
                decision.responses[0].durationMs.has_value() &&
                *decision.responses[0].durationMs == 8000 &&
                decision.responses[0].priorityRank == 1);
    }

    {
        SsemSumoController controller(profile);
        controller.SetObservationClock(time.receptionMs, 1000);
        auto shorterTiming = timing;
        shorterTiming.grantDuration = std::chrono::milliseconds(6000);
        const auto decision =
            controller.Decide(freshSnapshot, records, shorterTiming);
        Check(
            "grant_duration_respects_timing_policy",
            decision.responses.size() == 1 &&
                decision.responses[0].status ==
                    SsemResponseStatus::Granted &&
                decision.responses[0].durationMs.has_value() &&
                *decision.responses[0].durationMs == 6000);

        const auto shortRequest =
            MakeRecords(MakeCommand(4711, 7, 5, 10, 2, 10, 4000));
        const auto shortDecision =
            controller.Decide(freshSnapshot, shortRequest, timing);
        Check(
            "grant_duration_respects_requested_duration",
            shortDecision.responses.size() == 1 &&
                shortDecision.responses[0].status ==
                    SsemResponseStatus::Granted &&
                shortDecision.responses[0].durationMs.has_value() &&
                *shortDecision.responses[0].durationMs == 4000);
    }

    {
        SsemSumoController controller(profile);
        controller.SetObservationClock(time.receptionMs + 6000, 1500);
        const auto decision =
            controller.Decide(freshSnapshot, records, timing);
        Check(
            "stale_snapshot_blocks_grant",
            decision.responses.size() == 1 &&
                decision.responses[0].status ==
                    SsemResponseStatus::Processing &&
                !decision.responses[0].durationMs.has_value() &&
                decision.reason == "sumo_snapshot_stale");
    }

    {
        SsemSumoController controller(profile);
        controller.SetObservationClock(time.receptionMs - 6000, 1500);
        const auto decision =
            controller.Decide(freshSnapshot, records, timing);
        Check(
            "future_snapshot_blocks_grant",
            decision.responses.size() == 1 &&
                decision.responses[0].status ==
                    SsemResponseStatus::Processing &&
                !decision.responses[0].durationMs.has_value() &&
                decision.reason == "sumo_snapshot_future");
    }

    {
        SsemSumoController controller(profile);
        controller.SetObservationClock(time.receptionMs, 1000);
        const auto mismatchedRevision =
            MakeSnapshot(time, time.reception, std::uint8_t{8});
        const auto decision =
            controller.Decide(mismatchedRevision, records, timing);
        Check(
            "divergent_snapshot_revision_blocks_grant",
            decision.responses.size() == 1 &&
                decision.responses[0].status ==
                    SsemResponseStatus::Processing &&
                decision.reason == "sumo_map_revision_mismatch");

        const auto missingRevision = MakeSnapshot(
            time, time.reception, std::nullopt);
        const auto missingDecision =
            controller.Decide(missingRevision, records, timing);
        Check(
            "missing_snapshot_revision_blocks_grant",
            missingDecision.responses.size() == 1 &&
                missingDecision.responses[0].status ==
                    SsemResponseStatus::Processing &&
                missingDecision.reason == "sumo_map_revision_missing");
    }

    {
        SsemSumoController controller(profile);
        controller.SetObservationClock(time.receptionMs, 1000);
        const auto stopped = MakeSnapshot(
            time, time.reception, std::uint8_t{7}, 42, 1, 3, 6);
        const auto decision =
            controller.Decide(stopped, records, timing);
        Check(
            "stopped_signal_blocks_grant",
            decision.responses.size() == 1 &&
                decision.responses[0].status ==
                    SsemResponseStatus::Processing &&
                decision.reason == "sumo_signal_not_permitting");

        auto missingMovement = MakeSnapshot(time, time.reception);
        missingMovement.movements.erase(
            std::remove_if(
                missingMovement.movements.begin(),
                missingMovement.movements.end(),
                [](const SsemMovementSnapshot& movement) {
                    return movement.signalGroup == 2;
                }),
            missingMovement.movements.end());
        const auto missingDecision =
            controller.Decide(missingMovement, records, timing);
        Check(
            "missing_mapped_movement_blocks_grant",
            missingDecision.responses.size() == 1 &&
                missingDecision.responses[0].status ==
                    SsemResponseStatus::Processing &&
                missingDecision.reason == "sumo_movement_missing");
    }

    {
        SsemSumoController controller(profile);
        controller.SetObservationClock(time.receptionMs, 1000);
        const auto intersectionMismatch = MakeSnapshot(
            time, time.reception, std::uint8_t{7}, 43, 1);
        const auto decision =
            controller.Decide(intersectionMismatch, records, timing);
        Check(
            "snapshot_intersection_mismatch_blocks_grant",
            decision.responses.size() == 1 &&
                decision.responses[0].status ==
                    SsemResponseStatus::Processing &&
                decision.reason == "sumo_intersection_mismatch");

        auto invalidTime = MakeSnapshot(time, time.reception);
        invalidTime.observedAt.dSecond = 60000;
        const auto invalidDecision =
            controller.Decide(invalidTime, records, timing);
        Check(
            "invalid_snapshot_timestamp_blocks_grant",
            invalidDecision.responses.size() == 1 &&
                invalidDecision.responses[0].status ==
                    SsemResponseStatus::Processing &&
                invalidDecision.reason ==
                    "sumo_snapshot_timestamp_invalid");
    }

    {
        SsemSumoController controller(profile);
        controller.SetObservationClock(time.receptionMs, 9000);
        const auto decision =
            controller.Decide(freshSnapshot, records, timing);
        Check(
            "outside_service_window_blocks_grant",
            decision.responses.size() == 1 &&
                decision.responses[0].status ==
                    SsemResponseStatus::Processing &&
                decision.reason == "sumo_outside_service_window");

        controller.SetObservationClock(time.receptionMs, 1000);
        controller.ClearObservationClock();
        const auto missingClock =
            controller.Decide(freshSnapshot, records, timing);
        Check(
            "missing_observation_clock_blocks_grant",
            missingClock.responses.size() == 1 &&
                missingClock.responses[0].status ==
                    SsemResponseStatus::Processing &&
                missingClock.reason == "sumo_snapshot_clock_missing");
    }

    {
        auto invalidTiming = timing;
        invalidTiming.maximumAgeMs = 0;
        SsemSumoController controller(profile);
        controller.SetObservationClock(time.receptionMs, 1000);
        const auto decision =
            controller.Decide(freshSnapshot, records, invalidTiming);
        Check(
            "invalid_timing_policy_blocks_grant",
            decision.responses.size() == 1 &&
                decision.responses[0].status ==
                    SsemResponseStatus::Processing &&
                decision.reason == "sumo_timing_policy_invalid");
    }

    {
        SsemSumoController controller(profile);
        controller.SetObservationClock(time.receptionMs, 1000);

        const auto invalidRole =
            MakeRecords(MakeCommand(4711, 7, 5, 99));
        const auto roleDecision =
            controller.Decide(freshSnapshot, invalidRole, timing);
        Check(
            "invalid_role_rejected",
            roleDecision.responses.size() == 1 &&
                roleDecision.responses[0].status ==
                    SsemResponseStatus::Rejected &&
                !roleDecision.responses[0].durationMs.has_value() &&
                roleDecision.reason == "sumo_role_not_allowed");

        auto unknownIntersection = MakeCommand(4711, 7, 5, 10);
        unknownIntersection.key.intersectionId = 43;
        const auto intersectionDecision = controller.Decide(
            freshSnapshot, MakeRecords(unknownIntersection), timing);
        Check(
            "unknown_intersection_blocks_grant",
            intersectionDecision.responses.size() == 1 &&
                intersectionDecision.responses[0].status ==
                    SsemResponseStatus::Processing &&
                intersectionDecision.reason ==
                    "sumo_intersection_unknown");

        const auto unknownLane =
            MakeRecords(MakeCommand(4711, 7, 5, 10, 4, 10));
        const auto laneDecision =
            controller.Decide(freshSnapshot, unknownLane, timing);
        Check(
            "unmapped_inbound_lane_blocks_grant",
            laneDecision.responses.size() == 1 &&
                laneDecision.responses[0].status ==
                    SsemResponseStatus::Processing &&
                laneDecision.reason == "sumo_lane_unmapped");

        const auto unknownOutbound =
            MakeRecords(MakeCommand(4711, 7, 5, 10, 2, 11));
        const auto outboundDecision =
            controller.Decide(freshSnapshot, unknownOutbound, timing);
        Check(
            "unmapped_outbound_lane_blocks_grant",
            outboundDecision.responses.size() == 1 &&
                outboundDecision.responses[0].status ==
                    SsemResponseStatus::Processing &&
                outboundDecision.reason ==
                    "sumo_outbound_lane_unmapped");
    }
}

void TestControllerIntegrationAndPduIdentity(const TimeFixture& time)
{
    SsemSumoProfile profile;
    if (!Check("integration_profile_loads", LoadFixtureProfile(profile)))
    {
        return;
    }

    const auto timing = MakeSsemFixtureTimingPolicy();
    const auto snapshot = MakeSnapshot(time, time.reception);

    {
        SsemSumoController policy(profile);
        policy.SetObservationClock(time.receptionMs, 1000);
        SsemRequestRegistry registry(timing);
        registry.Upsert(
            MakeCommand(4711, 7, 5, 10),
            MakeMetadata(0));
        SsemController controller(
            registry, policy, timing, 9002, TestClock);

        const auto pending = controller.Poll(AtMs(0), snapshot);
        Check(
            "sumo_controller_initial_poll_pending",
            pending.action ==
                    SsemGenerationDecision::Action::Suppress &&
                pending.reason == "initial_delay_pending");

        const auto sent = controller.Poll(AtMs(50), snapshot);
        const bool ok = sent.action ==
                SsemGenerationDecision::Action::Send &&
            sent.message && sent.message->stationId == 9002 &&
            sent.message->statuses.size() == 1 &&
            sent.message->statuses[0].intersection.region.has_value() &&
            *sent.message->statuses[0].intersection.region == 1 &&
            sent.message->statuses[0].intersection.id == 42 &&
            sent.message->statuses[0].packages.size() == 1 &&
            sent.message->statuses[0].packages[0].status ==
                SsemResponseStatus::Granted &&
            sent.message->statuses[0].packages[0].inbound.lane == 2 &&
            sent.message->statuses[0].packages[0].outbound.has_value() &&
            sent.message->statuses[0].packages[0].outbound->lane == 10 &&
            sent.message->statuses[0].packages[0].requester.has_value() &&
            sent.message->statuses[0].packages[0].requester->stationId ==
                4711 &&
            sent.message->statuses[0].packages[0].requester->requestId ==
                7 &&
            sent.message->statuses[0].packages[0].requester->sequenceNumber ==
                5 &&
            sent.message->statuses[0].packages[0].durationMs.has_value() &&
            *sent.message->statuses[0].packages[0].durationMs == 8000 &&
            IsValidSsemMessage(*sent.message);
        Check("sumo_controller_emits_neutral_mapped_ssem", ok);
    }

    {
        SsemSumoController policy(profile);
        policy.SetObservationClock(time.receptionMs + 6000, 1500);
        SsemRequestRegistry registry(timing);
        registry.Upsert(
            MakeCommand(4711, 7, 5, 10),
            MakeMetadata(0));
        SsemController controller(
            registry, policy, timing, 9002, TestClock);
        const auto sent = controller.Poll(AtMs(50), snapshot);
        Check(
            "stale_snapshot_never_emits_granted_in_pdu",
            sent.action == SsemGenerationDecision::Action::Send &&
                sent.message &&
                sent.message->statuses.size() == 1 &&
                sent.message->statuses[0].packages.size() == 1 &&
                sent.message->statuses[0].packages[0].status ==
                    SsemResponseStatus::Processing &&
                !sent.message->statuses[0].packages[0].durationMs.has_value());
    }
}

} // namespace

int
main()
{
    TimeFixture time{};
    if (!MakeTimeFixture(time))
    {
        std::cout << "SSEM_SUMO_CONTROLLER=FAIL\n";
        return 2;
    }

    TestProfileAndMapping();
    TestProfileValidationFailures();
    TestSpatemConsistency(time);
    TestDecisions(time);
    TestControllerIntegrationAndPduIdentity(time);

    std::cout << "SSEM_SUMO_CONTROLLER_CASES=" << passed + failed << '\n';
    std::cout << "SSEM_SUMO_CONTROLLER_PASSED=" << passed << '\n';
    std::cout << "SSEM_SUMO_CONTROLLER_FAILED=" << failed << '\n';
    std::cout << "SSEM_SUMO_CONTROLLER="
              << (failed == 0 ? "PASS" : "FAIL") << '\n';
    return failed == 0 ? 0 : 1;
}
