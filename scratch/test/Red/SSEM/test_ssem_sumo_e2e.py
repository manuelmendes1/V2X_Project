#!/usr/bin/env python3

"""Controlled SUMO TLS -> SSEM end-to-end contract (task 12.2.16).

The deterministic SUMO scene uses `bus_1`, `tls_1`, linkIndex 2, neutral
intersection 42 and lanes 2/10. SUMO_TLS datagrams are parsed with the
production parser/mapper, resolved through the explicit TLS/lane profile and
fed to SsemSumoController + SsemController + the production UPER codec.
The scene change (fresh permitted -> stale/stopped/revision mismatch/unknown
lane) must change the decision deterministically while never mutating the
TLS program/phase and never copying TraCI identities into the SSEM PDU.
"""

from pathlib import Path
import re
import subprocess
import tempfile
import unittest


ROOT = Path(__file__).resolve().parents[4]
TARGET = "ns3.47-v2x_sumo-default"
MAIN_SOURCE = ROOT / "scratch/v2x/v2x_sumo.cc"
MAIN_EXECUTABLE = ROOT / "build/scratch/ns3.47-v2x_sumo-default"
MAIN_OBJECT = "scratch/CMakeFiles/scratch_v2x_sumo.dir/v2x/v2x_sumo.cc.o"
PROFILE = ROOT / "scratch/test/fixtures/SSEM/ssem_sumo_scenario.json"
MAP_FIXTURE = ROOT / "scratch/test/fixtures/SSEM/ssem_spatem_map_fixture.json"


HARNESS_SOURCE = r"""
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <optional>
#include <string>
#include <vector>

#include "vanetza_integration/context/its_time/its_start_time_parser.h"
#include "vanetza_integration/spatem/types/spatem_input.h"
#include "vanetza_integration/ssem/controller/ssem_controller.h"
#include "vanetza_integration/ssem/controller/ssem_sumo_controller.h"
#include "vanetza_integration/ssem/lifecycle/ssem_timing_policy.h"
#include "vanetza_integration/ssem/registry/ssem_request_registry.h"
#include "vanetza_integration/ssem/source/ssem_sumo_profile.h"
#include "vanetza_integration/ssem/types/ssem_message.h"
#include "vanetza_integration/ssem/types/ssem_request.h"
#include "vanetza_integration/sumo_adapter/sumo_traffic_light_mapper.h"
#include "vanetza_integration/sumo_adapter/sumo_traffic_light_parser.h"
#include "vanetza_integration/wrappers/vanetza/ssem/vanetza_ssem_codec.h"

#include <vanetza/common/clock.hpp>

namespace
{
using namespace ns3;
using ClockTimePoint = vanetza::Clock::time_point;

unsigned passed = 0;
unsigned failed = 0;

bool Check(const char* name, bool condition)
{
    std::cout << (condition ? "PASS " : "FAIL ") << name << '\n';
    condition ? ++passed : ++failed;
    return condition;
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
        std::cerr << "SUMO_E2E_TIME_ERROR=" << error << '\n';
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
        std::cerr << "SUMO_E2E_UTC_ERROR=" << error << '\n';
        return {};
    }
    return SsemUtcTime{reference.minuteOfYear, reference.dSecond};
}

struct ParsedTls
{
    SumoTrafficLightState state;
    std::uint16_t movementState{0};
};

bool ParseSumoTls(const std::string& line, ParsedTls& output)
{
    const auto parsed = SumoTrafficLightParser::Parse(line);
    if (!parsed)
    {
        return false;
    }
    output.state = *parsed;

    SpatemMovement movement{};
    std::string error;
    if (!SumoTrafficLightMapper::Map(output.state, movement, error) ||
        movement.events.empty())
    {
        return false;
    }

    output.movementState =
        static_cast<std::uint16_t>(movement.events.front().phaseState);
    return true;
}

SsemTrafficSnapshot MakeSnapshot(
    const SsemUtcTime& observedAt,
    const SsemSumoLinkResolution& link,
    std::uint16_t inboundState,
    std::optional<std::uint16_t> outboundState = std::nullopt)
{
    SsemTrafficSnapshot snapshot{};
    snapshot.intersection =
        SsemIntersectionReference{link.region, link.intersectionId};
    snapshot.mapRevision = link.revision;
    snapshot.observedAt = observedAt;
    snapshot.movements.push_back(
        SsemMovementSnapshot{link.inboundSignalGroup, inboundState});
    if (link.outboundSignalGroup.has_value())
    {
        snapshot.movements.push_back(SsemMovementSnapshot{
            *link.outboundSignalGroup,
            outboundState.value_or(inboundState)});
    }
    return snapshot;
}

SsemRequestCommand MakeCommand(
    std::uint16_t role,
    std::uint8_t inboundLane,
    std::optional<std::uint8_t> outboundLane,
    std::uint8_t requestId = 7,
    std::uint8_t sequence = 5)
{
    SsemRequestCommand command{};
    command.key.region = 1;
    command.key.intersectionId = 42;
    command.key.requesterStationId = 4711;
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
    command.requestedDurationMs = 8000;
    command.requestTimestamp = SsemUtcTime{10000, 30000};
    command.requesterCertificateIdHex = "cert-4711";
    return command;
}

std::vector<SsemRequestRecord> MakeRecords(const SsemRequestCommand& command)
{
    SsemRequestRecord record{};
    record.command = command;
    record.status = SsemResponseStatus::Unknown;
    return std::vector<SsemRequestRecord>{record};
}

const SsemStatusPackage* FirstPackage(const SsemMessage& message)
{
    if (message.statuses.empty() ||
        message.statuses.front().packages.empty())
    {
        return nullptr;
    }
    return &message.statuses.front().packages.front();
}

bool ContainsAscii(
    const std::vector<std::uint8_t>& bytes,
    const std::string& needle)
{
    if (needle.empty() || needle.size() > bytes.size())
    {
        return false;
    }
    const auto found = std::search(
        bytes.begin(),
        bytes.end(),
        needle.begin(),
        needle.end(),
        [](std::uint8_t byte, char expected) {
            return byte == static_cast<std::uint8_t>(
                               static_cast<unsigned char>(expected));
        });
    return found != bytes.end();
}

bool HasPduTraciIdentity(const std::vector<std::uint8_t>& bytes)
{
    return ContainsAscii(bytes, "bus_1") ||
           ContainsAscii(bytes, "tls_1") ||
           ContainsAscii(bytes, "traci") ||
           ContainsAscii(bytes, "TraCI");
}

bool IsGrantedPackage(const SsemStatusPackage& package)
{
    const auto* requester =
        package.requester ? &*package.requester : nullptr;
    return requester != nullptr &&
           requester->stationId == 4711 &&
           requester->requestId == 7 &&
           requester->sequenceNumber == 5 &&
           requester->role.has_value() &&
           *requester->role == 10 &&
           package.inbound.lane == 2 &&
           package.outbound.has_value() &&
           package.outbound->lane == 10 &&
           package.durationMs.has_value() &&
           *package.durationMs == 8000 &&
           package.status == SsemResponseStatus::Granted;
}

bool IsProcessingPackage(const SsemStatusPackage& package)
{
    const auto* requester =
        package.requester ? &*package.requester : nullptr;
    return requester != nullptr &&
           requester->stationId == 4711 &&
           requester->requestId == 7 &&
           requester->sequenceNumber == 5 &&
           package.inbound.lane == 2 &&
           package.outbound.has_value() &&
           package.outbound->lane == 10 &&
           !package.durationMs.has_value() &&
           package.status == SsemResponseStatus::Processing;
}

bool SameTlsPhaseState(
    const SumoTrafficLightState& left,
    const SumoTrafficLightState& right)
{
    return left.trafficLightId == right.trafficLightId &&
           left.linkIndex == right.linkIndex &&
           left.rawState == right.rawState &&
           left.phaseIndex == right.phaseIndex &&
           left.phaseDuration == right.phaseDuration &&
           left.nextSwitch == right.nextSwitch &&
           left.programId == right.programId &&
           left.simulationTime == right.simulationTime;
}

} // namespace

int main(int argc, char** argv)
{
    if (argc != 2)
    {
        std::cerr << "usage: test_ssem_sumo_e2e <ssem_sumo_scenario.json>\n";
        return 2;
    }

    SsemSumoProfile profile;
    std::string error;
    if (!Check(
            "SUMO_PROFILE_LOADS",
            SsemSumoProfile::LoadFromFile(argv[1], profile, error)))
    {
        std::cerr << "SUMO_E2E_PROFILE_ERROR=" << error << '\n';
        return 1;
    }

    TimeFixture time;
    if (!Check("SUMO_TIME_FIXTURE_VALID", MakeTimeFixture(time)))
    {
        return 1;
    }
    const SsemUtcTime observedAt = MakeUtc(time.reception);
    Check(
        "SUMO_OBSERVED_TIME_VALID",
        IsValidSsemUtc(observedAt) &&
            observedAt.minuteOfYear == 10000 &&
            observedAt.dSecond == 30000);

    ParsedTls permitted;
    Check(
        "SUMO_TLS_PARSED_TLS_1_LINK_2",
        ParseSumoTls(
            "SUMO_TLS,tls_1,2,G,0,30.000000,100.000000,0,5000.000000",
            permitted) &&
            permitted.state.trafficLightId == "tls_1" &&
            permitted.state.linkIndex == 2 &&
            permitted.state.rawState == 'G' &&
            permitted.state.phaseIndex == 0 &&
            permitted.state.programId == 0 &&
            permitted.movementState == 6);

    ParsedTls stopped;
    Check(
        "SUMO_TLS_PARSED_STOPPED_LINK_2",
        ParseSumoTls(
            "SUMO_TLS,tls_1,2,R,0,30.000000,100.000000,0,5000.000000",
            stopped) &&
            stopped.state.rawState == 'R' &&
            stopped.movementState == 3);

    const SumoTrafficLightState phaseBefore = permitted.state;
    const auto phaseSnapshotBefore = permitted;

    SsemSumoController policy(profile);
    SsemSumoLinkResolution resolved;
    Check(
        "SUMO_EXPLICIT_MAP_LANES_2_10_TO_GROUPS_17_23",
        policy.ResolveLink("tls_1", 2, resolved, error) &&
            error.empty() &&
            resolved.region.has_value() && *resolved.region == 1 &&
            resolved.intersectionId == 42 &&
            resolved.revision.has_value() && *resolved.revision == 7 &&
            resolved.inboundLane == 2 &&
            resolved.outboundLane.has_value() &&
            *resolved.outboundLane == 10 &&
            resolved.inboundSignalGroup == 17 &&
            resolved.outboundSignalGroup.has_value() &&
            *resolved.outboundSignalGroup == 23 &&
            resolved.inboundLane != resolved.inboundSignalGroup &&
            *resolved.outboundLane != *resolved.outboundSignalGroup);

    Check(
        "SUMO_UNKNOWN_LINK_DIAGNOSED",
        !policy.ResolveLink("tls_1", 3, resolved, error) &&
            error == "sumo_link_unmapped");
    Check(
        "SUMO_UNKNOWN_TLS_DIAGNOSED",
        !policy.ResolveLink("tls_unknown", 2, resolved, error) &&
            error == "sumo_tls_unknown");
    Check(
        "SUMO_RESOLVE_LINK_RESTORED",
        policy.ResolveLink("tls_1", 2, resolved, error));

    SsemMapProfile mapProfile;
    Check(
        "SUMO_MAP_PROFILE_EXPLICIT_LANE_TO_SIGNAL_GROUP",
        policy.BuildMapProfile("tls_1", mapProfile, error) &&
            mapProfile.region.has_value() && *mapProfile.region == 1 &&
            mapProfile.intersectionId == 42 &&
            mapProfile.revision.has_value() && *mapProfile.revision == 7 &&
            mapProfile.laneToSignalGroup.size() == 2 &&
            mapProfile.laneToSignalGroup[2] == 17 &&
            mapProfile.laneToSignalGroup[10] == 23);

    const SsemTimingPolicy timing = MakeSsemFixtureTimingPolicy();
    const SsemRequestCommand command =
        MakeCommand(10, 2, std::uint8_t{10});
    const auto records = MakeRecords(command);
    const SsemTrafficSnapshot freshSnapshot = MakeSnapshot(
        observedAt, resolved, permitted.movementState);

    SsemSumoController negativePolicy(profile);
    negativePolicy.SetObservationClock(time.receptionMs, 5000);

    {
        const auto decision =
            negativePolicy.Decide(freshSnapshot, records, timing);
        Check(
            "SUMO_FRESH_SNAPSHOT_GRANTED_DURATION_8000",
            decision.reason == "sumo_policy_ok" &&
                decision.responses.size() == 1 &&
                decision.responses[0].status ==
                    SsemResponseStatus::Granted &&
                decision.responses[0].durationMs.has_value() &&
                *decision.responses[0].durationMs == 8000);
    }

    {
        const auto first =
            negativePolicy.Decide(freshSnapshot, records, timing);
        const auto second =
            negativePolicy.Decide(freshSnapshot, records, timing);
        Check(
            "SUMO_DECISION_DETERMINISTIC",
            first.responses.size() == second.responses.size() &&
                first.responses.size() == 1 &&
                first.reason == second.reason &&
                first.responses[0].status == second.responses[0].status &&
                first.responses[0].durationMs ==
                    second.responses[0].durationMs);
    }

    {
        negativePolicy.SetObservationClock(time.receptionMs + 6000, 5000);
        const auto decision =
            negativePolicy.Decide(freshSnapshot, records, timing);
        Check(
            "SUMO_STALE_SNAPSHOT_BLOCKS_GRANT",
            decision.responses.size() == 1 &&
                decision.responses[0].status ==
                    SsemResponseStatus::Processing &&
                decision.reason == "sumo_snapshot_stale");
        negativePolicy.SetObservationClock(time.receptionMs, 5000);
    }

    {
        auto mismatched = freshSnapshot;
        mismatched.mapRevision = 8;
        const auto decision =
            negativePolicy.Decide(mismatched, records, timing);
        Check(
            "SUMO_REVISION_MISMATCH_BLOCKS_GRANT",
            decision.responses.size() == 1 &&
                decision.responses[0].status ==
                    SsemResponseStatus::Processing &&
                decision.reason == "sumo_map_revision_mismatch");
    }

    {
        auto noRevision = freshSnapshot;
        noRevision.mapRevision.reset();
        const auto decision =
            negativePolicy.Decide(noRevision, records, timing);
        Check(
            "SUMO_MISSING_REVISION_BLOCKS_GRANT",
            decision.responses.size() == 1 &&
                decision.responses[0].status ==
                    SsemResponseStatus::Processing &&
                decision.reason == "sumo_map_revision_missing");
    }

    {
        const auto stoppedSnapshot = MakeSnapshot(
            observedAt, resolved, stopped.movementState, 6);
        const auto decision =
            negativePolicy.Decide(stoppedSnapshot, records, timing);
        Check(
            "SUMO_STOPPED_SIGNAL_BLOCKS_GRANT",
            decision.responses.size() == 1 &&
                decision.responses[0].status ==
                    SsemResponseStatus::Processing &&
                decision.reason == "sumo_signal_not_permitting");
    }

    {
        auto missingMovement = freshSnapshot;
        missingMovement.movements.erase(
            missingMovement.movements.begin() + 1);
        const auto decision =
            negativePolicy.Decide(missingMovement, records, timing);
        Check(
            "SUMO_MISSING_MOVEMENT_BLOCKS_GRANT",
            decision.responses.size() == 1 &&
                decision.responses[0].status ==
                    SsemResponseStatus::Processing &&
                decision.reason == "sumo_movement_missing");
    }

    {
        const auto unknownLaneRecords =
            MakeRecords(MakeCommand(10, 99, std::uint8_t{10}, 8, 6));
        const auto decision =
            negativePolicy.Decide(freshSnapshot, unknownLaneRecords, timing);
        Check(
            "SUMO_UNKNOWN_LANE_BLOCKS_GRANT",
            decision.responses.size() == 1 &&
                decision.responses[0].status ==
                    SsemResponseStatus::Processing &&
                decision.reason == "sumo_lane_unmapped");
    }

    {
        const auto unknownOutboundRecords =
            MakeRecords(MakeCommand(10, 2, std::uint8_t{99}, 9, 7));
        const auto decision =
            negativePolicy.Decide(
                freshSnapshot, unknownOutboundRecords, timing);
        Check(
            "SUMO_UNKNOWN_OUTBOUND_LANE_BLOCKS_GRANT",
            decision.responses.size() == 1 &&
                decision.responses[0].status ==
                    SsemResponseStatus::Processing &&
                decision.reason == "sumo_outbound_lane_unmapped");
    }

    {
        const auto invalidRoleRecords =
            MakeRecords(MakeCommand(99, 2, std::uint8_t{10}, 10, 8));
        const auto decision =
            negativePolicy.Decide(freshSnapshot, invalidRoleRecords, timing);
        Check(
            "SUMO_INVALID_ROLE_REJECTED",
            decision.responses.size() == 1 &&
                decision.responses[0].status ==
                    SsemResponseStatus::Rejected &&
                decision.reason == "sumo_role_not_allowed");
    }

    {
        negativePolicy.SetObservationClock(time.receptionMs, 9000);
        const auto decision =
            negativePolicy.Decide(freshSnapshot, records, timing);
        Check(
            "SUMO_OUTSIDE_SERVICE_WINDOW_BLOCKS_GRANT",
            decision.responses.size() == 1 &&
                decision.responses[0].status ==
                    SsemResponseStatus::Processing &&
                decision.reason == "sumo_outside_service_window");
        negativePolicy.SetObservationClock(time.receptionMs, 5000);
    }

    SsemTimingPolicy controllerTiming = MakeSsemFixtureTimingPolicy();
    SsemRequestRegistry registry(controllerTiming);
    SsemSumoController sumoController(profile);
    sumoController.SetObservationClock(time.receptionMs, 5000);
    SsemController controller(
        registry,
        sumoController,
        controllerTiming,
        1,
        [observedAt](const std::chrono::microseconds&) {
            return observedAt;
        });

    SsemReceiveMetadata metadata{};
    metadata.receivedAtSimUs = 1000000;
    metadata.senderStationId = 4711;
    metadata.senderNodeId = 3;
    Check(
        "SUMO_REQUEST_REGISTERED_IN_REGISTRY",
        registry.Upsert(command, metadata).accepted);

    const auto freshDecision = controller.Poll(
        std::chrono::microseconds(1050000),
        freshSnapshot);
    const auto* freshPackage =
        freshDecision.message.has_value()
            ? FirstPackage(*freshDecision.message)
            : nullptr;
    Check(
        "SUMO_FIRST_PDU_GRANTED_FROM_CONTROLLER",
        freshDecision.action ==
                SsemGenerationDecision::Action::Send &&
            freshPackage != nullptr &&
            IsGrantedPackage(*freshPackage));

    std::vector<std::uint8_t> freshBytes;
    if (freshDecision.message.has_value())
    {
        const auto encoded =
            VanetzaSsemCodec::Encode(*freshDecision.message);
        const auto decoded =
            VanetzaSsemCodec::Decode(encoded.bytes);
        const auto* decodedPackage =
            decoded.success && decoded.message.has_value()
                ? FirstPackage(*decoded.message)
                : nullptr;
        freshBytes = encoded.bytes;
        Check(
            "SUMO_FRESH_PDU_UPER_ROUNDTRIP",
            encoded.success && !encoded.bytes.empty() &&
                decoded.success && decoded.message.has_value() &&
                decoded.message->stationId == 1 &&
                decoded.message->sequenceNumber.has_value() &&
                *decoded.message->sequenceNumber == 0 &&
                decodedPackage != nullptr &&
                decoded.message->statuses.front().sequenceNumber == 0 &&
                decoded.message->statuses.front().intersection.id == 42 &&
                decodedPackage->requester.has_value() &&
                IsGrantedPackage(*decodedPackage));
        Check(
            "SUMO_FRESH_PDU_CONTAINS_NO_TRACI_IDENTITY",
            !HasPduTraciIdentity(freshBytes));
    }
    else
    {
        Check("SUMO_FRESH_PDU_UPER_ROUNDTRIP", false);
        Check("SUMO_FRESH_PDU_CONTAINS_NO_TRACI_IDENTITY", false);
    }

    sumoController.SetObservationClock(time.receptionMs + 6000, 5000);
    const auto staleDecision = controller.Poll(
        std::chrono::microseconds(1100000),
        freshSnapshot);
    const auto* stalePackage =
        staleDecision.message.has_value()
            ? FirstPackage(*staleDecision.message)
            : nullptr;
    Check(
        "SUMO_STALE_PDU_PROCESSING_NOT_GRANTED",
        staleDecision.action ==
                SsemGenerationDecision::Action::Send &&
            stalePackage != nullptr &&
            IsProcessingPackage(*stalePackage));

    if (staleDecision.message.has_value())
    {
        const auto encoded =
            VanetzaSsemCodec::Encode(*staleDecision.message);
        const auto decoded =
            VanetzaSsemCodec::Decode(encoded.bytes);
        const auto* decodedPackage =
            decoded.success && decoded.message.has_value()
                ? FirstPackage(*decoded.message)
                : nullptr;
        Check(
            "SUMO_STALE_PDU_SEQUENCE_ADVANCES_AND_NO_TRACI_IDENTITY",
            encoded.success && decoded.success &&
                decoded.message.has_value() &&
                decoded.message->sequenceNumber.has_value() &&
                *decoded.message->sequenceNumber == 1 &&
                decoded.message->statuses.front().sequenceNumber == 1 &&
                decodedPackage != nullptr &&
                IsProcessingPackage(*decodedPackage) &&
                !HasPduTraciIdentity(encoded.bytes));
    }
    else
    {
        Check(
            "SUMO_STALE_PDU_SEQUENCE_ADVANCES_AND_NO_TRACI_IDENTITY",
            false);
    }

    ParsedTls permittedAfter;
    ParseSumoTls(
        "SUMO_TLS,tls_1,2,G,0,30.000000,100.000000,0,5000.000000",
        permittedAfter);
    Check(
        "SUMO_TLS_PHASE_AND_PROGRAM_UNCHANGED",
        SameTlsPhaseState(phaseBefore, permitted.state) &&
            SameTlsPhaseState(phaseBefore, permittedAfter.state) &&
            permittedAfter.movementState == phaseSnapshotBefore.movementState &&
            phaseBefore.phaseIndex == 0 &&
            phaseBefore.programId == 0 &&
            phaseBefore.rawState == 'G' &&
            phaseBefore.phaseDuration == 30.0 &&
            phaseBefore.nextSwitch == 100.0 &&
            phaseBefore.simulationTime == 5000.0);

    std::cout << "SSEM_SUMO_E2E_CASES=" << (passed + failed) << '\n'
              << "SSEM_SUMO_E2E_PASSED=" << passed << '\n'
              << "SSEM_SUMO_E2E_FAILED=" << failed << '\n'
              << "SSEM_SUMO_E2E=" << (failed == 0 ? "PASS" : "FAIL")
              << '\n';
    return failed == 0 ? 0 : 1;
}
"""


def run_checked(command, *, cwd, timeout, description):
    result = subprocess.run(
        command,
        cwd=cwd,
        capture_output=True,
        text=True,
        timeout=timeout,
        check=False,
    )
    if result.returncode != 0:
        raise RuntimeError(
            f"{description}=FAIL rc={result.returncode}\n"
            f"STDOUT:\n{result.stdout[-12000:]}\n"
            f"STDERR:\n{result.stderr[-24000:]}"
        )
    return result


class TestSsemSumoE2e(unittest.TestCase):
    def test_sumo_scenario_fixture_is_deterministic_and_explicit(self):
        import json

        scenario = json.loads(PROFILE.read_text(encoding="utf-8"))
        map_fixture = json.loads(MAP_FIXTURE.read_text(encoding="utf-8"))

        self.assertEqual(scenario["scenario_version"], 1)
        self.assertEqual(scenario["profile_version"], 1)
        self.assertEqual(scenario["profile_kind"], "sumo_read_only")
        self.assertEqual(scenario["roles"], [5, 10])
        self.assertEqual(
            scenario["service_window_ms"],
            {"start": 0, "end": 8000},
        )

        tls = scenario["traffic_lights"]["tls_1"]
        self.assertEqual(tls["region"], 1)
        self.assertEqual(tls["intersection_id"], 42)
        self.assertEqual(tls["revision"], 7)
        self.assertEqual(
            tls["links"]["2"],
            {"inbound_lane": 2, "outbound_lane": 10},
        )
        self.assertEqual(tls["lanes"]["2"]["signal_group"], 17)
        self.assertEqual(tls["lanes"]["10"]["signal_group"], 23)
        self.assertNotEqual(2, 17)
        self.assertNotEqual(10, 23)

        request = scenario["requests"][0]
        self.assertEqual(request["veh_id"], "bus_1")
        self.assertEqual(request["station_id"], 4711)
        self.assertEqual(request["request_id"], 7)
        self.assertEqual(request["sequence"], 5)
        self.assertEqual(request["role"], 10)
        self.assertEqual(request["tls_id"], "tls_1")
        self.assertEqual(request["link_index"], 2)

        events = {event["kind"]: event for event in scenario["events"]}
        for required in (
            "request",
            "snapshot_fresh_permitted",
            "snapshot_stale",
            "snapshot_unknown_lane",
            "snapshot_revision_mismatch",
            "snapshot_signal_stopped",
            "reject_invalid_role",
        ):
            self.assertIn(required, events, f"evento SUMO em falta: {required}")
        self.assertEqual(events["request"]["at_ms"], 0)
        self.assertEqual(events["snapshot_fresh_permitted"]["at_ms"], 50)
        self.assertEqual(events["snapshot_stale"]["age_ms"], 6000)
        self.assertEqual(events["snapshot_unknown_lane"]["lane"], 99)
        self.assertEqual(events["snapshot_revision_mismatch"]["revision"], 8)
        self.assertEqual(events["reject_invalid_role"]["role"], 99)
        self.assertEqual(
            [event["at_ms"] for event in scenario["events"]],
            sorted(event["at_ms"] for event in scenario["events"]),
        )

        self.assertEqual(map_fixture["map"]["revision"], 7)
        self.assertEqual(
            map_fixture["map"]["lane_to_signal_group"],
            {"2": 17, "10": 23},
        )

    def test_sumo_controller_and_profile_are_read_only(self):
        base = ROOT / "scratch/vanetza_integration"
        forbidden = (
            "traci",
            "setphase",
            "setprogram",
            "setyellow",
            "setredyellowgreenstate",
        )
        for relative in (
            "ssem/controller/ssem_sumo_controller.h",
            "ssem/controller/ssem_sumo_controller.cc",
            "ssem/source/ssem_sumo_profile.h",
            "ssem/source/ssem_sumo_profile.cc",
        ):
            raw = (base / relative).read_text(encoding="utf-8")
            code_lines = []
            for line in raw.splitlines():
                stripped = line.strip()
                if stripped.startswith("//"):
                    continue
                code_lines.append(line.split("//", 1)[0])
            text = "\n".join(code_lines).lower()
            for token in forbidden:
                self.assertNotIn(
                    token,
                    text,
                    f"API/identificador proibido em {relative}: {token}",
                )

    def test_sumo_scene_change_to_upper_codec_without_traci_identity(self):
        self.assertTrue(MAIN_SOURCE.is_file(), MAIN_SOURCE)
        self.assertTrue(MAIN_EXECUTABLE.is_file(), MAIN_EXECUTABLE)
        self.assertTrue(PROFILE.is_file(), PROFILE)

        run_checked(
            ["ninja", "-C", "cmake-cache", TARGET],
            cwd=ROOT,
            timeout=600,
            description="SSEM_SUMO_E2E_PRODUCTION_BUILD",
        )
        print("SSEM_SUMO_E2E_PRODUCTION_BUILD=PASS", flush=True)

        recipes = run_checked(
            ["ninja", "-C", "cmake-cache", "-t", "commands", TARGET],
            cwd=ROOT,
            timeout=60,
            description="SSEM_SUMO_E2E_BUILD_RECIPES",
        )
        commands = recipes.stdout.splitlines()

        compile_commands = [
            line for line in commands
            if str(MAIN_SOURCE) in line and re.search(r"\s-c\s", line)
        ]
        link_commands = [
            line for line in commands
            if str(MAIN_EXECUTABLE) in line
            and MAIN_OBJECT in line
            and " -o " in line
        ]
        self.assertEqual(len(compile_commands), 1, "compile recipe not unique")
        self.assertEqual(len(link_commands), 1, "link recipe not unique")

        with tempfile.TemporaryDirectory(prefix="ssem-sumo-e2e-") as temporary:
            temp = Path(temporary)
            harness_source = temp / "test_ssem_sumo_e2e.cc"
            harness_source.write_text(HARNESS_SOURCE, encoding="utf-8")
            harness_object = temp / "test_ssem_sumo_e2e.cc.o"
            harness_binary = temp / "test_ssem_sumo_e2e"

            compile_command = compile_commands[0].replace(
                str(MAIN_SOURCE), str(harness_source)
            ).replace(
                MAIN_OBJECT + ".d", str(harness_object) + ".d"
            ).replace(MAIN_OBJECT, str(harness_object))
            compiled = subprocess.run(
                compile_command,
                shell=True,
                executable="/bin/bash",
                cwd=ROOT / "cmake-cache",
                capture_output=True,
                text=True,
                timeout=240,
                check=False,
            )
            if compiled.returncode != 0:
                self.fail(
                    "SSEM_SUMO_E2E_COMPILE=FAIL\n"
                    f"STDOUT:\n{compiled.stdout[-8000:]}\n"
                    f"STDERR:\n{compiled.stderr[-24000:]}"
                )
            print("SSEM_SUMO_E2E_COMPILE=PASS", flush=True)

            link_command = link_commands[0].replace(
                str(MAIN_EXECUTABLE), str(harness_binary)
            ).replace(MAIN_OBJECT, str(harness_object))
            linked = subprocess.run(
                link_command,
                shell=True,
                executable="/bin/bash",
                cwd=ROOT / "cmake-cache",
                capture_output=True,
                text=True,
                timeout=240,
                check=False,
            )
            if linked.returncode != 0:
                self.fail(
                    "SSEM_SUMO_E2E_LINK=FAIL\n"
                    f"STDOUT:\n{linked.stdout[-8000:]}\n"
                    f"STDERR:\n{linked.stderr[-24000:]}"
                )
            print("SSEM_SUMO_E2E_LINK=PASS", flush=True)

            executed = subprocess.run(
                [str(harness_binary), str(PROFILE)],
                cwd=ROOT,
                capture_output=True,
                text=True,
                timeout=60,
                check=False,
            )

        output = executed.stdout + executed.stderr
        print(output, end="", flush=True)
        self.assertEqual(
            executed.returncode,
            0,
            f"SSEM SUMO E2E failed rc={executed.returncode}\n{output}",
        )
        for marker in (
            "SUMO_PROFILE_LOADS",
            "SUMO_TLS_PARSED_TLS_1_LINK_2",
            "SUMO_EXPLICIT_MAP_LANES_2_10_TO_GROUPS_17_23",
            "SUMO_FRESH_SNAPSHOT_GRANTED_DURATION_8000",
            "SUMO_FRESH_PDU_UPER_ROUNDTRIP",
            "SUMO_FRESH_PDU_CONTAINS_NO_TRACI_IDENTITY",
            "SUMO_STALE_SNAPSHOT_BLOCKS_GRANT",
            "SUMO_STALE_PDU_PROCESSING_NOT_GRANTED",
            "SUMO_STALE_PDU_SEQUENCE_ADVANCES_AND_NO_TRACI_IDENTITY",
            "SUMO_REVISION_MISMATCH_BLOCKS_GRANT",
            "SUMO_STOPPED_SIGNAL_BLOCKS_GRANT",
            "SUMO_UNKNOWN_LANE_BLOCKS_GRANT",
            "SUMO_UNKNOWN_LINK_DIAGNOSED",
            "SUMO_INVALID_ROLE_REJECTED",
            "SUMO_TLS_PHASE_AND_PROGRAM_UNCHANGED",
        ):
            self.assertIn("PASS " + marker, output, f"missing marker: {marker}")
        self.assertIn("SSEM_SUMO_E2E_FAILED=0", output)
        self.assertIn("SSEM_SUMO_E2E=PASS", output)


if __name__ == "__main__":
    unittest.main(verbosity=2)
